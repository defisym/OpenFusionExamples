package Extensions;

import Actions.CActExtension;
import Application.CEffectEx;
import Application.NeoPicEffect;
import Conditions.CCndExtension;
import Expressions.CValue;
import Objects.CExtension;
import Objects.CObject;
import OpenGL.GLRenderer;
import RunLoop.CCreateObjectInfo;
import Runtime.MMFRuntime;
import Services.CBinaryFile;
import Services.CServices;
import _DeLib.NeoPicImage;
import _DeLib.NeoPicNative;
import _DeLib.NeoPicStorage;
import android.util.Log;

/** Fusion V1 adapter. Native code owns textures, libraries, playback and composition. */
public final class CRunNeoPic extends CRunExtension {
    private NeoPicStorage storage;
    private NeoPicImage image;
    private final NeoPicEffect samplers = new NeoPicEffect();
    private long object;
    private boolean library, displayed, callback;
    private final CValue result = new CValue(0);
    // Screen XY, unscaled WH and hotspot, rotated bounds WH and hotspot,
    // resampling, animated, composed RGBA, optional draw-time flip bits.
    private int[] info = new int[NeoPicImage.canFlip() ? 14 : 13];
    private final float[] transform = new float[3];

    @Override public int getNumberOfConditions() { return 10; }
    @Override public boolean createRunObject(CBinaryFile file, CCreateObjectInfo cob, int version) {
        ho.hoImgWidth = file.readUnsignedShort();
        ho.hoImgHeight = file.readUnsignedShort();
        library = file.readByte() != 0;
        callback = file.readByte() != 0;
        boolean keep = file.readByte() != 0;
        file.readByte(); // Windows HWA preference
        boolean filter = file.readByte() != 0;
        file.skipBytes(3);
        int limit = file.readInt();
        file.readInt(); // Reserved size threshold, unused by Windows
        boolean clean = file.readByte() != 0;
        file.skipBytes(3);
        int anchor = file.readInt();
        storage = NeoPicStorage.get(rh, MMFRuntime.inst);
        object = NeoPicNative.create(storage.handle, ho.hoOiList.oilName, library, keep, filter, anchor, clean, limit);
        if (object != 0 && callback) change(13,0,"",1,0,0,"","");
        return object != 0;
    }
    private CEffectEx currentEffect() {
        return (ho.ros.rsEffect & GLRenderer.BOP_MASK) == GLRenderer.BOP_EFFECTEX ? ho.hoEffect : null;
    }
    private boolean live() { return object != 0 && storage.live(); }
    @Override public void reinitDisplay() {
        samplers.detach(storage);
        if (image != null) { storage.detach(image); image = null; }
    }
    @Override public void pauseRunObject() {
        // Preserve pending screenshots while the old EGL context is still current.
        if (live()) {
            try { NeoPicNative.preserveCaptures(storage.handle); }
            catch (RuntimeException ex) { failure(ex); }
        }
    }
    @Override public void destroyRunObject(boolean fast) {
        reinitDisplay();
        if (object != 0) NeoPicNative.close(storage.handle, object);
        object = 0;
    }
    private void failure(Exception ex) { Log.e("OFE.NeoPic", "NeoPic operation failed", ex); }

    @Override public int handleRunObject() {
        if (!live()) return 0;
        try {
            if (!library) samplers.sync(storage, object, currentEffect());
            int completed = NeoPicNative.tick(storage.handle, object, storage);
            for (int i = 0; i < completed && live(); ++i) ho.generateEvent(library ? 0 : 5, 0);
            if (live() && !library) getZoneInfos();
        } catch (Exception ex) { failure(ex); }
        return library ? 0 : REFLAG_DISPLAY;
    }

    private long prepare() {
        if (!live() || library) return 0;
        int effect = ho.ros.rsEffect;
        int rgba = -1;
        if ((effect & GLRenderer.BOP_RGBAFILTER) != 0) rgba = ho.ros.rsEffectParam;
        else if ((effect & GLRenderer.BOP_MASK) == GLRenderer.BOP_BLEND)
            rgba = (CServices.SemiTranspToAlpha(ho.ros.rsEffectParam) << 24) | 0xffffff;
        if (info.length > 13 && !NeoPicImage.canFlip()) info = new int[13];
        long token = NeoPicNative.frame(storage.handle, object, ho.hoX, ho.hoY,
                                       rh.rhWindowX, rh.rhWindowY, rgba, info, transform);
        if (token != 0) {
            displayed = true;
            ho.hoImgWidth = info[6]; ho.hoImgHeight = info[7];
            ho.hoImgXSpot = info[8]; ho.hoImgYSpot = info[9];
            ho.roc.rcScaleX = transform[0]; ho.roc.rcScaleY = transform[1]; ho.roc.rcAngle = transform[2];
        } else if (displayed) {
            ho.hoImgWidth = ho.hoImgHeight = ho.hoImgXSpot = ho.hoImgYSpot = 0;
            reinitDisplay();
            displayed = false;
        }
        return token;
    }
    @Override public void getZoneInfos() { prepare(); }
    @Override public void displayRunObject() {
        try {
            if (live() && !library) samplers.sync(storage, object, currentEffect());
            long token = prepare();
            if (token == 0) { reinitDisplay(); return; }
            image = storage.bind(image, object, token, info);
            if (image == null) return;
            int effect = ho.ros.rsEffect, param = ho.ros.rsEffectParam;
            if (info[11] != 0 && (effect & GLRenderer.BOP_MASK) != GLRenderer.BOP_EFFECTEX) {
                if ((effect & GLRenderer.BOP_MASK) == GLRenderer.BOP_BLEND) effect = GLRenderer.BOP_COPY;
                effect |= GLRenderer.BOP_RGBAFILTER;
                param = info[12];
            }
            samplers.apply(storage, object, ho.ros.rsEffectShader);
            if (!image.draw(info, transform, ho.ros.rsEffectShader, effect, param)) {
                // Retry this event with an actual mirrored bitmap.
                token = prepare();
                if (token == 0) return;
                image = storage.bind(image, object, token, info);
                if (image == null) return;
                samplers.apply(storage, object, ho.ros.rsEffectShader);
                image.draw(info, transform, ho.ros.rsEffectShader, effect, param);
            }
        } catch (Exception ex) { failure(ex); }
    }

