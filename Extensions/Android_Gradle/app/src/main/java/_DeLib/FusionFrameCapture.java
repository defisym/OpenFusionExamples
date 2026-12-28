package _DeLib;

import Banks.CImage;
import OpenGL.GLRenderer;
import OpenGL.ITexture;
import Runtime.MMFRuntime;
import android.opengl.EGL14;
import android.opengl.EGLContext;
import android.opengl.GLES20;
import android.opengl.GLES30;
import java.lang.reflect.Method;
import java.nio.ByteBuffer;

/** A snapshot owned by the caller, independent of the next Fusion display. */
public final class FusionFrameCapture implements AutoCloseable {
    // Exporters have shipped both overloads. Resolve once, with no SDK version guess.
    private static Method findCopy() {
        try {
            return GLRenderer.class.getMethod("readFrameToTexture", ITexture.class, int.class,
                    int.class, int.class, int.class, int.class, boolean.class);
        } catch (NoSuchMethodException older) {
            try {
                return GLRenderer.class.getMethod("readFrameToTexture", ITexture.class,
                        int.class, int.class, int.class, int.class);
            } catch (NoSuchMethodException unsupported) { return null; }
        }
    }
    private static final Method COPY = findCopy();
    private final EGLContext owner = EGL14.eglGetCurrentContext();
    private final boolean premultiplied = MMFRuntime.inst.texPremultiply;
    private CImage image;
    public final int width, height;

    private FusionFrameCapture(CImage texture, int w, int h) {
        image = texture;
        width = w;
        height = h;
    }

