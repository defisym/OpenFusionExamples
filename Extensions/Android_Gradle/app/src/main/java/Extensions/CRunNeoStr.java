package Extensions;

import Actions.CActExtension;
import Animations.CAnimDir;
import Banks.CImage;
import Conditions.CCndExtension;
import Expressions.CValue;
import Objects.CObject;
import OpenGL.GLRenderer;
import RunLoop.CCreateObjectInfo;
import RunLoop.CRun;
import Runtime.MMFRuntime;
import Services.CBinaryFile;
import Services.CFontInfo;
import Services.CRect;
import _DeLib.FusionStorage;
import _DeLib.NeoStrTexture;
import android.opengl.EGL14;
import android.opengl.EGLContext;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.util.Arrays;
import java.util.Locale;

/** Fusion owns the images and event stack. NeoStrRuntime owns text and layout. */
public final class CRunNeoStr extends CRunExtension {
    static { System.loadLibrary("ofe_encryption"); System.loadLibrary("ofe_neostr"); }
    private static final int CONDITION=0, ACTION=1, EXPRESSION=2, SET_FONT=3, SET_COLOR=4,
        FACE=5, TICK=6, DISPLAY=7, RELEASE=8, CONTEXT_LOST=9;
    private static native long newApp();
    private static native void endApp(long app);
    private static native long create(long app, byte[] properties, String text);
    private static native void destroy(long object);
    private static native boolean view(long object, int[] properties, float[] transform);
    private native double call(long object, int op, int id, double a, double b, double c, String text);
    private native boolean font(long object, String file, byte[] bytes, String key, int index);

    private static final class Storage extends FusionStorage {
        static final int ID = 'S' | ('A' << 8) | ('M' << 16) | ('3' << 24);
        long fonts = newApp();
        boolean initialized;
        Storage(CRun run) { super(run.rhApp, MMFRuntime.inst, ID); }
        static Storage get(CRun run) {
            return acquire(run, MMFRuntime.inst, ID, Storage.class, () -> new Storage(run));
        }
        @Override protected void update() {}
        @Override protected void release() { endApp(fonts); fonts = 0; }
    }

    private final NeoStrTexture texture = new NeoStrTexture();
    private final int[] props = new int[8];
    private final float[] transform = new float[3];
    private long object;
    private EGLContext context;
    private String value = "";

    @Override public int getNumberOfConditions() { return 4; }
    @Override public boolean createRunObject(CBinaryFile file, CCreateObjectInfo cob, int version) {
        if (file == null || file.data == null || file.data.length < 230) return false;
        byte[] header = new byte[228];
        file.read(header);
        Storage storage = Storage.get(rh);
        object = create(storage.fonts, header, file.readString());
        if (object == 0) return false;
        if (!storage.initialized) {
            // System fonts are memory mapped once for this Fusion application.
            for (String name : new String[]{"Roboto-Regular.ttf","RobotoStatic-Regular.ttf",
                    "Roboto-Regular-90.ttf","NotoSans-Regular.ttf","NotoSansCJK-Regular.ttc"}) {
                File fileName = new File("/system/fonts", name);
                if (fileName.isFile()) font(object, fileName.getPath(), null, "", -1);
            }
            storage.initialized = true;
        }
        sync();
        return true;
    }

