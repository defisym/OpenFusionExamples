package Extensions;

import Actions.CActExtension;
import Conditions.CCndExtension;
import Expressions.CValue;
import Objects.CObject;
import OpenGL.GLRenderer;
import RunLoop.CCreateObjectInfo;
import Runtime.MMFRuntime;
import Services.CBinaryFile;
import Services.CServices;
import _3rdLib.ObjectSelectionClass;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Fusion argument, event and object access. FuncABI owns all function state. */
public final class CRunFunc extends CRunExtension {
    private static final int CONDITION = 0, ACTION = 1, EXPRESSION = 2;
    private static native String signature(int group, int id);
    private static native long create();
    private static native void destroy(long handle);
    private native double invoke(long handle, int group, int id, String[] strings, double[] numbers);

    private static final String[][] types = {new String[15], new String[29], new String[32]};
    static {
        System.loadLibrary("ofe_func");
        for (int g = 0; g < types.length; ++g)
            for (int i = 0; i < types[g].length; ++i) types[g][i] = signature(g, i);
    }
    private long handle;
    private ObjectSelectionClass selection;
    private boolean scopeEnabled, keepScope;
    private final Map<String, ObjectSelectionClass.Scope> scopes = new HashMap<>();
    private List<CObject> iteration;
    private String iterationName;
    private CObject current;

    @Override public int getNumberOfConditions() { return types[CONDITION].length; }

    @Override public boolean createRunObject(CBinaryFile file, CCreateObjectInfo cob, int version) {
        if (handle != 0) destroyRunObject(false);
        // generateEvent already saves the expression token in this Runtime.
        file.readByte();
        scopeEnabled = file.readByte() != 0;
        keepScope = file.readByte() != 0 && scopeEnabled;
        selection = new ObjectSelectionClass(rh.rhApp);
        handle = create();
        return handle != 0;
    }

    @Override public void destroyRunObject(boolean fast) {
        destroy(handle);
        handle = 0;
        scopes.clear();
        iteration = null;
        current = null;
        iterationName = null;
    }
    @Override public int handleRunObject() { return REFLAG_ONESHOT; }

    // Called synchronously by the C++ call frame. Each nested ACE gets its own arguments.
    private boolean dispatch(int id) {
        long owner = handle;
        if (id == 0) ho.generateEvent(0, 0);
        else if (id == 9 && iteration != null) {
            for (CObject object : iteration) {
                if (handle != owner) break;
                if (valid(object)) {
                    current = object;
                    try { ho.generateEvent(9, 0); }
                    finally { current = null; }
                }
            }
        }
        return owner != 0 && handle == owner;
    }

    @Override public boolean condition(int id, CCndExtension cnd) {
        if (handle == 0 || id < 0 || id >= types[CONDITION].length) return false;
        switch (id) {
            case 9: {
                int oil = ObjectSelectionClass.GetOil(cnd, rh, 0);
                String name = cnd.getParamExpString(rh, 1);
                if (!valid(current) || !iterationName.equals(name) || !selection.ObjectIsOfType(current, oil)) return false;
                selection.SelectOneObject(current);
                return true;
            }
            case 10: selection.SelectAll(ObjectSelectionClass.GetOil(cnd, rh, 0)); return true;
            case 11: return false; // RunOnly
            case 12: return rh.rhApp.parentApp != null;
            case 13: return selection.OILHasObject(cnd.getParamExpString(rh, 0));
            default:
                String sig = types[CONDITION][id];
                if (sig.charAt(1) == 'i')
                    return invoke(handle, CONDITION, id, null, new double[]{cnd.getParamExpression(rh, 0),0,0,0,0}) != 0;
                String[] strings = new String[5];
                for (int i = 0; i < sig.length() - 1; ++i) strings[i] = cnd.getParamExpString(rh, i);
                return invoke(handle, CONDITION, id, strings, null) != 0;
        }
    }

    @Override public void action(int id, CActExtension act) {
        if (handle == 0 || id < 0 || id >= types[ACTION].length) return;
        String sig = types[ACTION][id];
        String[] strings = new String[5];
        double[] numbers = new double[5];
        CObject object = null;
        int oil = -1;
        for (int i = 0; i < sig.length() - 1; ++i) {
            switch (sig.charAt(i+1)) {
                case 's': strings[i] = act.getParamExpString(rh, i); break;
                case 'f': numbers[i] = act.getParamExpDouble(rh, i); break;
                case 'i': numbers[i] = act.getParamExpression(rh, i); break;
                case 'o':
                    if (id == 15 || id == 28) oil = ObjectSelectionClass.GetOil(act, rh, i);
                    else object = act.getParamObject(rh, i);
                    break;
            }
        }
        switch (id) {
            case 2: case 3:
                selection.KeepScopeCall(keepScope, () -> invoke(handle, ACTION, id, strings, numbers));
                break;
            case 15: case 28: iterate(id, oil, strings, numbers); break;
            case 18: case 20: case 21: break; // Debug assert and disabled WinToast
            case 19:
                if (numbers[0] != 0) {
                    String message = strings[1].isEmpty() ? "Message" : strings[1];
                    MMFRuntime.inst.runOnUiThread(() -> new android.app.AlertDialog.Builder(MMFRuntime.inst)
                        .setTitle("Alert").setMessage(message).setPositiveButton("OK", null).show());
                }
                break;
            case 22: case 23: case 24: case 25:
                setEffect(id % 2 == 0 ? object : fixed((int)numbers[0]), id <= 23, (int)numbers[1]);
                break;
            case 26: if (scopeEnabled) scopes.put(strings[0], selection.SaveScope()); break;
            case 27: {
                ObjectSelectionClass.Scope saved = scopes.remove(strings[0]);
                if (saved != null) {
                    saved.RestoreActionState(rh.rhApp);
                    selection.RestoreScope(saved);
                }
                break;
            }
            default: invoke(handle, ACTION, id, strings, numbers);
        }
    }

