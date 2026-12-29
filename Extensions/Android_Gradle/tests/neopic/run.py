"""Run host JNI and Java integration tests. No Android device or private Fusion SDK required."""
import argparse
import ctypes as ct
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ANDROID = HERE.parents[1]
JAVA = ANDROID / "app/src/main/java"
sys.path.insert(0, str(HERE.parent))
from fusion_compile_fixture import FIXTURES

args = argparse.ArgumentParser()
args.add_argument("--library", type=Path, required=True, help="Directory containing the host neopic JNI library")
args.add_argument("--encryption", type=Path, help="Host OFEEncryption shared library to exercise encrypted assets")
args.add_argument("--android-jar", type=Path, required=True)
opt = args.parse_args()
jdk = Path(os.environ["JAVA_HOME"]) / "bin"


def test(folder, sources, name, *arguments):
    subprocess.run([str(jdk / "javac"), "--release", "8", "-Xlint:-options", "-d", folder,
                    "-cp", opt.android_jar, *sources], check=True)
    subprocess.run([str(jdk / "java"), "-Xcheck:jni", "-Djava.library.path=" + str(opt.library.resolve()),
                    "-cp", str(folder) + os.pathsep + str(opt.android_jar), "_DeLib." + name, *arguments], check=True)


fixtures = dict(FIXTURES)
fixtures["Runtime/MMFRuntime"] = fixtures["Runtime/MMFRuntime"].replace("public boolean texPremultiply;",
    "public boolean texPremultiply; public float scaleX=1,scaleY=1;")
fixtures["OpenGL/ES1Renderer"] = "public abstract class ES1Renderer extends GLRenderer {}"
fixtures["Objects/CObject"] = "public class CObject { public static final int HOF_DESTROYED=1; public int hoFlags,ref; public int fixedValue(){return ref;} public Application.CEffectEx hoEffect; public int hoLayer; public short hoOi; }"
fixtures["Application/CRunApp"] = fixtures["Application/CRunApp"].replace("public class CRunApp {",
    """public class CRunApp { public Banks.CImageBank imageBank = new Banks.CImageBank();
    public CRunApp OIList = this; public Object getOIFromHandle(short h){return null;}""")
fixtures["RunLoop/CRun"] = fixtures["RunLoop/CRun"].replace("public class CRun {",
    """public class CRun { public int rh3DisplayX,rh3DisplayY,rh3WindowSx,rh3WindowSy,rh3Scrolling;
    public static int RH3SCROLLING_REDRAWALL=4; public CBkd2 last;
    public void addBackdrop2(CBkd2 item){last=item;}""")
fixtures["RunLoop/CBkd2"] = """public class CBkd2 {
 public int x,y,width,height,spriteFlag,img,inkEffect,inkEffectParam,bkdEffectShader;
 public short colMode,obstacleType,nLayer;
 public int checkOrCreateEffectIfNeeded(Application.CRunApp app,Object oi){return 42;}
}"""
fixtures["Sprites/CSprite"] = "public class CSprite {public static int SF_NOHOTSPOT=1;}"
fixtures["Sprites/CSpriteGen"] = "public class CSpriteGen {public static final short CM_BITMAP=1;}"
fixtures["Banks/CImageBank"] = """public class CImageBank {
 public CImage image;
 public int addImage(android.graphics.Bitmap image,short a,short b,short c,short d,boolean aa) {
    if(image==null)throw new AssertionError(); return 19;
 }
 public CImage getImageFromHandle(int handle){if(handle!=17)throw new AssertionError();return image;}
}"""
fixtures["Banks/CEffectParam"] = """public class CEffectParam {
 public String name; public int nValueType,img_handle=-1;
 public CEffectParam(String name,int type){this.name=name;nValueType=type;}
}"""
fixtures["Application/CEffectEx"] = """import Banks.CEffectParam;
public class CEffectEx {
 public static final int EFFECTPARAM_SURFACE=3;
 CRunApp app; CEffectParam[] eParams; int nParams;
 public CEffectEx(CRunApp a,CEffectParam... params){app=a;eParams=params;nParams=params.length;}
 public int getIndexShader(){return 42;}
 public int getParamIndex(String name){
    for(int i=0;i<nParams;++i)if(eParams[i].name.equals(name))return i;
    return -1;
 }
 public int getParamType(int i){return eParams[i].nValueType;}
}"""
fixtures["RunLoop/CObjInfo"] = "public class CObjInfo { public String oilName; }"
fixtures["Objects/CExtension"] = fixtures["Objects/CExtension"].replace("class CExtension {",
    "class CExtension extends CObject {public CObject source; public CObject getObjectFromFixed(int id){return source;} public Extensions.CRunExtension ext; public RunLoop.CObjInfo hoOiList=new RunLoop.CObjInfo();")
