package _DeLib;

import Application.CRunApp;
import RunLoop.CRun;
import RunLoop.CBkd2;
import Objects.CExtension;
import OpenGL.GLRenderer;
import Sprites.CSprite;
import Sprites.CSpriteGen;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Locale;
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

    /** Explicit exchange handles belong to this application. Producers release them after use. */
    public int publishList(String... names) {
        for (String name : names) if (name == null || name.contains("|"))
            throw new IllegalArgumentException("Invalid NeoPic list item");
        return live() ? NeoPicNative.publishList(handle,String.join("|",names)) : 0;
    }
    // Only sRGB software bitmaps have the channel semantics used by the raster.
    private int bitmapMode(Bitmap image) {
        if (image.getConfig() != Bitmap.Config.ARGB_8888 ||
            image.getColorSpace() == null || !image.getColorSpace().isSrgb()) return 0;
        return !image.hasAlpha() ? 1 : image.isPremultiplied() ? 2 : 3;
    }
    public int publishImage(Bitmap source) {
        int w = source.getWidth(), h = source.getHeight();
        if (!live() || !validSize(w,h)) return 0;
        int mode = bitmapMode(source);
        if (mode != 0) {
            int result = NeoPicNative.publishBitmap(handle,source,mode);
            if (result != 0) return result;
        }
        int[] pixels = new int[w*h];
        source.getPixels(pixels,0,w,0,0,w,h);
        return NeoPicNative.publishImage(handle,w,h,pixels);
    }
    public void releaseHandle(int id) {
        if (live()) NeoPicNative.releaseHandle(handle,id);
    }
    public Bitmap copyImage(int id) {
        return live() ? bitmap(NeoPicNative.bitmap(handle,0,this,23,"","",id,0)) : null;
    }
    private static Bitmap bitmap(int[] data) {
        return data == null ? null : Bitmap.createBitmap(data,4,data[0],data[0],data[1],Bitmap.Config.ARGB_8888);
    }
    private static boolean validSize(int w, int h) {
        return w > 0 && h > 0 && w <= 32768 && h <= 32768 && (long)w*h <= 67108864L;
    }
    public void capture(long object, CRun run) {
        int w = run.rh3WindowSx, h = run.rh3WindowSy;
        GLRenderer renderer = GLRenderer.inst;
        if (renderer == null || !validSize(w,h) || EGL14.EGL_NO_CONTEXT.equals(EGL14.eglGetCurrentContext())) return;
        FusionFrameCapture snapshot = FusionFrameCapture.capture(w,h,true);
        if (snapshot != null) {
            try {
                NeoPicNative.capture(handle, object, w, h, snapshot);
                snapshot = null; // JNI now retains it for every native image alias.
            } finally { if (snapshot != null) snapshot.close(); }
            return;
        }
        int[] pixels = new int[w*h];
        renderer.renderFlush();
        // The exporter handles framebuffer orientation and supplies straight ARGB.
        if (!renderer.readFramePixels(pixels,0,0,w,h,Bitmap.Config.ARGB_8888)) return;
        int id = NeoPicNative.publishImage(handle,w,h,pixels);
        try { NeoPicNative.action(handle,object,this,23,0,"_TempCapture",id,0,0,"",""); }
        finally { releaseHandle(id); }
    }
    public void backdrop(long object, CRun run, CExtension ho, short obstacle) {
        int[] data = NeoPicNative.bitmap(handle,object,this,11,"","",0,0);
        if (data == null) return;
        CBkd2 item = new CBkd2();
        item.x = ho.hoX-data[2];
        item.y = ho.hoY-data[3];
        item.width = data[0];
        item.height = data[1];
        item.nLayer = (short)ho.hoLayer;
        item.spriteFlag = CSprite.SF_NOHOTSPOT;
        item.obstacleType = obstacle;
        item.colMode = CSpriteGen.CM_BITMAP;
        item.inkEffect = ho.ros.rsEffect;
        item.inkEffectParam = ho.ros.rsEffectParam;
        if (ho.ros.rsEffectShader != -1)
            item.bkdEffectShader = item.checkOrCreateEffectIfNeeded(app,app.OIList.getOIFromHandle(ho.hoOi));
        // CImageBank owns the bitmap and the backdrop outlives this display.
        item.img = app.imageBank.addImage(bitmap(data),(short)0,(short)0,(short)0,(short)0,false);
        run.addBackdrop2(item);
        if (item.nLayer == 0) run.rh3Scrolling |= CRun.RH3SCROLLING_REDRAWALL;
    }
    public void save(long object, int op, String path, String key, String output, int w, int h) throws IOException {
        String lower = output.toLowerCase(Locale.ROOT);
        Bitmap.CompressFormat format;
        if (lower.endsWith(".png")) format = Bitmap.CompressFormat.PNG;
        else if (lower.endsWith(".jpg") || lower.endsWith(".jpeg")) format = Bitmap.CompressFormat.JPEG;
        else throw new IOException("Expected a PNG or JPEG destination");
        File file = FileAccess.target(activity.getFilesDir(),AndroidFiles.local(output));
        Bitmap image = bitmap(NeoPicNative.bitmap(handle,object,this,op,path,key,w,h));
        if (image == null) return;
        File temp = null;
        try {
            Files.createDirectories(file.getParentFile().toPath());
            temp = File.createTempFile("np-", ".tmp",file.getParentFile());
            try (java.io.OutputStream stream = Files.newOutputStream(temp.toPath())) {
                if (!image.compress(format,100,stream)) throw new IOException("NeoPic encoder failed");
            }
            Files.move(temp.toPath(),file.toPath(),StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
        } finally {
            image.recycle();
            if (temp != null) Files.deleteIfExists(temp.toPath());
        }
    }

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
            // Shader samplers change GL_REPEAT and must remain separate.
            FusionFrameCapture snapshot = cacheKey > 0
                    ? (FusionFrameCapture)NeoPicNative.snapshot(handle, object, token) : null;
            if (snapshot != null && snapshot.texture() != null) {
                current = new NeoPicImage(cacheKey, snapshot);
            } else {
                int bytes = width * height * 4;
                if (staging == null || staging.capacity() < bytes) staging = ByteBuffer.allocateDirect(bytes);
                current = new NeoPicImage(handle, object, token, cacheKey, width, height, filter, staging);
            }
            images.put(cacheKey, current);
        }
        ++current.users;
        detach(previous);
        return current;
    }
    public synchronized int textureMB() {
        long bytes = 0;
        for (NeoPicImage image : images.values()) if (image.valid()) bytes += image.bytes;
        return (int)(bytes >> 20);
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
    private Bitmap decodeBitmap(String path) throws IOException { return decodeBitmap(path,null); }
    private Bitmap decodeBitmap(String path, byte[] decrypted) throws IOException {
        try (InputStream stream = decrypted == null ? input(path) : new ByteArrayInputStream(decrypted)) {
            BitmapFactory.Options options = new BitmapFactory.Options();
            options.inScaled = false;
            options.inPreferredConfig = Bitmap.Config.ARGB_8888;
            Bitmap image = BitmapFactory.decodeStream(stream, null, options);
            if (image == null) throw new IOException("Cannot decode " + path);
            if (!validSize(image.getWidth(),image.getHeight())) {
                image.recycle();
                throw new IOException("Oversize NeoPic bitmap");
            }
            return image;
        }
    }
    private int[] bitmapPixels(Bitmap image) {
        int w = image.getWidth(), h = image.getHeight();
        int[] data = new int[2 + w*h];
        data[0] = w; data[1] = h;
        image.getPixels(data,2,w,0,0,w,h);
        return data;
    }
    // Desktop JNI tests use the portable array ABI.
    private int[] decode(String path) throws IOException { return decode(path,null); }
    private int[] decode(String path, byte[] decrypted) throws IOException {
        Bitmap image = decodeBitmap(path,decrypted);
        try { return bitmapPixels(image); }
        finally { image.recycle(); }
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
