package _DeLib;

import Actions.CActExtension;
import Conditions.CCndExtension;
import Banks.CImage;
import Extensions.CRunNeoPic;
import Objects.CExtension;
import OpenGL.GLRenderer;
import OpenGL.ITexture;
import RunLoop.CRun;
import Runtime.MMFRuntime;
import Services.CBinaryFile;
import android.opengl.EGL14;
import android.opengl.EGLContext;
import android.opengl.GLES20;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;

/** Runs the production Java adapter and host JNI. Android and GL are fixtures. */
public final class AdapterTest extends GLRenderer {
    private int draws;
    private static final CRun run = new CRun();
    private static void check(boolean ok) { if (!ok) throw new AssertionError(); }
    @Override public void renderFlush() {}
    @Override public void renderImage(ITexture t,boolean a,int x,int y,int w,int h,int shader,int effect,int param) {
        throw new AssertionError();
    }
    @Override public void renderScaledRotatedImage(ITexture image, boolean filter, float angle,
            float sx, float sy, int hx, int hy, int x, int y, int w, int h, int shader, int effect, int param) {
        check(image instanceof CImage && !((CImage) image).isEmpty());
        check(x == 33 && y == 17 && w > 0 && h > 0 && sx > 0 && sy > 0 && filter);
        check(shader == 42 && param == 0xff112233 && (effect & GLRenderer.BOP_RGBAFILTER) != 0);
        ++draws;
    }
    private static CRunNeoPic object(String name, boolean library) {
        CRunNeoPic o = new CRunNeoPic();
        o.rh = run;
        o.ho = new CExtension();
        o.ho.ext = o;
        o.ho.hoOiList.oilName = name;
        o.ho.hoX = 50; o.ho.hoY = 37;
        o.ho.ros = new Sprites.CRSpr();
        o.ho.roc = new Objects.CRCom();
        o.ho.ros.rsEffectShader = 42;
        o.ho.ros.rsEffect = GLRenderer.BOP_RGBAFILTER;
        o.ho.ros.rsEffectParam = 0xff112233;
        byte[] data = new byte[28];
        data[4] = (byte)(library ? 1 : 0); data[8] = 1; data[13] = 12; data[24] = 4;
        CBinaryFile file = new CBinaryFile(data);
        check(o.createRunObject(file,null,1) && file.position()==28);
        return o;
    }
    private static void completion(CRunNeoPic lib, int count) throws Exception {
        for (int n = 0; n < 5000 && lib.ho.events < count; ++n) {
            lib.handleRunObject();
            Thread.sleep(1);
        }
        lib.handleRunObject();
        check(lib.ho.events == count && lib.ho.lastEvent == 0);
    }
    private static void preload(Path examples, String key) throws Exception {
        CRunNeoPic lib = object("preload",true);
        String dir = examples.resolve("9Slice").toAbsolutePath().toString().replace('\\','/');
        CCndExtension first = new CCndExtension(dir+"/9Slice_1.png");
        CCndExtension last = new CCndExtension(dir+"/9Slice_9.png");
        lib.action(26,new CActExtension("9Slice_1.png|missing.png",dir,key));
        completion(lib,1);
        check(lib.condition(4,first) && !lib.condition(4,last));
        lib.action(19,new CActExtension(dir,key));
        completion(lib,2);
        check(lib.condition(4,last));
        lib.action(21,new CActExtension("9Slice_1.png",dir));
        lib.action(20,new CActExtension(0));
        check(lib.condition(4,first) && !lib.condition(4,last));
        lib.action(21,new CActExtension("",dir));
        lib.action(20,new CActExtension(0));
        check(!lib.condition(4,first));
        lib.destroyRunObject(false);
    }
    public static void main(String[] args) throws Exception {
        Path examples = Paths.get(args[0]);
        String key = args.length == 2 ? "NeoPic-\u6d4b\u8bd5\ud83d\ude80" : "";
        MMFRuntime.inst = new MMFRuntime();
        AdapterTest renderer = new AdapterTest();
        GLRenderer.inst = renderer;
        run.rhApp.run = run;
        run.rhWindowX = 17; run.rhWindowY = 20;
        for (String dir : new String[]{"Animation","9Slice"}) {
            try (java.nio.file.DirectoryStream<Path> paths = Files.newDirectoryStream(examples.resolve(dir))) {
                for (Path file : paths) if (Files.isRegularFile(file))
                    run.rhApp.embedded.put(dir+"/"+file.getFileName(),Files.readAllBytes(file));
            }
        }
        preload(examples,key);
        CRunNeoPic a = object("Lib",true), b = object("Lib",true);
        CRunNeoPic first = object("A",false), second = object("B",false);
        String path = "Animation/Song_04.png";
        a.action(0,new CActExtension(path,key));
        first.action(1,new CActExtension(b.ho,path,key));
        second.action(1,new CActExtension(a.ho,path,key));
        check(first.expression(10).getString().equals(key));
        if (!key.isEmpty()) {
            try {
                first.action(0,new CActExtension("Animation/Song_05.png","invalid password"));
                throw new AssertionError("Invalid key accepted");
            } catch (AssertionError error) {
                if (!(error.getCause() instanceof IllegalStateException)) throw error;
            }
            check(first.expression(14).getString().equals(path));
        }
        first.displayRunObject();
        second.displayRunObject();
        check(renderer.draws == 2 && GLES20.uploads == 1 && CImage.live == 1);
        check(GLES20.binding == 23 && GLES20.alignment == 8);
        first.reinitDisplay();
        check(CImage.live == 1);
        second.reinitDisplay();
        check(CImage.live == 0);
        EGL14.current = new EGLContext();
        first.displayRunObject();
        check(GLES20.uploads == 2);
        second.displayRunObject();
        EGL14.current = new EGLContext();
        first.displayRunObject();
        second.displayRunObject();
        check(GLES20.uploads == 3 && CImage.live == 1);
        first.action(6,new CActExtension(-2,1));
        first.action(7,new CActExtension(90));
        first.displayRunObject();
        check(GLES20.uploads == 4 && first.ho.hoImgWidth == first.expression(3).getInt());
        first.action(6,new CActExtension(1,1));
        first.action(7,new CActExtension(0));
        first.action(33,new CActExtension(a.ho,"Animation",key));
        first.action(34,new CActExtension("Animation/Song.jsonc",key));
        for (int i=0;i<12;++i) { first.handleRunObject(); first.displayRunObject(); }
        check(first.expression(26).getString().equals("Song"));
        second.action(42,new CActExtension(a.ho,"9Slice",key));
        second.action(43,new CActExtension("9Slice/9Slice.json",key));
        second.action(10,new CActExtension(301,161));
        second.handleRunObject();
        second.displayRunObject();
        int uploads = GLES20.uploads;
        second.handleRunObject();
        second.displayRunObject();
        check(GLES20.uploads == uploads && second.ho.hoImgWidth == 301 && second.ho.hoImgHeight == 161);
        for (CRunNeoPic o : new CRunNeoPic[]{first,second,a,b}) o.destroyRunObject(false);
        check(CImage.live == 0);
        NeoPicStorage old = NeoPicStorage.get(run,MMFRuntime.inst);
        run.rhApp.playerNames = new String[4];
        old.maintain();
        check(!old.live() && run.rhApp.extensionStorage.isEmpty());
        System.out.println("PASS " + (key.isEmpty() ? "plain" : "encrypted") + " Fusion fixture: preload actions and events, allocator, shared GPU leases, GL state, actual Song/9Slice assets, restart");
    }
}