    /** Null requests the exporter's pixel fallback. The legacy API scales the
     * copy rectangle itself and cannot safely target a smaller logical texture. */
    public static FusionFrameCapture capture(int w, int h, boolean filter) {
        GLRenderer renderer = GLRenderer.inst;
        if (COPY == null || renderer == null || renderer instanceof OpenGL.ES1Renderer
                || w <= 0 || h <= 0 || (long)w*h > 67108864L || EGL14.EGL_NO_CONTEXT.equals(EGL14.eglGetCurrentContext())) return null;
        boolean legacy = COPY.getParameterTypes().length == 5;
        if (legacy && ((int)(w * MMFRuntime.inst.scaleX) != w
                || (int)(h * MMFRuntime.inst.scaleY) != h)) return null;
        renderer.renderFlush();
        int[] saved = new int[2];
        GLES20.glGetIntegerv(GLES20.GL_ACTIVE_TEXTURE, saved, 0);
        GLES20.glGetIntegerv(GLES20.GL_TEXTURE_BINDING_2D, saved, 1);
        CImage target = new CImage(filter) { @Override public void onDestroy() {} };
        boolean transferred = false;
        try {
            target.createTexture(w, h, filter);
            if (target.texture() <= 0) return null;
            if (legacy) COPY.invoke(renderer, target, 0, 0, w, h);
            else COPY.invoke(renderer, target, 0, 0, w, h, 0xffffffff, false);
            if (GLES20.glGetError() != GLES20.GL_NO_ERROR || target.isEmpty()
                    || target.texture() <= 0 || target.getWidth() != w || target.getHeight() != h) return null;
            FusionFrameCapture result = new FusionFrameCapture(target, w, h);
            transferred = true;
            return result;
        } catch (ReflectiveOperationException | RuntimeException | LinkageError unavailable) {
            return null;
        } finally {
            if (!transferred) target.destroy();
            GLES20.glActiveTexture(saved[0]);
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, saved[1]);
        }
    }

    public CImage texture() {
        return image != null && owner.equals(EGL14.eglGetCurrentContext()) && !image.isEmpty()
                && image.texture() > 0 ? image : null;
    }

    // CPU consumers need the captured texture, never a second read of the current frame.
    public int[] readPixels() {
        CImage source = texture();
        if (source == null) throw new IllegalStateException("Capture context no longer available");
        GLRenderer.inst.renderFlush();
        String version = GLES20.glGetString(GLES20.GL_VERSION);
        boolean es3 = version != null && version.startsWith("OpenGL ES 3");
        int target = es3 ? GLES30.GL_READ_FRAMEBUFFER : GLES20.GL_FRAMEBUFFER;
        int[] state = new int[7];
        GLES20.glGetIntegerv(es3 ? GLES30.GL_READ_FRAMEBUFFER_BINDING : GLES20.GL_FRAMEBUFFER_BINDING, state, 0);
        if (es3) {
            GLES30.glGetIntegerv(GLES30.GL_PIXEL_PACK_BUFFER_BINDING, state, 3);
            GLES30.glGetIntegerv(GLES30.GL_PACK_ROW_LENGTH, state, 4);
            GLES30.glGetIntegerv(GLES30.GL_PACK_SKIP_ROWS, state, 5);
            GLES30.glGetIntegerv(GLES30.GL_PACK_SKIP_PIXELS, state, 6);
        }
        GLES20.glGetIntegerv(GLES20.GL_PACK_ALIGNMENT, state, 1);
        GLES20.glGenFramebuffers(1, state, 2);
        if (state[2] == 0) throw new IllegalStateException("No capture framebuffer");
        ByteBuffer rgba = null;
        try {
            GLES20.glBindFramebuffer(target, state[2]);
            GLES20.glFramebufferTexture2D(target, GLES20.GL_COLOR_ATTACHMENT0,
                    GLES20.GL_TEXTURE_2D, source.texture(), 0);
            if (GLES20.glCheckFramebufferStatus(target) != GLES20.GL_FRAMEBUFFER_COMPLETE)
                throw new IllegalStateException("Incomplete capture framebuffer");
            if (es3) {
                GLES30.glBindBuffer(GLES30.GL_PIXEL_PACK_BUFFER, 0);
                GLES30.glPixelStorei(GLES30.GL_PACK_ROW_LENGTH, 0);
                GLES30.glPixelStorei(GLES30.GL_PACK_SKIP_ROWS, 0);
                GLES30.glPixelStorei(GLES30.GL_PACK_SKIP_PIXELS, 0);
            }
            rgba = ByteBuffer.allocateDirect(width * height * 4);
            GLES20.glPixelStorei(GLES20.GL_PACK_ALIGNMENT, 1);
            GLES20.glReadPixels(0, 0, width, height, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, rgba);
            if (GLES20.glGetError() != GLES20.GL_NO_ERROR) throw new IllegalStateException("Capture read failed");
        } finally {
            GLES20.glPixelStorei(GLES20.GL_PACK_ALIGNMENT, state[1]);
            if (es3) {
                GLES30.glBindBuffer(GLES30.GL_PIXEL_PACK_BUFFER, state[3]);
                GLES30.glPixelStorei(GLES30.GL_PACK_ROW_LENGTH, state[4]);
                GLES30.glPixelStorei(GLES30.GL_PACK_SKIP_ROWS, state[5]);
                GLES30.glPixelStorei(GLES30.GL_PACK_SKIP_PIXELS, state[6]);
            }
            GLES20.glBindFramebuffer(target, state[0]);
            GLES20.glDeleteFramebuffers(1, state, 2);
        }
        // The target is a Fusion CImage. Its first texture row is the top image row.
        int[] pixels = new int[width * height];
        rgba.rewind();
        for (int i = 0; i < pixels.length; ++i) {
            int r = rgba.get() & 255, g = rgba.get() & 255, b = rgba.get() & 255, a = rgba.get() & 255;
            if (premultiplied && a > 0 && a < 255) {
                r = Math.min(255, (r * 255 + a / 2) / a);
                g = Math.min(255, (g * 255 + a / 2) / a);
                b = Math.min(255, (b * 255 + a / 2) / a);
            }
            pixels[i] = a << 24 | r << 16 | g << 8 | b;
        }
        return pixels;
    }

    @Override public void close() {
        if (image == null) return;
        if (texture() != null && GLRenderer.inst != null) GLRenderer.inst.renderFlush();
        image.destroy();
        image = null;
    }
}
