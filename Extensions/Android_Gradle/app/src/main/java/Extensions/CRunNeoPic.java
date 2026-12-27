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
    private boolean library, displayed;
    private final CValue result = new CValue(0);
    // Screen XY, unscaled WH and hotspot, rotated bounds WH and hotspot,
    // resampling, animated, composed RGBA. Scales are positive after C++ flips.
    private final int[] info = new int[13];
    private final float[] transform = new float[3];

    @Override public int getNumberOfConditions() { return 10; }
    @Override public boolean createRunObject(CBinaryFile file, CCreateObjectInfo cob, int version) {
        ho.hoImgWidth = file.readUnsignedShort();
        ho.hoImgHeight = file.readUnsignedShort();
        library = file.readByte() != 0;
        file.readByte(); // Windows surface callback flag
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
            image.draw(info, transform, ho.ros.rsEffectShader, effect, param);
        } catch (Exception ex) { failure(ex); }
    }

    @Override public boolean condition(int id, CCndExtension cnd) {
        String path = id == 4 ? normalize(cnd.getParamExpString(rh, 0)) : "";
        return live() && (id == 0 || id == 5 || NeoPicNative.condition(storage.handle, object, id, path));
    }
    private static String normalize(String path) { return path.replace('\\', '/'); }
    private long peer(CActExtension act) {
        CObject selected = act.getParamObject(rh, 0);
        if (!(selected instanceof CExtension)) return 0;
        CRunExtension other = ((CExtension) selected).ext;
        if (!(other instanceof CRunNeoPic)) return 0;
        CRunNeoPic target = (CRunNeoPic)other;
        return target.storage == storage ? target.object : 0;
    }

    @Override public void action(int id, CActExtension act) {
        long other = 0;
        String path = "", key = "", list = "";
        double x = 0, y = 0, z = 0;
        switch (id) {
            case 0: case 4: case 34: case 43:
                path = act.getParamExpString(rh, 0); key = act.getParamExpString(rh, 1); break;
            case 25: {
                other = peer(act);
                path = act.getParamExpString(rh, 1);
                key = act.getParamExpString(rh, 2);
                String name = act.getParamExpString(rh, 3);
                try {
                    if (live() && !library && samplers.set(storage, object, currentEffect(), other,
                                                          normalize(path), key, name))
                        ho.roc.rcChanged = true;
                } catch (Exception ex) { failure(ex); }
                return;
            }
            case 1: case 33: case 42:
                other = peer(act);
                path = act.getParamExpString(rh, 1); key = act.getParamExpString(rh, 2); break;
            case 18: case 27:
                x = act.getParamExpression(rh, 0);
                path = act.getParamExpString(rh, 1);
                if (id == 18) key = act.getParamExpString(rh, 2);
                if (x != 0) return; // Native Windows vector pointers are not portable.
                break;
            case 19:
                path = act.getParamExpString(rh, 0); key = act.getParamExpString(rh, 1); break;
            case 20: x = act.getParamExpression(rh, 0); break;
            case 21: case 26:
                list = act.getParamExpString(rh, 0); path = act.getParamExpString(rh, 1);
                if (id == 26) key = act.getParamExpString(rh, 2);
                break;
            case 3: path = act.getParamExpString(rh, 0); break;
            case 8: other = peer(act); path = act.getParamExpString(rh, 1); break;
            case 17: other = peer(act); x = act.getParamExpression(rh, 1); break;
            case 5: case 16:
                x = act.getParamExpression(rh, 0); y = act.getParamExpression(rh, 1);
                z = act.getParamExpression(rh, 2); break;
            case 6: case 10: case 28:
                x = act.getParamExpDouble(rh, 0); y = act.getParamExpDouble(rh, 1); break;
            case 7: case 14: case 36: case 39: case 40: case 41:
                x = act.getParamExpDouble(rh, 0); break;
            case 2: case 9: case 35: case 37: case 38: case 44: case 45: break;
            default: consumeUnsupported(id, act); return;
        }
        if (!live()) return;
        try {
            NeoPicNative.action(storage.handle, object, storage, id, other, normalize(path), x, y, z, key, list);
            if (!library) { getZoneInfos(); ho.roc.rcChanged = true; }
        } catch (Exception ex) { failure(ex); }
    }

    // Parameter contracts from Main.cpp. Unsupported actions have no side effects.
    private void consumeUnsupported(int id, CActExtension a) {
        String types;
        switch (id) {
            case 11: a.getParamShort(rh, 0); return;
            case 12: case 13: case 22: types = "n"; break;
            case 15: types = "s"; break;
            case 23: types = "ns"; break;
            case 24: types = "nnn"; break;
            case 29: types = "sss"; break;
            case 31: types = "sssnn"; break;
            case 32: types = "nn"; break;
            default: return;
        }
        for (int i = 0; i < types.length(); ++i) {
            if (types.charAt(i) == 's') a.getParamExpString(rh, i);
            else a.getParamExpression(rh, i);
        }
    }
    private static String name(String path) { return path.substring(path.lastIndexOf('/') + 1); }
    private static String relative(String file, String base) {
        String root = base.endsWith("/") ? base : base + "/";
        return file.startsWith(root) ? file.substring(root.length()) : file;
    }
    @Override public CValue expression(int id) {
        String path = (id == 9 || id == 14 || id == 15) && live()
                ? NeoPicNative.text(storage.handle, object, 14) : "";
        switch (id) {
            case 9: result.forceString(name(path)); break;
            case 16: case 31: result.forceString(""); break;
            case 11: case 12: case 13: ho.getExpParam(); ho.getExpParam(); result.forceInt(0); break;
            case 14: result.forceString(path); break;
            case 15: result.forceString(relative(path, normalize(ho.getExpParam().getString()))); break;
            case 19: result.forceString(name(normalize(ho.getExpParam().getString()))); break;
            case 20:
                String file = normalize(ho.getExpParam().getString());
                result.forceString(relative(file, normalize(ho.getExpParam().getString()))); break;
            case 22: ho.getExpParam(); result.forceString(""); break;
            case 23: case 24: case 25: ho.getExpParam(); result.forceInt(0); break;
            case 10: case 26: case 33: result.forceString(live() ? NeoPicNative.text(storage.handle, object, id) : ""); break;
            default:
                double value = live() ? NeoPicNative.number(storage.handle, object, id) : 0;
                if ((id >= 6 && id <= 8) || id == 30) result.forceDouble(value);
                else result.forceInt((int)value);
        }
        return result;
    }
}