    private void sync() {
        if (!view(object, props, transform)) return;
        ho.hoImgWidth = props[0]; ho.hoImgHeight = props[1];
        ho.hoImgXSpot = props[2]; ho.hoImgYSpot = props[3];
        ho.roc.rcScaleX = transform[0]; ho.roc.rcScaleY = transform[1]; ho.roc.rcAngle = transform[2];
        ho.roc.rcChanged = true;
    }
    private void invalidate() {
        if (object == 0) return;
        boolean current = context != null && context.equals(EGL14.eglGetCurrentContext());
        call(object, current ? RELEASE : CONTEXT_LOST, 0, 0,0,0,null);
        if (current) texture.close(); else texture.contextLost();
        context = null;
    }
    @Override public void destroyRunObject(boolean fast) {
        invalidate();
        long old = object; object = 0;
        destroy(old);
    }
    @Override public void reinitDisplay() { invalidate(); }
    @Override public int handleRunObject() {
        return call(object, TICK, rh.rhApp.gaCxWin, ho.hoX-rh.rhWindowX,
            ho.hoY-rh.rhWindowY,rh.rhApp.gaCyWin,null) != 0 ? REFLAG_DISPLAY : 0;
    }
    @Override public void displayRunObject() {
        EGLContext now = EGL14.eglGetCurrentContext();
        if (object == 0 || EGL14.EGL_NO_CONTEXT.equals(now)) return;
        if (context != null && !context.equals(now)) invalidate();
        context = now;
        call(object,DISPLAY,texture.premultiplied()?1:0,0,0,0,null);
    }
    private int prepare(int w, int h) { return texture.prepare(w,h); }
    private void blit(int image, int x, int y, int w, int h, int smooth) {
        CImage source = image == -1 ? texture.image() : rh.rhApp.imageBank.getImageFromHandle(image);
        if (source == null || source.isEmpty()) return;
        // A negative local origin is represented by a larger image hotspot.
        GLRenderer.inst.renderScaledRotatedImage(source, smooth != 0, transform[2],transform[0],transform[1],
            props[2]-x, props[3]-y, ho.hoX-rh.rhWindowX, ho.hoY-rh.rhWindowY,w,h,
            ho.ros.rsEffectShader,ho.ros.rsEffect,ho.ros.rsEffectParam);
    }
    private int activeImage(int fixed, int frame, int dir, int animation) {
        CObject active = ho.getObjectFromFixed(fixed);
        if (active == null || (active.hoFlags & CObject.HOF_DESTROYED) != 0 ||
            active.roa == null || active.roa.raAnimOffset == null || animation < 0 ||
            dir < 0 || dir >= active.roa.raAnimOffset.anDirs.length || frame < 0) return -1;
        CAnimDir direction = active.roa.raAnimOffset.anDirs[dir];
        return direction == null || frame >= direction.adFrames.length ? -1 : direction.adFrames[frame];
    }
    private void onEvent(int id) { if (object != 0) ho.generateEvent(id,0); }
    private void setResult(String text) { value = text; }