fixtures["Objects/CExtension"] = fixtures["Objects/CExtension"].replace(
    "public void generateEvent(int n,int p){}",
    "public int events,lastEvent=-1; public java.util.function.IntConsumer trigger; public void generateEvent(int n,int p){++events;lastEvent=n;if(trigger!=null)trigger.accept(n);}")
fixtures["Objects/CRCom"] = fixtures["Objects/CRCom"].replace("{", "{public boolean rcChanged;")
fixtures["Extensions/CRunExtension"] = fixtures["Extensions/CRunExtension"].replace(
    "public void reinitDisplay()", "public void getZoneInfos(){} public void reinitDisplay()")
fixtures["Actions/CActExtension"] = fixtures["Actions/CActExtension"].replace("private Object[]", """
 public Objects.CObject getParamObject(RunLoop.CRun r,int n){return (Objects.CObject)args[n];}
 public short getParamShort(RunLoop.CRun r,int n){return (short)getParamExpression(r,n);}
 private Object[]""")
fixtures["Services/CServices"] = "public class CServices {public static int SemiTranspToAlpha(int n){return 255-2*n;}}"
fixtures["OpenGL/GLRenderer"] = fixtures["OpenGL/GLRenderer"].replace("public static GLRenderer", """
 public static final int BOP_COPY=0,BOP_BLEND=1,BOP_RGBAFILTER=4096,BOP_MASK=4095,BOP_EFFECTEX=13;
 public void renderScaledRotatedImageWrapAndFlip(ITexture image,float angle,float sx,float sy,
     int hx,int hy,int x,int y,int w,int h,int shader,int effect,int param,int ox,int oy,int wrap,
     int flipH,int flipV,int filter,int transp) { throw new UnsupportedOperationException(); }
 public static int copies, reads;
 public static boolean failCopy, legacy=false;
 public void readFrameToTexture(ITexture t,int x,int y,int w,int h,int color,boolean intexture){
     if (color!=-1 || intexture || x!=0 || y!=0 || t.getWidth()!=w || t.getHeight()!=h) throw new AssertionError();
     if (failCopy) throw new IllegalStateException("unavailable");
     copies++;
 }
 public boolean readFramePixels(int[] a,int x,int y,int w,int h,android.graphics.Bitmap.Config config){
     reads++;
     if(a.length!=w*h)return false; a[0]=0xff123456;return true;
 }
 public abstract void setEffectShader(int shader);
 public abstract void removeEffectShader();
 public abstract void setSurfaceTextureRepeatAtIndex(ITexture image,String name,int unit,boolean repeat,boolean mode);
 public static GLRenderer""")
