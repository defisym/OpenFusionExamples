package Extensions;
import Actions.CActExtension;
import Conditions.CCndExtension;
import Expressions.CValue;
import Objects.CObject;
import Services.CBinaryFile;
import _DeLib.FiniNative;
import java.nio.file.*;
import java.util.*;
public class IntegrationTest {
    static Set<Integer> actions = new HashSet<>(), expressions = new HashSet<>(),
                        conditions = new HashSet<>();
    static void check(boolean value, String message) {
        if (!value)
            throw new AssertionError(message);
    }
    static void act(CRunFini o, int n, Object... p) {
        actions.add(n);
        o.action(n, new CActExtension(p));
        check(o.lastError.isEmpty(), "Action " + n + ": " + o.lastError);
    }
    static CValue exp(CRunFini o, int n, Object... p) {
        expressions.add(n);
        for (Object v : p)
            o.ho.params.add(
                v instanceof String ? new CValue((String) v) : new CValue(((Number) v).intValue()));
        return o.expression(n);
    }
    static boolean cnd(CRunFini o, int n, Object... p) {
        conditions.add(n);
        return o.condition(n, new CCndExtension(p));
    }
    static CRunFini create() {
        CRunFini o = new CRunFini();
        check(o.createRunObject(new CBinaryFile(1, 1, 1), null, 3), "Create");
        return o;
    }
    static void checkReadOnlyAssets() {
        CRunFini object = create();
        act(object, 2, "file:///android_asset/sample%20file.ini", "");
        check(exp(object, 1, "asset", "key").getString().equals("packaged"), "APK file URL");

        act(object, 5, "asset", "key", "edited");
        act(object, 2, "asset://sample file.ini", "");
        check(exp(object, 1, "asset", "key").getString().equals("packaged"), "Read-only asset reload");

        object.destroyRunObject(false);
    }

    static void checkInvalidTarget(int action, String name) throws Exception {
        Path old = Files.createTempFile("fini-old", ".ini");
        CRunFini o = create();

        try {
            act(o, 2, old.toString(), "");
            act(o, 5, "A", "key", "before");
            o.action(action, new CActExtension(name, ""));

            check(!o.lastError.isEmpty(), "Report invalid target");
            check(cnd(o, 3, "A") == (action == 10), "Only loading replaces the document");

            byte[] saved = Files.readAllBytes(old);
            if (action == 2)
                check(new String(saved, "UTF-8").contains("before"), "Flush before failed load");

            act(o, 5, "A", "key", "after");
            o.destroyRunObject(false);
            check(Arrays.equals(saved, Files.readAllBytes(old)), "Do not write back to the previous target");
        } finally {
            o.destroyRunObject(false);
            Files.deleteIfExists(old);
        }
    }

    static void checkApplicationRestart() {
        CRunFini first = create();
        Application.CRunApp app = first.rh.rhApp;
        act(first, 5, "A", "key", "old");
        first.destroyRunObject(false);

        // Fusion keeps CRunApp but initGlobal creates a fresh playerNames array.
        app.playerNames = new String[4];

        CRunFini restarted = new CRunFini();
        restarted.rh.rhApp = app;
        check(restarted.createRunObject(new CBinaryFile(1, 1, 1), null, 3), "Restart");
        check(!cnd(restarted, 3, "A"), "Restart Application must discard saved frame data");
        restarted.destroyRunObject(false);
    }

    static void checkNativeHandles() {
        long h = FiniNative.create();
        String text = "中文 😀\u0000end";
        String q = org.json.JSONObject.quote(text);
        check(
            FiniNative
                .request(h, "decode", "[" + FiniNative.request(h, "encode", "[" + q + ",false]") + ",false]")
                .equals(q),
            "JNI UTF16/NUL");
        FiniNative.destroy(h);
        FiniNative.destroy(h);
        boolean rejected = false;
        try {
            FiniNative.request(h, "save", "[]");
        } catch (IllegalArgumentException e) {
            rejected = true;
        }
        check(rejected, "Validated closed handle");
    }

