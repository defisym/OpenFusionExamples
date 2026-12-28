import Banks.CImage;
import OpenGL.ESxRenderer;
import OpenGL.GLRenderer;
import Runtime.MMFRuntime;
import Runtime.Native;
import _DeLib.NeoStrTexture;
import android.graphics.Bitmap;
import android.opengl.*;
import java.io.*;
import java.lang.reflect.Method;
import java.nio.ByteBuffer;
import static android.opengl.EGL14.*;
import static android.opengl.GLES30.*;

// Standalone EGL host. CImage allocation, blits and presentation use Fusion's
// actual Java classes, shaders and native libraries from a local export.
public final class Probe {
    private static final int W = 720, H = 176;
    private static ESxRenderer renderer;
    private static native boolean draw(NeoStrTexture target, boolean premultiplied,
                                       String text, int width, int[] icon);

    private static void check(boolean pass, String message) {
        if (!pass) throw new AssertionError(message);
    }

    private static void gl(String stage) {
        int error = glGetError();
        check(error == GL_NO_ERROR, stage + " GL error " + error);
    }

    private static void setup() throws Exception {
        EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        check(eglInitialize(display, null, 0, null, 0), "EGL initialization");
        int[] config = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGLExt.EGL_OPENGL_ES3_BIT_KHR,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
        EGLConfig[] configs = new EGLConfig[1];
        check(eglChooseConfig(display, config, 0, configs, 0, 1, new int[1], 0)
            && configs[0] != null, "EGL configuration");
        EGLContext context = eglCreateContext(display, configs[0], EGL_NO_CONTEXT,
            new int[]{ EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE }, 0);
        EGLSurface surface = eglCreatePbufferSurface(display, configs[0],
            new int[]{ EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE }, 0);
        check(eglMakeCurrent(display, surface, surface, context), "EGL context");
        System.out.println(glGetString(GL_RENDERER) + " " + glGetString(GL_VERSION));

        Native.init("org.openfusionexamples.neostr", System.getenv("TMPDIR"));
        renderer = new ESxRenderer(3, false, false, false) {
            @Override public String loadShader(String name) {
                try (InputStream in = Probe.class.getResourceAsStream("/shaders/" + name)) {
                    check(in != null, "Missing shader " + name);
                    ByteArrayOutputStream out = new ByteArrayOutputStream();
                    byte[] bytes = new byte[4096];
                    int n;
                    while ((n = in.read(bytes)) != -1) out.write(bytes, 0, n);
                    return out.toString("UTF-8");
                } catch (IOException e) {
                    throw new IllegalStateException(e);
                }
            }
        };
        GLRenderer.inst = renderer;
        ESxRenderer.inst = renderer;
        // The test has no Activity. Call the exporter's renderer initialization
        // step without its window, joystick and crash reporter setup.
        Method create = ESxRenderer.class.getDeclaredMethod("allocNative",
            int.class, boolean.class, boolean.class, boolean.class);
        create.setAccessible(true);
        create.invoke(renderer, 3, false, false, false);
        renderer.setInitialSettings(W, H, W, H, false, MMFRuntime.inst.texPremultiply);
        renderer.initialState(0);
        renderer.setCurrentView(W, H);
        renderer.setViewport(0, 0, W, H);
        renderer.setProjectionMatrix(0, 0, W, H);
        renderer.setTransformation(1, 1, 0, 0, 0, 0, 0);
        renderer.setLimitX(W);
        renderer.setLimitY(H);
        gl("renderer");
        System.loadLibrary("probe");
    }

