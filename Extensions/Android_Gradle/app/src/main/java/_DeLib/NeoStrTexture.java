package _DeLib;

import android.opengl.EGL14;
import android.opengl.EGLContext;
import android.opengl.GLES20;
import Banks.CImage;
import OpenGL.GLRenderer;
import Runtime.MMFRuntime;

/** One Fusion texture per NeoStr drawing context. Use only on the GL thread. */
public final class NeoStrTexture implements AutoCloseable {
    private EGLContext context;
    private CImage image;
    private int width, height;
    private final int[] binding = new int[1];

    public boolean premultiplied() {
        return MMFRuntime.inst.texPremultiply;
    }

    /** Borrow the name for NeoStrGLES3.SubmitToTexture, then present via image(). */
    public int prepare(int w, int h) {
        EGLContext current = EGL14.eglGetCurrentContext();
        if (EGL14.EGL_NO_CONTEXT.equals(current) || w <= 0 || h <= 0) return 0;
        if (context != null && !current.equals(context)) return 0;
        GLRenderer.inst.renderFlush();
        if (image != null && !image.isEmpty() && w == width && h == height) {
            int id = image.texture();
            if (id > 0) return id;
        }
        GLES20.glGetIntegerv(GLES20.GL_TEXTURE_BINDING_2D, binding, 0);
        CImage next = new CImage(true) {
            @Override public void onDestroy() {}
        };
        try {
            next.createTexture(w, h, true);
            // GL framebuffers start at the bottom. Fusion images start at the top.
            next.setFlipTexture(true);
            int id = next.texture();
            if (id <= 0) return 0;
            if (image != null && !image.isEmpty()) {
                if (binding[0] == image.texture()) binding[0] = 0;
                image.destroy();
            }
            image = next;
            width = w;
            height = h;
            context = current;
            return id;
        } finally {
            if (image != next) next.destroy();
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, binding[0]);
        }
    }

    public CImage image() {
        return image;
    }

    /** Release before switching contexts. Fusion may already have destroyed the image. */
    @Override public void close() {
        if (image != null && !image.isEmpty()) image.destroy();
        contextLost();
    }

    /** Names from a destroyed EGL context must never be deleted in its replacement. */
    public void contextLost() {
        image = null;
        context = null;
        width = height = 0;
    }
}