    @Override public boolean condition(int id, CCndExtension cnd) {
        String path = id == 4 ? normalize(cnd.getParamExpString(rh, 0)) : "";
        return live() && (id == 0 || id == 5 || NeoPicNative.condition(storage.handle, object, id, path));
    }
    private static String normalize(String path) { return path.replace('\\', '/'); }
    private CRunNeoPic selected(CActExtension act) {
        CObject selected = act.getParamObject(rh,0);
        if (!(selected instanceof CExtension)) return null;
        CRunExtension other = ((CExtension)selected).ext;
        if (!(other instanceof CRunNeoPic)) return null;
        CRunNeoPic target = (CRunNeoPic)other;
        return target.storage == storage && target.live() ? target : null;
    }
    private void change(int id, long other, String path, double x, double y, double z, String key, String list) {
        NeoPicNative.action(storage.handle,object,storage,id,other,path,x,y,z,key,list);
        if (id == 13) callback = x != 0;
        if (id != 22 && id != 0 && id != 4) return;
        boolean begin = true;
        while (live()) {
            int event = NeoPicNative.eventStep(storage.handle,object,begin);
            if (event < 0) return;
            begin = false;
            ho.generateEvent(event,0);
        }
    }
    private boolean ensure(String path, String key) {
        if (!live()) return false;
        if (!library || !callback || NeoPicNative.condition(storage.handle,object,4,path)) return true;
        change(0,0,path,0,0,0,key,"");
        return live() && NeoPicNative.condition(storage.handle,object,4,path);
    }

    @Override public void action(int id, CActExtension act) {
        try { dispatch(id,act); }
        catch (Exception ex) { failure(ex); }
    }

