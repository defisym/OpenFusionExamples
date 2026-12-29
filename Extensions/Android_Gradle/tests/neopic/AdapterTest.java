package _DeLib;

import Actions.CActExtension;
import Expressions.CValue;
import Conditions.CCndExtension;
import Banks.CImage;
import Banks.CEffectParam;
import Application.CEffectEx;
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
    private int draws, flips;
    public void renderScaledRotatedImageWrapAndFlip(ITexture image,float angle,float sx,float sy,
            int hx,int hy,int x,int y,int w,int h,int shader,int effect,int param,int ox,int oy,
            int wrap,int flipH,int flipV,int filter,int transp) {
        check(ox == 0 && oy == 0 && wrap == 0 && transp == 1);
        flips = flipH | (flipV << 1);
        renderScaledRotatedImage(image,filter != 0,angle,sx,sy,hx,hy,x,y,w,h,shader,effect,param);
    }
    private boolean active;
    private final java.util.List<String> names = new java.util.ArrayList<>();
    private final java.util.List<CImage> bound = new java.util.ArrayList<>();
    @Override public void setEffectShader(int shader) {
        check(shader == 42 && !active);
        active = true;
        names.clear();
        bound.clear();
    }
    @Override public void removeEffectShader() { check(active); active = false; }
    @Override public void setSurfaceTextureRepeatAtIndex(ITexture t,String name,int unit,boolean repeat,boolean mode) {
        check(active && unit == names.size()+1 && repeat && !mode && !((CImage)t).isEmpty());
        names.add(name);
        bound.add((CImage)t);
    }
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
        check(!active && shader == 42 && param == 0xff112233);
        check(effect == GLRenderer.BOP_EFFECTEX || (effect & GLRenderer.BOP_RGBAFILTER) != 0);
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
        // V2 appends a Windows capture enum and 64 reserved bytes after V1.
        // Each Fusion extension gets its own buffer. Only the prefix is portable.
        int version = library ? 2 : 1;
        byte[] data = new byte[version == 2 ? 96 : 28];
        if (version == 2) {
            data[28] = 2;
            java.util.Arrays.fill(data, 32, 96, (byte)0xa5);
        }
        data[4] = (byte)(library ? 1 : 0); data[8] = 1; data[13] = 12; data[24] = 4;
        CBinaryFile file = new CBinaryFile(data);
        check(o.createRunObject(file,null,version) && file.position()==28);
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
    private void samplers(String key) {
        CRunNeoPic lib = object("ShaderLib",true), same = object("ShaderLib",true);
        CRunNeoPic pic = object("Sprite",false);
        String mask = "Animation/Song_04.png", other = "Animation/Song_05.png";
        CCndExtension cached = new CCndExtension(mask);
        pic.action(0,new CActExtension(other,key));
        pic.action(25,new CActExtension(lib.ho,mask,key,"mask"));
        CEffectParam bank = new CEffectParam("base",3), tint = new CEffectParam("tint",1);
        CEffectParam first = new CEffectParam("mask",3), second = new CEffectParam("mask2",3);
        pic.ho.ros.rsEffect = GLRenderer.BOP_EFFECTEX;
        pic.ho.hoEffect = new CEffectEx(run.rhApp,bank,tint,first,second);
        pic.ho.roc.rcChanged = false;
        pic.action(25,new CActExtension(lib.ho,mask,key,"mas"));
        pic.action(25,new CActExtension(lib.ho,mask,key,"tint"));
        pic.action(25,new CActExtension(pic.ho,mask,key,"mask"));
        check(!pic.ho.roc.rcChanged && !lib.condition(4,cached));
        pic.action(25,new CActExtension(lib.ho,mask.replace('/','\\'),key,"mask2"));
        pic.action(25,new CActExtension(same.ho,mask,key,"mask"));
        check(pic.ho.roc.rcChanged && same.condition(4,cached));
        lib.action(2,new CActExtension());
        lib.destroyRunObject(false);
        check(same.condition(4,cached) && CImage.live==0);
        pic.displayRunObject();
        check(names.equals(java.util.Arrays.asList("mask","mask2")) && bound.get(0)==bound.get(1));
        check(CImage.live==2);
        CImage old = bound.get(0);
        int uploads = GLES20.uploads;
        pic.displayRunObject();
        check(GLES20.uploads==uploads && bound.get(0)==old);
        pic.reinitDisplay();
        check(CImage.live==0);
        EGL14.current = new EGLContext();
        pic.displayRunObject();
        check(bound.get(0)!=old && CImage.live==2);
        pic.action(25,new CActExtension(same.ho,other,key,"mask2"));
        pic.displayRunObject();
        check(bound.get(0)!=bound.get(1) && CImage.live==3);
        CImage original = new CImage(false) { public void onDestroy() {} };
        original.createTexture(1,1,false);
        run.rhApp.imageBank.image = original;
        bank.img_handle = first.img_handle = 17; // Fusion replaces one of our two parameters.
        pic.displayRunObject();
        check(names.equals(java.util.Arrays.asList("base","mask","mask2")));
        check(bound.get(0)==original && bound.get(1)==original && bound.get(2)!=original);
        same.action(20,new CActExtension(0));
        check(!same.condition(4,cached) && same.condition(4,new CCndExtension(other)));
        pic.ho.hoEffect = new CEffectEx(run.rhApp,first);
        pic.handleRunObject();
        same.action(2,new CActExtension());
        check(!same.condition(4,new CCndExtension(other)) && CImage.live==2);
        run.rhApp.imageBank.image = null;
        original.destroy();
        pic.action(25,new CActExtension(same.ho,mask,key,"mask"));
        pic.destroyRunObject(false);
        same.action(2,new CActExtension());
        check(!same.condition(4,cached) && CImage.live==0);
        same.destroyRunObject(false);
        System.out.println("PASS Action 25: exact names, mixed samplers, GL restoration, replacement and release");
    }
    private static CValue string(String text) {
        CValue v = new CValue(0);
        v.forceString(text);
        return v;
    }
    private static void remaining(Path examples,String key) throws Exception {
        NeoPicStorage storage = NeoPicStorage.get(run,MMFRuntime.inst);
        CRunNeoPic lib = object("Callbacks",true), pic = object("Picture",false);
        run.rh3DisplayX=101; run.rh3DisplayY=55; run.rh3WindowSx=6; run.rh3WindowSy=4;
        int uploadsBefore = GLES20.uploads;
        int readsBefore = GLES20.readbacks;
        int copiesBefore = GLRenderer.copies;
        int fallbackBefore = GLRenderer.reads;
        pic.action(30,new CActExtension());
        pic.displayRunObject();
        pic.displayRunObject();
        check(GLRenderer.copies == copiesBefore + 1 && GLRenderer.reads == fallbackBefore);
        check(GLES20.readbacks == readsBefore && GLES20.uploads == uploadsBefore);
        pic.reinitDisplay();
        pic.displayRunObject();
        check(GLES20.readbacks == readsBefore && GLES20.uploads == uploadsBefore);
        check(pic.expression(2).getInt()==6 && pic.expression(3).getInt()==4);
        pic.ho.setParams(new CValue(-2),new CValue(0)); check(pic.expression(12).getInt()==102);
        pic.ho.setParams(new CValue(1),new CValue(0)); check(pic.expression(13).getInt()==56);
        pic.ho.setParams(new CValue(1),new CValue(1)); check(pic.expression(13).getInt()==56);
        pic.ho.setParams(string(""),string(""));
        int captured = pic.expression(11).getInt();
        check(captured>0 && storage.copyImage(captured).getWidth()==6);
        check(GLES20.readbacks == readsBefore + 1 && GLES20.framebuffer==7 && GLES20.pack==8);
        check(GLES20.deleted == GLES20.readbacks);
        check(java.util.Arrays.equals(android.opengl.GLES30.state,new int[]{3,4,5,6}));
        lib.action(23,new CActExtension(captured,"held"));
        pic.action(11,new CActExtension(2));
        check(run.last.x==47 && run.last.y==35 && run.last.width==6 && run.last.height==4
                && run.last.obstacleType==2 && run.last.img==19);
        Path root = Files.createTempDirectory("neopic-export");
        Path out = root.resolve("sample.png");
        try {
            pic.action(29,new CActExtension("","",out.toString()));
            java.awt.image.BufferedImage frame = javax.imageio.ImageIO.read(out.toFile());
            check(frame.getRGB(0,0)==0xff123456 && frame.getRGB(5,3)==0xffabcdef);
            lib.action(31,new CActExtension("held","",out.toString(),3,5));
            java.awt.image.BufferedImage result = javax.imageio.ImageIO.read(out.toFile());
            check(result.getWidth()==3 && result.getHeight()==5);
        } finally { Files.deleteIfExists(out); Files.deleteIfExists(root); }
        check(GLES20.readbacks == readsBefore + 1);
        pic.action(32,new CActExtension(-1,255));
        pic.action(24,new CActExtension(2,1.5,2));
        pic.action(15,new CActExtension("{{2,0,0},{0,1,0},{0,0,1}}"));
        check(pic.expression(2).getInt()==12);
        pic.action(23,new CActExtension(0,"bad"));
        check(pic.expression(2).getInt()==12);
        String first="Animation/Song_04.png", second="Animation/Song_05.png";
        lib.action(13,new CActExtension(1));
        lib.ho.trigger = event -> {
            check(event==8 && lib.condition(8,null));
            String file = lib.expression(31).getString();
            int handle = lib.expression(32).getInt();
            check(handle>0);
            if (file.equals(first)) {
                lib.action(0,new CActExtension(second,key));
                check(lib.expression(31).getString().equals(first) && lib.expression(32).getInt()==handle);
                lib.action(12,new CActExtension(captured));
            }
        };
        pic.action(1,new CActExtension(lib.ho,first,key));
        check(lib.ho.events==2 && lib.expression(32).getInt()==0 && pic.expression(2).getInt()==6);
        lib.action(13,new CActExtension(0));
        int[] count = {0};
        lib.ho.trigger = event -> {
            check(event==1 && lib.condition(1,null));
            if (count[0]++ == 0) {
                check(lib.expression(16).getString().equals(first));
                check(lib.expression(17).getInt()==1 && lib.expression(18).getInt()==1);
                lib.action(2,new CActExtension());
            }
        };
        lib.action(22,new CActExtension(3));
        check(count[0]==3 && !lib.condition(1,null));
        check(pic.expression(21).getInt()==123 && pic.expression(34).getInt()==1);
        pic.ho.setParams(new CValue(0));
        check(pic.expression(22).getString().equals("test renderer"));
        for (int op : new int[]{23,24,25}) {
            pic.ho.setParams(new CValue(0));
            check(pic.expression(op).getInt()==(op==23 ? 0 : -1));
        }
        pic.ho.setParams(string("Animation"));
        check(pic.expression(15).getString().equals("Song_04.png"));
        pic.ho.setParams(string(first),string("Animation/"));
        check(pic.expression(20).getString().equals("Song_04.png"));
        pic.destroyRunObject(false);
        lib.action(2,new CActExtension());
        check(storage.copyImage(captured)==null);
        lib.destroyRunObject(false);
        objectForList(examples,key,storage).destroyRunObject(false);
        System.out.println("PASS coordinates, export, backdrop, capture, handles, callbacks, snapshot and filters");
    }
    private static CRunNeoPic objectForList(Path examples,String key,NeoPicStorage storage) throws Exception {
        CRunNeoPic lib = object("Lists",true);
        String dir = examples.resolve("9Slice").toAbsolutePath().toString().replace('\\','/');
        int list = storage.publishList("9Slice_1.png");
        lib.action(18,new CActExtension(list,dir,key));
        completion(lib,1);
        lib.action(27,new CActExtension(list,dir));
        storage.releaseHandle(list);
        class Source extends Extensions.CRunExtension implements StringListRef {
            public String[] strings() { return new String[] {"9Slice_1.png"}; }
        }
        CExtension owner = new CExtension();
        owner.ext = new Source();
        owner.ref = -65535;
        lib.ho.source = owner;
        check(StringListRef.resolve(lib.ho, owner.ref + 1) == null);
        owner.hoFlags = Objects.CObject.HOF_DESTROYED;
        check(StringListRef.resolve(lib.ho, owner.ref) == null);
        owner.hoFlags = 0;
        lib.action(27,new CActExtension(0,dir));
        lib.action(20,new CActExtension(0));
        check(!lib.condition(4,new CCndExtension(dir+"/9Slice_1.png")));
        lib.action(18,new CActExtension(owner.ref,dir,key));
        completion(lib,2);
        lib.action(27,new CActExtension(owner.ref,dir));
        lib.ho.source = null;
        lib.action(20,new CActExtension(0));
        check(lib.condition(4,new CCndExtension(dir+"/9Slice_1.png")));
        check(!lib.condition(4,new CCndExtension(dir+"/9Slice_2.png")));
        lib.action(27,new CActExtension(0,dir));
        lib.action(20,new CActExtension(0));
        check(!lib.condition(4,new CCndExtension(dir+"/9Slice_1.png")));
        return lib;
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
        check(GLES20.uploads == (GLRenderer.legacy ? 4 : 3) && first.ho.hoImgWidth == first.expression(3).getInt());
        if (!GLRenderer.legacy) {
            check(renderer.flips == 1 && CImage.live == 1);
            first.action(6,new CActExtension(1,-1));
            first.displayRunObject();
            check(renderer.flips == 2 && GLES20.uploads == 3);
        }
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
        renderer.samplers(key);
        remaining(examples,key);
        check(CImage.live==0);
        CRunNeoPic shot = object("Capture",false);
        int reads = GLES20.readbacks, fallback = GLRenderer.reads;
        shot.action(30,new CActExtension());
        shot.action(30,new CActExtension());
        check(CImage.live==1 && GLES20.readbacks==reads);
        if (!GLRenderer.legacy) {
            int beforeFlip = GLES20.uploads;
            shot.action(6,new CActExtension(-1,-1));
            shot.displayRunObject();
            check(renderer.flips == 3 && GLES20.readbacks == reads && GLES20.uploads == beforeFlip);
            shot.action(6,new CActExtension(1,1));
        }
        shot.pauseRunObject();
        shot.pauseRunObject();
        check(GLES20.readbacks==reads+1);
        EGL14.current = new EGLContext();
        int uploadsAfterPause=GLES20.uploads;
        shot.displayRunObject();
        check(GLES20.uploads==uploadsAfterPause+1);
        GLRenderer.failCopy=true;
        shot.action(30,new CActExtension());
        GLRenderer.failCopy=false;
        check(GLRenderer.reads==fallback+1);
        MMFRuntime.inst.scaleX=2;
        int priorReads=GLRenderer.reads;
        shot.action(30,new CActExtension());
        check(GLRenderer.reads==priorReads+(GLRenderer.legacy ? 1 : 0));
        MMFRuntime.inst.scaleX=1;
        shot.destroyRunObject(false);
        CRunNeoPic album = object("Captured",true), viewer = object("Viewer",false);
        int before = GLES20.readbacks, beforeUploads = GLES20.uploads;
        album.action(30,new CActExtension());
        viewer.action(1,new CActExtension(album.ho,"_TempCapture",""));
        viewer.displayRunObject();
        check(GLES20.readbacks==before && GLES20.uploads==beforeUploads);
        viewer.action(32,new CActExtension(-1,255));
        check(GLES20.readbacks==before+1);
        viewer.destroyRunObject(false);
        album.action(2,new CActExtension());
        album.destroyRunObject(false);
        check(CImage.live==0);
        System.out.println("PASS capture direct display, deferred read, replacement, pause, fallback and release");
        NeoPicStorage old = NeoPicStorage.get(run,MMFRuntime.inst);
        run.rhApp.playerNames = new String[4];
        old.maintain();
        check(!old.live() && run.rhApp.extensionStorage.isEmpty());
        System.out.println("PASS " + (key.isEmpty() ? "plain" : "encrypted") + " Fusion fixture: preload actions and events, allocator, shared GPU leases, GL state, actual Song/9Slice assets, restart");
    }
}
