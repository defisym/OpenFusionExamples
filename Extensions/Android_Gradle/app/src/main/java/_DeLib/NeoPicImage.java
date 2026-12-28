package _DeLib;

import Banks.CImage;
import OpenGL.GLRenderer;
import OpenGL.ITexture;
import java.lang.reflect.Method;
import Runtime.MMFRuntime;
import android.opengl.EGL14;
import android.opengl.EGLContext;
import android.opengl.GLES20;
import java.nio.ByteBuffer;

/** A GPU lease shared by displays of the same native texture variant. */
public final class NeoPicImage {
    final long cacheKey, bytes;
    int users;
    private final EGLContext context;
    private CImage image;
    private boolean borrowed;

    NeoPicImage(long cacheKey, FusionFrameCapture snapshot) {
        this.cacheKey = cacheKey;
        bytes = (long)snapshot.width * snapshot.height * 4;
        context = EGL14.eglGetCurrentContext();
        image = snapshot.texture();
        borrowed = true;
    }

    NeoPicImage(long app, long object, long token, long cacheKey, int w, int h, boolean filter, ByteBuffer pixels) {
        this.cacheKey = cacheKey;
        bytes = (long)w*h*4;
        context = EGL14.eglGetCurrentContext();
        if (EGL14.EGL_NO_CONTEXT.equals(context)) throw new IllegalStateException("No Fusion GL context");
        pixels.clear();
        if (!NeoPicNative.upload(app, object, token, pixels, MMFRuntime.inst.texPremultiply))
            throw new IllegalStateException("NeoPic texture changed during upload");
        GLRenderer.inst.renderFlush();
        int[] previous = new int[2];
        GLES20.glGetIntegerv(GLES20.GL_TEXTURE_BINDING_2D, previous, 0);
        GLES20.glGetIntegerv(GLES20.GL_UNPACK_ALIGNMENT, previous, 1);
        CImage created = new CImage(filter) {
            @Override public void onDestroy() {}
        };
        try {
            created.createTexture(w, h, filter);
            if (created.texture() <= 0) throw new IllegalStateException("Fusion texture allocation failed");
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, created.texture());
            GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT, 1);
            GLES20.glTexSubImage2D(GLES20.GL_TEXTURE_2D, 0, 0, 0, w, h,
                                  GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, pixels);
            image = created;
        } finally {
            if (image == null) created.destroy();
            GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT, previous[1]);
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, previous[0]);
        }
    }

    boolean valid() {
        return image != null && !image.isEmpty() && context.equals(EGL14.eglGetCurrentContext())
                && image.texture() > 0;
    }

    void close() {
        if (image == null) return;
        if (valid() && GLRenderer.inst != null) GLRenderer.inst.renderFlush();
        if (!borrowed) image.destroy();
        image = null;
    }

    public CImage texture() { return image; }

    // Older exporters lack this entry point. Probe the exact ABI only once.
    private static Method findFlip() {
        try {
            Class<?>[] args = new Class<?>[20];
            args[0] = ITexture.class;
            args[1] = args[2] = args[3] = float.class;
            java.util.Arrays.fill(args, 4, args.length, int.class);
            return GLRenderer.class.getMethod("renderScaledRotatedImageWrapAndFlip", args);
        } catch (NoSuchMethodException | SecurityException unavailable) { return null; }
    }
    private static Method flip = findFlip();
    public static boolean canFlip() { return flip != null; }

    public boolean draw(int[] info, float[] transform, int shader, int effect, int param) {
        int flags = info.length > 13 ? info[13] : 0;
        if (flags != 0) {
            try {
                flip.invoke(GLRenderer.inst, image, transform[2], transform[0], transform[1],
                    info[4], info[5], info[0], info[1], info[2], info[3], shader, effect, param,
                    0, 0, 0, flags & 1, flags >> 1, info[10], 1);
                return true;
            } catch (ReflectiveOperationException | LinkageError unavailable) {
                flip = null;
                return false;
            }
        }
        GLRenderer.inst.renderScaledRotatedImage(image, info[10] != 0, transform[2],
            transform[0], transform[1], info[4], info[5], info[0], info[1], info[2], info[3],
            shader, effect, param);
        return true;
    }
}