    private void dispatch(int id, CActExtension act) throws Exception {
        CRunNeoPic target = id == 1 || id == 8 || id == 17 || id == 25 || id == 33 || id == 42
                ? selected(act) : null;
        long other = target == null ? 0 : target.object;
        String path = "", key = "", list = "";
        double x = 0, y = 0, z = 0;
        switch (id) {
            case 0: case 4: case 34: case 43:
                path = act.getParamExpString(rh, 0); key = act.getParamExpString(rh, 1); break;
            case 25: {
                path = act.getParamExpString(rh, 1);
                key = act.getParamExpString(rh, 2);
                String name = act.getParamExpString(rh, 3);
                path = normalize(path);
                if (live() && !library && target != null && target.library && target.ensure(path,key) && live()
                        && samplers.set(storage,object,currentEffect(),other,path,key,name))
                    ho.roc.rcChanged = true;
                return;
            }
            case 1: case 33: case 42:
                path = act.getParamExpString(rh, 1); key = act.getParamExpString(rh, 2); break;
            case 18: case 27: {
                x = act.getParamExpression(rh, 0);
                path = act.getParamExpString(rh, 1);
                if (id == 18) key = act.getParamExpString(rh, 2);
                // Zero keeps the folder operation. Unresolved values may be NeoPic handles.
                String[] names = x == 0 ? null : _DeLib.StringListRef.resolve(ho, (int)x);
                if (names != null) {
                    for (String name : names) if (name == null || name.contains("|")) return;
                    list = String.join("|", names);
                    id = id == 18 ? 26 : 21;
                    x = 0;
                }
                break;
            }
            case 19:
                path = act.getParamExpString(rh, 0); key = act.getParamExpString(rh, 1); break;
            case 11: {
                short obstacle = act.getParamShort(rh,0);
                if (live() && !library) storage.backdrop(object,rh,ho,obstacle);
                return;
            }
            case 12: case 13: case 20: case 22: x = act.getParamExpression(rh,0); break;
            case 15: path = act.getParamExpString(rh,0); break;
            case 23:
                x = act.getParamExpression(rh,0); path = act.getParamExpString(rh,1); break;
            case 24:
                x = act.getParamExpression(rh,0); y = act.getParamExpDouble(rh,1);
                z = act.getParamExpression(rh,2); break;
            case 29: case 31: {
                path = normalize(act.getParamExpString(rh,0));
                key = act.getParamExpString(rh,1);
                String output = normalize(act.getParamExpString(rh,2));
                int w = id == 31 ? act.getParamExpression(rh,3) : 0;
                int h = id == 31 ? act.getParamExpression(rh,4) : 0;
                if (ensure(path,key)) storage.save(object,id,path,key,output,w,h);
                return;
            }
            case 30:
                if (live()) storage.capture(object,rh);
                if (live() && !library) { getZoneInfos(); ho.roc.rcChanged = true; }
                return;
            case 32:
                x = act.getParamExpression(rh,0); y = act.getParamExpression(rh,1); break;
            case 21: case 26:
                list = act.getParamExpString(rh, 0); path = act.getParamExpString(rh, 1);
                if (id == 26) key = act.getParamExpString(rh, 2);
                break;
            case 3: path = act.getParamExpString(rh, 0); break;
            case 8: path = act.getParamExpString(rh, 1); break;
            case 17: x = act.getParamExpression(rh, 1); break;
            case 5: case 16:
                x = act.getParamExpression(rh, 0); y = act.getParamExpression(rh, 1);
                z = act.getParamExpression(rh, 2); break;
            case 6: case 10: case 28:
                x = act.getParamExpDouble(rh, 0); y = act.getParamExpDouble(rh, 1); break;
            case 7: case 14: case 36: case 39: case 40: case 41:
                x = act.getParamExpDouble(rh, 0); break;
            case 2: case 9: case 35: case 37: case 38: case 44: case 45: break;
            default: return;
        }
        path = normalize(path);
        if (id == 1 && target != null && !target.ensure(path,key)) return;
        if (!live()) return;
        change(id,other,path,x,y,z,key,list);
        if (live() && !library) { getZoneInfos(); ho.roc.rcChanged = true; }
    }
    private static String name(String path) { return path.substring(path.lastIndexOf('/') + 1); }
    private static String relative(String file, String base, boolean current) {
        // E15 always skips a separator. E20 accepts a base ending in one.
        int start = base.length() + (current || !base.endsWith("/") ? 1 : 0);
        return start <= file.length() ? file.substring(start) : file;
    }
    private String rendererName() {
        if (android.opengl.EGL14.EGL_NO_CONTEXT.equals(android.opengl.EGL14.eglGetCurrentContext())) return "";
        String name = android.opengl.GLES20.glGetString(android.opengl.GLES20.GL_RENDERER);
        return name == null ? "" : name;
    }
    @Override public CValue expression(int id) {
        String path = (id == 9 || id == 14 || id == 15) && live()
                ? NeoPicNative.text(storage.handle, object, 14) : "";
        switch (id) {
            case 9: result.forceString(name(path)); break;
            case 11: case 32: {
                String file = id == 11 ? normalize(ho.getExpParam().getString()) : "";
                String key = id == 11 ? ho.getExpParam().getString() : "";
                int handle = 0;
                try {
                    if (live() && (id == 32 || ensure(file,key)))
                        handle = NeoPicNative.imageHandle(storage.handle,object,storage,id,file,key);
                } catch (Exception ex) { failure(ex); }
                result.forceInt(handle);
                break;
            }
            case 12: case 13: {
                int coord = ho.getExpParam().getInt();
                boolean real = ho.getExpParam().getInt() != 0;
                result.forceInt(live() ? NeoPicNative.coordinate(storage.handle,object,id,coord,real,
                        id == 12 ? rh.rh3DisplayX : rh.rh3DisplayY,
                        id == 12 ? rh.rh3WindowSx : rh.rh3WindowSy) : 0);
                break;
            }
            case 14: result.forceString(path); break;
            case 15: result.forceString(relative(path, normalize(ho.getExpParam().getString()), true)); break;
            case 19: result.forceString(name(normalize(ho.getExpParam().getString()))); break;
            case 20:
                String file = normalize(ho.getExpParam().getString());
                result.forceString(relative(file, normalize(ho.getExpParam().getString()), false)); break;
            case 21: result.forceInt((int)(android.os.Debug.getPss()/1024)); break;
            case 22: result.forceString(ho.getExpParam().getInt() == 0 ? rendererName() : ""); break;
            case 34: result.forceInt(rendererName().isEmpty() ? 0 : 1); break;
            case 23:
                result.forceInt(ho.getExpParam().getInt() == 0 && live() ? storage.textureMB() : 0);
                break;
            case 24: case 25: ho.getExpParam(); result.forceInt(-1); break;
            case 10: case 16: case 26: case 31: case 33: result.forceString(live() ? NeoPicNative.text(storage.handle, object, id) : ""); break;
            default:
                double value = live() ? NeoPicNative.number(storage.handle, object, id) : 0;
                if ((id >= 6 && id <= 8) || id == 30) result.forceDouble(value);
                else result.forceInt((int)value);
        }
        return result;
    }
}
