package Extensions;

import Actions.CActExtension;
import Conditions.CCndExtension;
import Expressions.CValue;
import RunLoop.CCreateObjectInfo;
import Runtime.MMFRuntime;
import Services.CBinaryFile;
import _DeLib.AndroidFiles;
import _DeLib.FileAccess;
import _DeLib.FusionInput;
import _DeLib.FusionStorage;
import _DeLib.StringListRef;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;

public class CRunStringSplitter extends CRunExtension implements StringListRef {
    static { System.loadLibrary("stringsplitter"); }
    private static final int SSPL = 0x4c505353;
    private long state;

    private static native long createCache();
    private static native long create(long cache);
    private static native void release(long handle);
    private static native boolean check(long state, int id, String value, String pattern);
    private static native boolean load(long state, byte[] bytes, String password, boolean unicode);
    private native void runAction(long state, int id, String[] args, int number);
    private static native int number(long state, int id, int index, String a, String b);
    private static native String text(long state, int id, int index, String a, String b, String c);
    private static native String[] matches(long state);

    private static final class Cache extends FusionStorage {
        final long handle = createCache();
        Cache(RunLoop.CRun run) { super(run.rhApp, MMFRuntime.inst, SSPL); }
        static Cache get(RunLoop.CRun run) {
            return acquire(run, MMFRuntime.inst, SSPL, Cache.class, () -> new Cache(run));
        }
        @Override protected void update() {}
        @Override protected void release() { CRunStringSplitter.release(handle); }
    }

    @Override public int getNumberOfConditions() { return 6; }
    @Override public boolean createRunObject(CBinaryFile file, CCreateObjectInfo cob, int version) {
        state = create(Cache.get(rh).handle);
        return state != 0;
    }
    @Override public int handleRunObject() { return 0; }
    @Override public void destroyRunObject(boolean fast) {
        release(state);
        state = 0;
    }
    @Override public String[] strings() { return state == 0 ? null : matches(state); }

    private boolean emit(int id) {
        ho.generateEvent(id, 0);
        return state != 0 && (ho.hoFlags & Objects.CObject.HOF_DESTROYED) == 0;
    }
    @Override public boolean condition(int id, CCndExtension c) {
        String value = c.getParamExpString(rh, 0);
        String pattern = id == 3 || id == 4 ? c.getParamExpString(rh, 1) : null;
        return check(state, id, value, pattern);
    }
    @Override public void action(int id, CActExtension a) {
        int count = 0, value = 0;
        switch (id) {
        case 1:
            String name = a.getParamFilename2(rh, 0);
            String password = a.getParamExpString(rh, 1);
            boolean unicode = a.getParamExpression(rh, 2) != 0;
            try (InputStream input = AndroidFiles.input(MMFRuntime.inst, FusionInput.opener(rh.rhApp), name)) {
                ByteArrayOutputStream bytes = new ByteArrayOutputStream();
                FileAccess.copy(input, bytes);
                load(state, bytes.toByteArray(), password, unicode);
            } catch (IOException | SecurityException ignored) { /* Preserve the previous document. */ }
            return;
        case 0: case 3: case 12: break;
        case 4: case 5: case 17: case 21: value = a.getParamExpression(rh, 0); break;
        case 6: count = 5; break;
        case 15: count = 2; break;
        case 18: case 20: count = 3; break;
        case 2: case 7: case 8: case 9: case 10: case 11:
        case 13: case 14: case 16: case 19: count = 1; break;
        default: return;
        }
        String[] args = count == 0 ? null : new String[count];
        for (int i = 0; i < count; ++i) args[i] = a.getParamExpString(rh, i);
        runAction(state, id, args, value);
    }

    @Override public CValue expression(int id) {
        String a = null, b = null, c = null;
        int index = 0;
        switch (id) {
        case 0: case 1: case 3:
            a = ho.getExpParam().getString();
            b = ho.getExpParam().getString();
            if (id == 0) c = ho.getExpParam().getString();
            else index = ho.getExpParam().getInt();
            break;
        case 5: case 8: case 13: case 14: index = ho.getExpParam().getInt(); break;
        case 10: case 11:
            index = ho.getExpParam().getInt();
            a = ho.getExpParam().getString();
            break;
        case 20: return new CValue(state == 0 ? 0 : ho.fixedValue());
        }
        switch (id) {
        case 1: case 4: case 7: case 11: case 12: case 14: case 16:
            return new CValue(number(state, id, index, a, b));
        default:
            return new CValue(text(state, id, index, a, b, c));
        }
    }
}