    static void checkDocumentAndLoops() {
        CRunFini o = create();
        check(o.getNumberOfConditions() == 4, "Conditions count");
        check(!cnd(o, 3, "A"), "Uninitialized");
        act(o, 0);
        act(o, 5, "A", "key", "你好 😀");
        act(o, 4, "A", "number", 15.2);
        check(exp(o, 1, "a", "KEY").getString().equals("你好 😀"), "String");
        check(Math.abs(exp(o, 0, "A", "number").getDouble() - 15.2) < 0.0001, "Number");
        check(cnd(o, 2, "A", "key"), "Has item");
        act(o, 12, "A", "B", 0);
        act(o, 6, "B", "key");
        check(!cnd(o, 2, "B", "key"), "Delete");
        List<String> seen = new ArrayList<>();
        o.ho.listener = n -> {
            if (n == 0) {
                check(cnd(o, 0, "sections"), "Section event");
                seen.add(exp(o, 2).getString());
            } else {
                check(cnd(o, 1, "items"), "Item event");
                seen.add(exp(o, 3).getString());
            }
        };
        act(o, 7, "sections");
        check(seen.contains("A") && seen.contains("B"), "Sections");
        seen.clear();
        act(o, 8, "A", "items");
        check(seen.contains("key") && seen.contains("number"), "Items");
        o.destroyRunObject(false);
    }

    static void checkCodecs() {
        CRunFini o = create();
        act(o, 5, "A", "key", "你好 😀");
        String ini = exp(o, 4).getString(), b64 = exp(o, 8).getString(), compressed = exp(o, 7).getString();
        act(o, 1);
        act(o, 19, b64);
        check(exp(o, 4).getString().equals(ini), "Base64 load");
        act(o, 15, compressed);
        check(exp(o, 4).getString().equals(ini), "Compressed load");
        act(o, 9, ini);
        for (int zip = 0; zip < 2; zip++) {
            String value = exp(o, 9, "text 中文 😀", zip).getString();
            check(exp(o, 10, value, zip).getString().equals("text 中文 😀"), "String codec");
        }
        o.destroyRunObject(false);
    }

    static void checkObjectValues() {
        CRunFini o = create();
        CObject object = new CObject();
        object.hoX = -42;
        object.hoY = 12;
        object.rov.rvValueFlags = 0x80000001;
        object.rov.rvValues[0].forceDouble(15.25);
        object.rov.rvValues[1].forceInt(-2);
        object.rov.rvStrings[0] = "你好 😀";
        o.ho.objects.put(123, object);
        String values = exp(o, 5, 123).getString(), position = exp(o, 6, 123).getString();
        object.hoX = 0;
        object.hoY = 0;
        object.rov.rvStrings[0] = "changed";
        act(o, 13, 123, values);
        act(o, 14, 123, position);
        check(object.hoX == -42 && object.hoY == 12 && object.rov.rvStrings[0].equals("你好 😀")
                && object.rov.rvValueFlags == 0x80000001,
            "Object restore");

        object.rov.rvNumberOfStrings = 1;
        object.rov.rvStrings[0] = "changed";
        act(o, 13, 123, values);
        check("你好 😀".equals(object.rov.rvStrings[0]), "Restore into fewer string slots");

        String oneString = exp(o, 5, 123).getString();
        object.rov.rvNumberOfStrings = 2;
        object.rov.rvStrings[0] = "changed";
        object.rov.rvStrings[1] = "keep";
        act(o, 13, 123, oneString);
        check("你好 😀".equals(object.rov.rvStrings[0]) && "keep".equals(object.rov.rvStrings[1]),
            "Keep slots absent from the save");

        long[] patterns = {0x7ff0000000000000L, 0xfff0000000000000L, 0x7ff8000000000042L, 0x8000000000000000L,
            0x3ff0000000000001L};
        for (long bits : patterns) {
            object.rov.rvValues[0].forceDouble(Double.longBitsToDouble(bits));
            String packed = exp(o, 5, 123).getString();

            object.rov.rvValues[0].forceInt(0);
            act(o, 13, 123, packed);
            check(Double.doubleToRawLongBits(object.rov.rvValues[0].getDouble()) == bits,
                "Preserve double bits through JNI");
        }

        o.destroyRunObject(false);
    }