    private static CImage makeIcon() {
        CImage image = new CImage(true) {
            @Override public void onDestroy() {}
        };
        image.createTexture(48, 48, false);
        ByteBuffer bytes = ByteBuffer.allocateDirect(48 * 48 * 4);
        for (int y = 0; y < 48; y++) for (int x = 0; x < 48; x++) {
            double dx = x - 23.5, dy = y - 23.5;
            boolean inner = Math.abs(dx) + Math.abs(dy) < 12;
            int color = inner ? 0x112033ff : 0xffb638ff;
            bytes.putInt(dx * dx + dy * dy <= 21 * 21 ? color : 0);
        }
        bytes.flip();
        int[] old = new int[1];
        glGetIntegerv(GL_TEXTURE_BINDING_2D, old, 0);
        glBindTexture(GL_TEXTURE_2D, image.texture());
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 48, 48, GL_RGBA, GL_UNSIGNED_BYTE, bytes);
        glBindTexture(GL_TEXTURE_2D, old[0]);
        gl("icon");
        return image;
    }

    private static int[] render(NeoStrTexture target, String text, int width, CImage symbol) {
        renderer.initialState(0);
        renderer.initialStateFrame(0, 255);
        renderer.beginFrame(false, false);
        gl("begin");
        int[] icon = new int[3];
        int[] before = new int[1], after = new int[1];
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, before, 0);
        check(draw(target, target.premultiplied(), text, width, icon), "JNI draw");
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, after, 0);
        check(before[0] == after[0], "framebuffer");
        gl("text");
        CImage image = target.image();
        int x = 28, y = 12;
        renderer.renderImage(image, false, x, y, image.getWidth(), image.getHeight(), -1, 0, 0);
        check(icon[2] > 0, "missing icon");
        renderer.renderImage(symbol, false, x + icon[0], y + icon[1], icon[2], icon[2], -1, 0, 0);
        renderer.renderFlush();
        renderer.drawToScreen(-1, false, 0, 0, 0);
        gl("present");

        // Only the test reads the final screen. Production text stays on the GPU.
        ByteBuffer raw = ByteBuffer.allocateDirect(W * H * 4);
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, raw);
        gl("read");
        int[] screen = new int[W * H];
        for (int row = 0; row < H; row++) for (int col = 0; col < W; col++) {
            int rgba = raw.getInt((row * W + col) * 4);
            screen[(H - 1 - row) * W + col] = 0xff000000 | (rgba >>> 8);
        }
        renderer.clean(0);
        return screen;
    }

    private static void run() throws IOException {
        CImage icon = makeIcon();
        try (NeoStrTexture target = new NeoStrTexture()) {
            CImage previous = null;
            for (int alpha : new int[]{128, 64, 255}) {
                String text = "[C=" + alpha + ",255,255,255]月光 Aa[/C]\r\n[C=255,255,0,0]文字[ICon=1]";
                int[] frame = render(target, text, alpha == 255 ? 576 : 464, icon);
                if (alpha == 64) check(previous == target.image(), "texture reuse");
                if (alpha == 255) check(previous.isEmpty(), "resized texture release");
                previous = target.image();
                int peak = 0, edges = 0, red = 0, symbol = 0;
                for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
                    int p = frame[y * W + x], r = p >> 16 & 255, g = p >> 8 & 255, b = p & 255;
                    if (y < 78) {
                        check(r == g && g == b, "color fringe or inverted texture");
                        peak = Math.max(peak, r);
                        if (r > 0 && r < alpha) edges++;
                    } else {
                        if (r > 220 && g < 12 && b < 12) red++;
                        if (Math.abs(r - 255) < 2 && Math.abs(g - 182) < 2 && Math.abs(b - 56) < 2) symbol++;
                    }
                }
                System.out.printf("alpha=%d peak=%d edges=%d red=%d icon=%d%n", alpha, peak, edges, red, symbol);
                check(Math.abs(peak - alpha) <= 1 && edges > 20 && red > 10 && symbol > 50, "final pixels");
            }
            String preview = "[C=255,255,190,72][ICon=1]  NeoStr    /    Android  [!C]\r\n"
                + "[C=255,255,255,255]月光照在湖面上。  [C=128,255,255,255]月光と湖面。";
            int[] frame = render(target, preview, W - 72, icon);
            Bitmap bitmap = Bitmap.createBitmap(frame, W, H, Bitmap.Config.ARGB_8888);
            try (OutputStream out = new FileOutputStream("pixel-" + target.premultiplied() + ".png")) {
                check(bitmap.compress(Bitmap.CompressFormat.PNG, 100, out), "write PNG");
            }
            bitmap.recycle();
        } finally {
            icon.destroy();
        }
    }

    public static void main(String[] args) {
        try {
            if (android.os.Looper.myLooper() == null) android.os.Looper.prepare();
            MMFRuntime.inst.texPremultiply = Boolean.parseBoolean(args[0]);
            setup();
            try {
                run();
            } finally {
                renderer.destroy();
            }
            System.out.println("PASS");
        } catch (Throwable t) {
            t.printStackTrace(System.out);
            System.exit(2);
        }
    }
}
