package _DeLib;

import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.net.Uri;
import android.view.Surface;
import java.nio.ByteBuffer;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.security.cert.X509Certificate;
import javax.net.ssl.TrustManager;
import javax.net.ssl.TrustManagerFactory;
import javax.net.ssl.X509TrustManager;

/** Serialized JNI ownership; playback, clocks and decoding belong to the shared C++ core. */
public final class FFMpegPlayer implements AutoCloseable {
    static { System.loadLibrary("ofe_ffmpeg"); }
    private static final java.util.concurrent.atomic.AtomicLong nextOpen = new java.util.concurrent.atomic.AtomicLong();
    public static long newOpenId() { return nextOpen.incrementAndGet(); }
    public static native void beginOpening(long id);
    public static native void cancelOpening(long id);
    public static native void endOpening(long id);
    private long handle;
    private boolean retained;
    private boolean playing, suspended;
    private float speed = 1, volume = 1;
    private static native long nOpen(String path, Surface surface, int threads, String video, String audio, boolean mute, byte[] material, String caFile);
    private static native long nOpenDescriptor(String uri, Surface surface, int threads, String video,
                                               String audio, boolean mute, byte[] material,
                                               int fd, long offset, long length);
    private static native void nClose(long handle);
    private static native long[] nInfo(long handle);
    private static native void nStart(long handle, long ms, boolean accurate);
    public static final int FRAME = 1, END = 2, LOOPED = 4;
    private static native int nNext(long handle, boolean loop, boolean accurate);
    private static native boolean nSeek(long handle, long ms, int flags, boolean accurate);
    private static native void nCopy(long handle, ByteBuffer pixels, boolean premultiply);
    private static native void nState(long handle, boolean playing, boolean suspended, float volume, double tempo);
    private static native double nClock(long handle);
    public FFMpegPlayer(String path, Surface surface, int threads, String video, String audio, boolean mute) {
        this(null, path, surface, threads, video, audio, mute);
    }
    public FFMpegPlayer(Context context, String path, Surface surface, int threads, String video, String audio, boolean mute) {
        this(context, path, surface, threads, video, audio, mute, "");
    }
    public FFMpegPlayer(Context context, String path, Surface surface, int threads, String video, String audio, boolean mute, String password) {
        this(context, path, surface, threads, video, audio, mute, password, null);
    }
    private FFMpegPlayer(Context context, String path, Surface surface, int threads, String video, String audio,
                         boolean mute, String password, String caFile) {
        this(context, path, surface, threads, video, audio, mute, password, caFile, null);
    }
    private FFMpegPlayer(Context context, String path, Surface surface, int threads, String video,
                         String audio, boolean mute, String password, String caFile, AssetFileDescriptor asset) {
        if (!mute && context == null) throw new IllegalArgumentException("Android audio requires an application Context");
        try {
            if (!mute) { SDLAudioRuntime.retain(context); retained = true; }
            byte[] material = password.isEmpty() ? null : MediaCrypto.material(password);
            handle = asset == null
                ? nOpen(path, surface, threads, video, audio, mute, material, caFile)
                : nOpenDescriptor(path, surface, threads, video, audio, mute, material,
                    asset.getParcelFileDescriptor().getFd(), asset.getStartOffset(), asset.getDeclaredLength());
        } catch (RuntimeException | LinkageError error) { if (retained) SDLAudioRuntime.release(); retained = false; throw error; }
    }
    public static FFMpegPlayer openContent(Context context, String uri, Surface surface, int threads,
                                          String video, String audio, boolean mute, String password)
            throws IOException {
        FFMpegPlayer player = null;
        try (AssetFileDescriptor asset = context.getContentResolver().openAssetFileDescriptor(Uri.parse(uri), "r")) {
            if (asset == null) throw new IOException("Cannot open media URI");
            // JNI duplicates the borrowed descriptor; the AFD may close immediately
            // after construction. No Java stream or private copy is needed.
            player = new FFMpegPlayer(context, uri, surface, threads, video, audio, mute, password, null, asset);
        } catch (IOException | RuntimeException | LinkageError error) {
            if (player != null) player.close();
            throw error;
        }
        return player;
    }
    private static File trustedRoots;
    private static synchronized String tlsCAFile(Context context) throws IOException, GeneralSecurityException {
        if (trustedRoots != null && trustedRoots.isFile()) return trustedRoots.getPath();
        TrustManagerFactory factory = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
        factory.init((KeyStore) null);
        File destination = new File(context.getCacheDir(), "ofe-ffmpeg-trusted-ca.pem");
        File file = File.createTempFile("ofe-ffmpeg-ca-", ".pem", context.getCacheDir());
        boolean complete = false;
        try (FileOutputStream out = new FileOutputStream(file)) {
            int count = 0;
            for (TrustManager manager : factory.getTrustManagers()) {
                if (!(manager instanceof X509TrustManager)) continue;
                for (X509Certificate cert : ((X509TrustManager) manager).getAcceptedIssuers()) {
                    String pem = "-----BEGIN CERTIFICATE-----\n"
                        + android.util.Base64.encodeToString(cert.getEncoded(), android.util.Base64.DEFAULT)
                        + "-----END CERTIFICATE-----\n";
                    out.write(pem.getBytes(StandardCharsets.US_ASCII));
                    count++;
                }
            }
            if (count == 0) throw new IOException("Android trust store has no CA certificates");
            complete = true;
        } finally {
            if (!complete) file.delete();
        }
        if (!file.renameTo(destination)) {
            file.delete();
            throw new IOException("Cannot publish FFmpeg CA bundle");
        }
        trustedRoots = destination;
        return destination.getPath();
    }

    public static FFMpegPlayer openHttps(Context context, String url, Surface surface, int threads,
                                        String video, String audio, boolean mute)
            throws IOException, GeneralSecurityException {
        return new FFMpegPlayer(context, url, surface, threads, video, audio, mute, "", tlsCAFile(context));
    }
    private long live() { if (handle == 0) throw new IllegalStateException("FFmpeg player closed"); return handle; }
    public synchronized long[] info() { return nInfo(live()); }
    public synchronized void copyPixels(ByteBuffer buffer) { nCopy(live(), buffer, false); }
    public synchronized void copyPixels(ByteBuffer buffer, boolean premultiply) { nCopy(live(), buffer, premultiply); }
    public synchronized long clock() { return Math.max(0, (long)nClock(live())); }
    private void state() { nState(live(), playing, suspended, volume, speed); }
    public synchronized void play(boolean value) { playing = value; if (value && retained) SDLAudioRuntime.requestFocus(); state(); }
    public synchronized void suspend(boolean value) { suspended = value; state(); }
    public synchronized void volume(int value) { volume = Math.max(0, Math.min(100, value)) / 100f; state(); }
    public synchronized void tempo(float value) {
        if ((Float.isNaN(value) || Float.isInfinite(value)) || value <= 0 || value > 32) throw new IllegalArgumentException("Invalid playback tempo");
        speed = value; state();
    }
    public synchronized boolean seek(long ms, int flags, boolean accurate) {
        return nSeek(live(), ms, flags, accurate);
    }
    public synchronized void start(long ms, boolean accurate) {
        nStart(live(), ms, accurate);
    }
    public synchronized int tick() { return tick(false, true); }
    public synchronized int tick(boolean loop, boolean accurate) { return nNext(live(), loop, accurate); }
    @Override public synchronized void close() {
        try { if (handle != 0) { nClose(handle); handle = 0; } }
        finally { if (retained) { retained = false; SDLAudioRuntime.release(); } }
    }
}