    static void checkStorageAndLocalization() throws Exception {
        CRunFini o = create();
        Path file = Files.createTempFile("fini-jni", ".ini");
        Path local = Files.createTempFile("fini-local", ".ini");
        try {
            act(o, 5, "A", "key", "你好 😀");
            act(o, 3, file.toString(), "密码 😀");
            act(o, 2, file.toString(), "密码 😀");
            check(exp(o, 1, "A", "key").getString().equals("你好 😀"), "Encrypted file");
            act(o, 10, file.toString(), "密码 😀");
            act(o, 11);
            Files.write(local, "[zh]\n你好 😀=翻译\n".getBytes("UTF-8"));
            act(o, 16, local.toString(), "");
            act(o, 17, "zh");
            check(exp(o, 1, "A", "key").getString().equals("翻译"), "Localization file");
            CRunFini other = create();
            act(other, 5, "zh", "你好 😀", "链接");
            o.ho.objects.put(456, other.ho);
            act(o, 18, 456);
            check(exp(o, 1, "A", "key").getString().equals("链接"), "Localization link");
            act(other, 5, "zh", "你好 😀", "更新");
            check(exp(o, 1, "A", "key").getString().equals("更新"), "Live link");
            other.destroyRunObject(false);
            check(exp(o, 1, "A", "key").getString().equals("你好 😀"), "Destroyed link");
            o.action(2, new CActExtension(file.toString() + ".missing", ""));
            check(!o.lastError.isEmpty() && !cnd(o, 3, "A"), "Failed open must discard the old INI");
        } finally {
            o.destroyRunObject(false);
            Files.deleteIfExists(file);
            Files.deleteIfExists(local);
        }
    }

    static void checkRecoveryAndFrameTransfer() {
        CRunFini o = create();
        act(o, 5, "A", "before", "bad input");
        o.action(15, new CActExtension("invalid"));
        check(!o.lastError.isEmpty(), "Bad input recorded");
        check(!cnd(o, 3, "A"), "Reset before decode");
        act(o, 5, "A", "recovery", "OK");
        act(o, 5, "A", "multiline", "  first\nsecond  ");
        Object app = o.rh.rhApp;
        o.destroyRunObject(false);
        o.destroyRunObject(false);
        CRunFini next = new CRunFini();
        next.rh.rhApp = (Application.CRunApp) app;
        next.createRunObject(new CBinaryFile(1, 1, 1), null, 3);
        check(exp(next, 1, "A", "recovery").getString().equals("OK"), "Cross-frame state");
        check(exp(next, 1, "A", "multiline").getString().equals("  first\nsecond  "),
            "Lossless frame transfer");
        next.destroyRunObject(false);
    }

    static void checkReentrantDestroy() {
        // Reentrant event may destroy its own runtime object safely.
        CRunFini destroyed = create();
        act(destroyed, 5, "A", "B", "C");
        destroyed.ho.listener = n -> destroyed.destroyRunObject(false);
        act(destroyed, 7, "destroy");
    }

    public static void main(String[] args) throws Exception {
        checkApplicationRestart();
        checkReadOnlyAssets();

        for (String name : new String[] {"", "../invalid.ini"}) {
            checkInvalidTarget(2, name);
            checkInvalidTarget(10, name);
        }

        checkNativeHandles();
        checkDocumentAndLoops();
        checkCodecs();
        checkObjectValues();
        checkStorageAndLocalization();
        checkRecoveryAndFrameTransfer();
        checkReentrantDestroy();
        check(actions.size() == 20 && expressions.size() == 11 && conditions.size() == 4,
            "Complete ACE coverage");
        System.out.println(
            "PASS: real JNI/Java adapter; 20 actions, 11 expressions, 4 conditions with Runtime doubles");
    }
}
