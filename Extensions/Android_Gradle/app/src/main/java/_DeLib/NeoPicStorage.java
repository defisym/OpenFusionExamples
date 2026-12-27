package _DeLib;

import Application.CRunApp;
import RunLoop.CRun;
import android.app.Activity;
import android.app.ActivityManager;
import android.os.Debug;
import android.os.SystemClock;
import java.io.ByteArrayInputStream;
import java.io.File;
import java.util.TreeSet;
import java.util.Set;
import java.util.HashSet;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.opengl.EGL14;
import android.opengl.EGLContext;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.util.HashMap;

/** CRunApp owns the C++ libraries. Only textures on screen need a live CImage. */
public final class NeoPicStorage extends FusionStorage {
    private static final int ID = 'N' | ('P' << 8) | ('I' << 16) | ('C' << 24);
    private final HashMap<Long, NeoPicImage> images = new HashMap<>();
    private ByteBuffer staging;
    private EGLContext context;
    public final long handle;
    private volatile boolean released;

    private NeoPicStorage(CRunApp app, Activity activity) {
        super(app, activity, ID);
        handle = NeoPicNative.open();
    }
    public static NeoPicStorage get(CRun run, Activity activity) {
        return acquire(run, activity, ID, NeoPicStorage.class, () -> new NeoPicStorage(run.rhApp, activity));
    }
    public boolean live() { return !released; }

    public NeoPicImage bind(NeoPicImage previous, long object, long token, int[] info) {
        return bind(previous, object, token, token, info[2], info[3], info[10] != 0);
    }
    public NeoPicImage bindSampler(NeoPicImage previous, long object, long token, int[] size) {
        // Fusion sets GL_REPEAT on samplers. Do not change a display's clamp/filter state.
        return bind(previous, object, token, -token, size[0], size[1], false);
    }
    private synchronized NeoPicImage bind(NeoPicImage previous, long object, long token, long cacheKey,
                                           int width, int height, boolean filter) {
        if (released) return null;
        EGLContext active = EGL14.eglGetCurrentContext();
        if (EGL14.EGL_NO_CONTEXT.equals(active)) throw new IllegalStateException("No Fusion GL context");
        if (!active.equals(context)) {
            // Retire old CImages before the new context can reuse a GL name.
            for (NeoPicImage old : images.values()) old.close();
            images.clear();
            context = active;
        }
        if (previous != null && previous.cacheKey == cacheKey && previous.valid()) return previous;
        NeoPicImage current = images.get(cacheKey);
        if (current == null || !current.valid()) {
            if (current != null) current.close();
            int bytes = width * height * 4; // C++ validates the pixel count before allocation.
            if (staging == null || staging.capacity() < bytes) staging = ByteBuffer.allocateDirect(bytes);
            current = new NeoPicImage(handle, object, token, cacheKey, width, height, filter, staging);
            images.put(cacheKey, current);
        }
        ++current.users;
        detach(previous);
        return current;
    }
    public synchronized void detach(NeoPicImage image) {
        if (image != null && --image.users == 0) {
            if (images.get(image.cacheKey) == image) images.remove(image.cacheKey);
            image.close();
        }
        if (images.isEmpty()) staging = null;
    }

    // Called on the Fusion thread or the library preload worker.
    private InputStream input(String name) throws IOException {
        return AndroidFiles.input(activity, FusionInput.opener(app), name);
    }
    private long measuredAt = -1000;
    private int measured;
    private final Object stats = new Object();
    // Separate from the storage lock so closing the application can join a worker.
    private int memoryMB() {
        synchronized (stats) {
            long now = SystemClock.uptimeMillis();
            if (now - measuredAt >= 500) {
                ActivityManager am = (ActivityManager)activity.getSystemService(Activity.ACTIVITY_SERVICE);
                ActivityManager.MemoryInfo state = new ActivityManager.MemoryInfo();
                if (am != null) am.getMemoryInfo(state);
                measured = state.lowMemory ? -1 : (int)(Debug.getPss() / 1024);
                measuredAt = now;
            }
            return measured;
        }
    }
    private void listFiles(File dir, String prefix, Set<String> out, Set<String> seen) throws IOException {
        if (!seen.add(dir.getCanonicalPath())) return;
        File[] children = dir.listFiles();
        if (children == null) return;
        for (File child : children) {
            String path = prefix + child.getName();
            if (child.isDirectory()) listFiles(child, path + "/", out, seen);
            else if (child.isFile()) out.add(path);
        }
    }
    private void listAssets(String folder, String prefix, Set<String> out) throws IOException {
        String[] children = activity.getAssets().list(folder);
        if (children == null) return;
        if (children.length == 0) {
            if (!prefix.isEmpty() && !prefix.endsWith("/")) out.add(prefix);
            return;
        }
        for (String name : children) {
            String path = folder.isEmpty() ? name : folder + "/" + name;
            listAssets(path, prefix + (prefix.isEmpty() || prefix.endsWith("/") ? "" : "/") + name, out);
        }
    }
    private String[] list(String base) throws IOException {
        String prefix = base.isEmpty() || base.endsWith("/") ? base : base + "/";
        Set<String> out = new TreeSet<>();
        String local = AndroidFiles.local(base);
        if (!local.contains("://")) {
            File folder = local.isEmpty() ? activity.getFilesDir() : FileAccess.target(activity.getFilesDir(),local);
            if (folder.isDirectory()) listFiles(folder,prefix,out,new HashSet<>());
        }
        String assets = base.startsWith("asset://") ? base.substring("asset://".length())
                : base.startsWith("file:///android_asset/") ? base.substring("file:///android_asset/".length()) : base;
        if (!assets.contains("://") && !assets.startsWith("/")) {
            if (assets.endsWith("/")) assets = assets.substring(0, assets.length()-1);
            listAssets(assets,prefix,out);
            if (!base.contains("://") && !assets.isEmpty()) listAssets("mmf/"+assets,prefix,out);
        }
        return out.toArray(new String[0]);
    }
    private int[] decode(String path) throws IOException { return decode(path, null); }
    private int[] decode(String path, byte[] decrypted) throws IOException {
        try (InputStream stream = decrypted == null ? input(path) : new ByteArrayInputStream(decrypted)) {
            BitmapFactory.Options options = new BitmapFactory.Options();
            options.inScaled = false;
            options.inPreferredConfig = Bitmap.Config.ARGB_8888;
            Bitmap image = BitmapFactory.decodeStream(stream, null, options);
            if (image == null) throw new IOException("Cannot decode " + path);
            try {
                int w = image.getWidth(), h = image.getHeight();
                if (w > 32768 || h > 32768 || (long)w * h > 67108864L)
                    throw new IOException("Oversize NeoPic bitmap");
                int[] data = new int[2 + w * h];
                data[0] = w; data[1] = h;
                image.getPixels(data, 2, w, 0, 0, w, h);
                return data;
            } finally { image.recycle(); }
        }
    }
    private byte[] read(String path) throws IOException {
        try (InputStream stream = input(path)) {
            ByteArrayOutputStream bytes = new ByteArrayOutputStream();
            FileAccess.copy(stream, bytes);
            return bytes.toByteArray();
        }
    }
    @Override protected void update() {}
    @Override protected synchronized void release() {
        released = true;
        NeoPicNative.close(handle, 0);
        for (NeoPicImage image : images.values()) image.close();
        images.clear();
        context = null;
        staging = null;
    }
}