fixtures["Banks/CImage"] = """public abstract class CImage extends OpenGL.ITexture {
 public static int live; private int texture,width,height;
 public CImage(boolean aa){live++;}
 public abstract void onDestroy();
 public void createTexture(int w,int h,boolean filter){texture=41;width=w;height=h;}
 public int getWidth(){return width;} public int getHeight(){return height;}
 public int texture(){return texture;} public boolean isEmpty(){return texture==0;}
 public void destroy(){if(texture==0)throw new AssertionError();texture=0;live--;onDestroy();}
}"""
fixtures.update({
    "android/util/Log": """public class Log {
        public static int e(String t,String msg,Throwable ex){throw new AssertionError(msg,ex);}
        public static int w(String t,String msg){throw new AssertionError(msg);} }""",
    "android/app/Activity": """public class Activity extends android.content.Context {
        public Application getApplication(){return new Application();}
        public boolean isFinishing(){return false;} public boolean isDestroyed(){return false;} }""",
    "android/app/Application": """public class Application {
        public interface ActivityLifecycleCallbacks {}
        public void registerActivityLifecycleCallbacks(ActivityLifecycleCallbacks cb){}
        public void unregisterActivityLifecycleCallbacks(ActivityLifecycleCallbacks cb){} }""",
    "android/content/Context": """public class Context {
        public static final String ACTIVITY_SERVICE="activity";
        public Object getSystemService(String name){return null;}
        public java.io.File getFilesDir(){return new java.io.File(System.getProperty("java.io.tmpdir"));}
        public ContentResolver getContentResolver(){throw new AssertionError();}
        public android.content.res.AssetManager getAssets(){return new android.content.res.AssetManager();} }""",
    "android/content/res/AssetManager": """public class AssetManager {
        public String[] list(String dir){return new String[0];}
        public java.io.InputStream open(String name) throws java.io.IOException {
            throw new java.io.FileNotFoundException(name);} }""",
    "android/os/Debug": "public class Debug {public static long getPss(){return 123*1024;} }",
    "android/os/SystemClock": "public class SystemClock {public static long uptimeMillis(){return 500;} }",
    "android/app/ActivityManager": """public class ActivityManager {
        public static class MemoryInfo {public boolean lowMemory;}
        public void getMemoryInfo(MemoryInfo info) {} }""",
    "android/os/Handler": """public class Handler {public Handler(Looper l){}
        public boolean postDelayed(Runnable r,long t){return true;} public void removeCallbacks(Runnable r){} }""",
    "android/os/Looper": "public class Looper { public static Looper getMainLooper(){return new Looper();} }",
    "android/graphics/BitmapFactory": """public class BitmapFactory {
        public static class Options {public boolean inScaled; public Bitmap.Config inPreferredConfig;}
        public static Bitmap decodeStream(java.io.InputStream input, Rect r, Options o) throws java.io.IOException {
            return new Bitmap(javax.imageio.ImageIO.read(input));} }""",
    "android/graphics/Bitmap": """public class Bitmap {
        public enum Config { ARGB_8888 }
        public Config getConfig(){return null;}
        public android.graphics.ColorSpace getColorSpace(){return null;}
        public boolean hasAlpha(){return true;}
        public boolean isPremultiplied(){return false;}
        public enum CompressFormat { PNG, JPEG }
        public static Bitmap createBitmap(int[] p,int off,int stride,int w,int h,Config config){
            java.awt.image.BufferedImage b = new java.awt.image.BufferedImage(w,h,2);
            b.setRGB(0,0,w,h,p,off,stride); return new Bitmap(b);
        }
        public boolean compress(CompressFormat f,int q,java.io.OutputStream out) throws java.io.IOException {
            return javax.imageio.ImageIO.write(image,f.name(),out);
        }
        java.awt.image.BufferedImage image;
        Bitmap(java.awt.image.BufferedImage img){image=img;}
        public int getWidth(){return image.getWidth();} public int getHeight(){return image.getHeight();}
        public void getPixels(int[] p,int off,int stride,int x,int y,int w,int h){image.getRGB(x,y,w,h,p,off,stride);}
        public void recycle(){image=null;} }""",
    "android/opengl/EGLContext": "public class EGLContext {}",
    "android/opengl/EGL14": """public class EGL14 {
        public static EGLContext current=new EGLContext(), EGL_NO_CONTEXT=new EGLContext();
        public static EGLContext eglGetCurrentContext(){return current;} }""",
    "android/opengl/GLES30": """public class GLES30 extends GLES20 {
        public static final int GL_READ_FRAMEBUFFER=14,GL_READ_FRAMEBUFFER_BINDING=15,GL_PIXEL_PACK_BUFFER=16,
            GL_PIXEL_PACK_BUFFER_BINDING=17,GL_PACK_ROW_LENGTH=18,GL_PACK_SKIP_ROWS=19,GL_PACK_SKIP_PIXELS=20;
        public static int[] state={3,4,5,6};
        public static void glGetIntegerv(int k,int[] p,int i){p[i]=state[k-17];}
        public static void glBindBuffer(int k,int b){state[0]=b;}
        public static void glPixelStorei(int k,int n){state[k-17]=n;}
    }""",
    "android/opengl/GLES20": """public class GLES20 {
        public static final int GL_TEXTURE_BINDING_2D=1,GL_UNPACK_ALIGNMENT=2,GL_TEXTURE_2D=3,GL_RGBA=4,GL_UNSIGNED_BYTE=5;
        public static int binding=23,alignment=8,uploads,GL_RENDERER=7937,framebuffer=7,pack=8,readbacks,deleted;
        public static final int GL_VERSION=21, GL_NO_ERROR=0,GL_ACTIVE_TEXTURE=6,GL_FRAMEBUFFER_BINDING=7,GL_PACK_ALIGNMENT=8,
            GL_FRAMEBUFFER=9,GL_COLOR_ATTACHMENT0=10,GL_FRAMEBUFFER_COMPLETE=11;
        public static int glGetError(){return 0;}
        public static void glActiveTexture(int t){}
        public static void glGenFramebuffers(int n,int[] ids,int i){ids[i]=13;}
        public static void glBindFramebuffer(int target,int fbo){framebuffer=fbo;}
        public static void glFramebufferTexture2D(int t,int a,int tex,int name,int level){
            if(framebuffer!=13 || name!=41)throw new AssertionError();}
        public static int glCheckFramebufferStatus(int t){return GL_FRAMEBUFFER_COMPLETE;}
        public static void glDeleteFramebuffers(int n,int[] ids,int i){deleted++;}
        public static void glReadPixels(int x,int y,int w,int h,int f,int type,java.nio.Buffer data){
            if(framebuffer!=13 || pack!=1)throw new AssertionError();
            for(int v:GLES30.state)if(v!=0)throw new AssertionError();
            readbacks++;
            java.nio.ByteBuffer rgba=(java.nio.ByteBuffer)data;
            rgba.putInt(0,0x123456ff);
            rgba.putInt((w*h-1)*4,0xabcdefFF);
        }
        public static String glGetString(int what){return what==GL_VERSION?"OpenGL ES 3.0":"test renderer";}
        public static void glGetIntegerv(int k,int[] p,int i){p[i]=k==1?binding:(k==7||k==15)?framebuffer:k==8?pack:alignment;}
        public static void glBindTexture(int t,int n){binding=n;}
        public static void glPixelStorei(int k,int n){if(k==8)pack=n;else alignment=n;}
        public static void glTexSubImage2D(int t,int l,int x,int y,int w,int h,int f,int type,java.nio.Buffer data){
            if(binding!=41 || alignment!=1 || data.remaining()<4*w*h)throw new AssertionError();
            uploads++;
        } }"""
})
def encrypted_examples(examples, output):
    # Use the shipping C ABI as the writer. No second implementation of the
    # Windows key format or cipher lives in the test suite.
    library = ct.CDLL(str(opt.encryption.resolve()), winmode=0) if os.name == "nt" else ct.CDLL(str(opt.encryption.resolve()))
    key, iv = ct.create_string_buffer(16), ct.create_string_buffer(16)
    raw = "NeoPic-\u6d4b\u8bd5\U0001f680".encode("utf-16le")
    if library.Encryption_DeriveKeyAndIv(raw, ct.c_size_t(len(raw)), key, iv):
        raise RuntimeError("Fixture key generation failed")
    for directory in ("Animation", "9Slice"):
        (output / directory).mkdir(parents=True)
        for source in (examples / directory).iterdir():
            if not source.is_file():
                continue
            data = source.read_bytes()
            result = ct.create_string_buffer(len(data) + 16)
            length = ct.c_size_t()
            if library.Encryption_EncryptBuffer(key, iv, data, ct.c_size_t(len(data)), result,
                                                ct.c_size_t(len(result)), ct.byref(length)):
                raise RuntimeError("Fixture encryption failed")
            (output / directory / source.name).write_bytes(result.raw[:length.value])


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    test(root / "jni", [JAVA / "_DeLib/NeoPicNative.java", HERE / "NativeTest.java"], "NativeTest")
    sources = []
    for key, body in fixtures.items():
        path = root / (key + ".java")
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_text("package " + key.rsplit("/", 1)[0].replace("/", ".") + ";\n" + body)
        sources.append(path)
    config = json.loads((ANDROID / "cmake/NeoPic/toolchain.json").read_text())
    sources += [JAVA / name for name in config["java"]] + [HERE / "AdapterTest.java"]
    examples = ANDROID.parent / "NeoPic/ToInstall/Files/Examples/NeoPic"
    test(root / "adapter", sources, "AdapterTest", examples)
    if opt.encryption:
        encrypted_examples(examples, root / "encrypted")
        test(root / "encrypted-adapter", sources, "AdapterTest", root / "encrypted", "encrypted")
    # Older exporters expose a five-argument method and scale their own copy rectangle.
    renderer = root / "OpenGL/GLRenderer.java"
    legacy = renderer.read_text(encoding="utf-8").replace(
        "int h,int color,boolean intexture){", "int h){ int color=-1; boolean intexture=false;")
    renderer.write_text(legacy.replace("legacy=false", "legacy=true").replace("renderScaledRotatedImageWrapAndFlip", "missingFlip"), encoding="utf-8")
    test(root / "legacy-adapter", sources, "AdapterTest", examples)