    private void iterate(int id, int oil, String[] strings, double[] numbers) {
        List<CObject> snapshot = new ArrayList<>();
        selection.ForEach(oil, new ObjectSelectionClass.ForEachCallBackClass() {
            @Override public void ForEachCallBack(CObject object) { snapshot.add(object); }
        }, selection.ObjectIsSelected(oil) ? ObjectSelectionClass.ForEachFlag_SelectedOnly
                                           : ObjectSelectionClass.ForEachFlag_Default);
        if (snapshot.isEmpty()) return;
        List<CObject> previous = iteration;
        String name = iterationName;
        CObject saved = current;
        iteration = snapshot;
        iterationName = strings[1];
        try { selection.KeepScopeCall(keepScope, () -> invoke(handle, ACTION, id, strings, numbers)); }
        finally {
            if (handle != 0) { iteration = previous; iterationName = name; current = saved; }
        }
    }

    @Override public CValue expression(int id) {
        if (id < 0 || id >= types[EXPRESSION].length) return new CValue(0);
        String sig = types[EXPRESSION][id];
        boolean text = sig.charAt(0) == 's';
        String[] strings = sig.indexOf('s') >= 0 ? new String[5] : null;
        double[] numbers = sig.indexOf('i') >= 0 || sig.indexOf('f') >= 0 ? new double[5] : null;
        for (int i = 0; i < sig.length() - 1; ++i) {
            CValue value = ho.getExpParam();
            switch (sig.charAt(i+1)) {
                case 's': strings[i] = value.getString(); break;
                case 'i': numbers[i] = value.getInt(); break;
                case 'f': numbers[i] = value.getDouble(); break;
            }
        }
        if (id == 30) return new CValue(alpha(fixed((int)numbers[0])));
        if (handle == 0) return text ? new CValue("") : new CValue(0);
        double result = invoke(handle, EXPRESSION, id, strings, numbers);
        if (text) return new CValue(strings[0] == null ? "" : strings[0]);
        return result == (int)result ? new CValue((int)result) : new CValue(result);
    }

    private boolean valid(CObject object) {
        return object != null && (object.hoFlags & CObject.HOF_DESTROYED) == 0 &&
            object.hoNumber >= 0 && object.hoNumber < rh.rhObjectList.length && rh.rhObjectList[object.hoNumber] == object;
    }

    private CObject fixed(int value) {
        int slot = value & 65535;
        CObject o = slot < rh.rhObjectList.length ? rh.rhObjectList[slot] : null;
        return valid(o) && o.fixedValue() == value ? o : null;
    }

    private int alpha(CObject o) {
        if (o == null || o.ros == null) return 0;
        int effect = o.ros.rsEffect;
        if ((effect & GLRenderer.BOP_MASK) == GLRenderer.BOP_EFFECTEX && o.hoEffect != null)
            return 255 - (o.hoEffect.getRGBA() >>> 24);
        if ((effect & GLRenderer.BOP_RGBAFILTER) != 0) return 255 - (o.ros.rsEffectParam >>> 24);
        return (effect & GLRenderer.BOP_MASK) == GLRenderer.BOP_BLEND && o.ros.rsEffectParam >= 0
            ? 255 - CServices.SemiTranspToAlpha(o.ros.rsEffectParam) : 0;
    }

    private void setEffect(CObject o, boolean changeAlpha, int value) {
        if (!valid(o) || o.ros == null || o.roc == null) return;
        int mode = o.ros.rsEffect & GLRenderer.BOP_MASK;
        boolean shader = mode == GLRenderer.BOP_EFFECTEX && o.hoEffect != null;
        int color = shader ? o.hoEffect.getRGBA() :
            (o.ros.rsEffect & GLRenderer.BOP_RGBAFILTER) != 0 ? o.ros.rsEffectParam : 0xffffff;
        int opacity = 255 - (changeAlpha ? value & 255 : alpha(o));
        int rgb = changeAlpha ? color : CServices.swapRGB(value);
        int rgba = (opacity << 24) | (rgb & 0xffffff);
        if (shader) o.hoEffect.setRGBA(rgba);
        else o.ros.rsEffect = (mode == GLRenderer.BOP_BLEND ? GLRenderer.BOP_COPY : mode) | GLRenderer.BOP_RGBAFILTER;
        o.ros.rsEffectParam = rgba;
        o.roc.rcChanged = true;
        if (o.roc.rcSprite != null)
            rh.spriteGen.modifSpriteEffect(o.roc.rcSprite, o.ros.rsEffect, rgba, o.ros.rsEffectShader);
    }
}