    private void load(String path, String key, int index) {
        if (path == null || path.isEmpty()) return;
        File file = new File(path);
        if (file.isDirectory() && index < 0) {
            File[] entries = file.listFiles();
            if (entries == null) return;
            Arrays.sort(entries);
            for (File entry : entries) {
                String name = entry.getName().toLowerCase(Locale.ROOT);
                if (entry.isFile() && (!key.isEmpty() || name.endsWith(".ttf") || name.endsWith(".ttc")
                        || name.endsWith(".otf") || name.endsWith(".otc")))
                    font(object,entry.getAbsolutePath(),null,key,-1);
            }
        } else if (file.isFile() && file.canRead()) {
            font(object,file.getAbsolutePath(),null,key,index);
        } else {
            // Use Fusion for embedded files, OBB and scoped content URIs.
            if (path.startsWith("http:") || path.startsWith("https:")) return;
            Application.CRunApp.HFile source = rh.rhApp.openHFile(path);
            if (source == null) return;
            try {
                if (source.stream == null) return;
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] block = new byte[32768];
                int n;
                while ((n=source.stream.read(block)) != -1) out.write(block,0,n);
                font(object,null,out.toByteArray(),key,index);
            } catch (IOException ignored) {
                // An unreadable asset leaves the current fonts unchanged.
            } finally { source.close(); }
        }
    }
    @Override public boolean condition(int id, CCndExtension cnd) {
        switch (id) {
            case 0: case 1: return call(object,CONDITION,id,0,0,0,cnd.getParamExpString(rh,0)) != 0;
            case 2: return call(object,CONDITION,id,0,0,0,null) != 0;
            case 3: return call(object,CONDITION,id,cnd.getParamExpression(rh,0)-ho.hoX,
                cnd.getParamExpression(rh,1)-ho.hoY,0,cnd.getParamExpString(rh,2)) != 0;
            default: return false;
        }
    }
    @Override public void action(int id, CActExtension act) {
        double a=0,b=0,c=0;
        String s=null;
        switch (id) {
            case 0: case 10: case 25: a=act.getParamExpression(rh,0); b=act.getParamExpression(rh,1); break;
            case 1: case 6: case 7: case 27: case 28: case 34: s=act.getParamExpString(rh,0); break;
            case 2: case 3: case 4: case 5: case 16: case 17: case 20: case 30: case 31:
                a=act.getParamExpression(rh,0); break;
            case 8: case 19:
                a=act.getParamExpression(rh,0); b=act.getParamExpression(rh,1); c=act.getParamExpression(rh,2); break;
            case 9: case 14: case 26: case 33: a=act.getParamExpDouble(rh,0); b=act.getParamExpDouble(rh,1); break;
            case 11: case 15: a=act.getParamExpDouble(rh,0); break;
            case 12: load(act.getParamExpString(rh,0),act.getParamExpString(rh,1),-1); return;
            case 13: case 18: {
                CObject target=act.getParamObject(rh,0);
                if (id==18) s=act.getParamExpString(rh,1);
                if (target==null || (target.hoFlags & CObject.HOF_DESTROYED)!=0) return;
                a=target.fixedValue();
                break;
            }
            case 21: case 22: case 23: case 32: break;
            case 24: a=act.getParamExpDouble(rh,0); b=act.getParamExpression(rh,1); break;
            case 29: a=act.getParamExpDouble(rh,0); s=act.getParamExpString(rh,1); break;
            default: return;
        }
        call(object,ACTION,id,a,b,c,s);
        if (id==0 || (id>=8 && id<=11)) sync();
        else if (object!=0) ho.roc.rcChanged=true;
    }
    @Override public CValue expression(int id) {
        int a=0,b=0;
        String s=null;
        CValue result=new CValue(0);
        switch (id) {
            case 16: {
                String file=ho.getExpParam().getString();
                String key=ho.getExpParam().getString();
                int index=ho.getExpParam().getInt();
                value="";
                if(index>=0) load(file,key,index);
                result.forceString(value); return result;
            }
            case 17: case 18: case 29: case 39: a=ho.getExpParam().getInt(); break;
            case 24: case 26: case 31:
                s=ho.getExpParam().getString(); a=ho.getExpParam().getInt();
                if (id==31) b=ho.getExpParam().getInt();
                break;
            case 25: case 27: s=ho.getExpParam().getString(); break;
        }
        value="";
        double number=call(object,EXPRESSION,id,a,b,0,s);
        switch(id) {
            case 0: case 24: case 25: case 29: case 31: case 37: case 39: case 40: case 43: case 44:
                result.forceString(value); break;
            case 13: case 14: case 15: case 19: case 20: case 21: case 32: case 35: case 36: case 41: case 42:
                result.forceDouble(number); break;
            default: result.forceInt((int)number);
        }
        return result;
    }
    @Override public CFontInfo getRunObjectFont() {
        CFontInfo f=new CFontInfo();
        call(object,FACE,0,0,0,0,null);
        f.lfFaceName=value; f.lfHeight=Math.abs(props[4]); f.lfWeight=props[5];
        f.lfItalic=(byte)(props[6]&1); f.lfUnderline=(byte)((props[6]>>1)&1);
        f.lfStrikeOut=(byte)((props[6]>>2)&1);
        return f;
    }
    @Override public void setRunObjectFont(CFontInfo f, CRect rc) {
        call(object,SET_FONT,0,-Math.abs(f.lfHeight),f.lfWeight,
            (f.lfItalic!=0?1:0)|(f.lfUnderline!=0?2:0)|(f.lfStrikeOut!=0?4:0),f.lfFaceName);
        if (rc!=null) call(object,ACTION,0,rc.right-rc.left,rc.bottom-rc.top,0,null);
        sync();
    }
    @Override public int getRunObjectTextColor() { return props[7]; }
    @Override public void setRunObjectTextColor(int rgb) { call(object,SET_COLOR,rgb,0,0,0,null); sync(); }
}
