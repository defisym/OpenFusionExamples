package _DeLib;

import Application.CRunApp;
import android.content.Context;
import java.io.*;
import java.nio.file.*;
import java.util.Arrays;

public class PackageTest {
    static void check(boolean value) {
        if (!value) throw new AssertionError();
    }

    static byte[] read(Context context, String name) throws Exception {
        try (InputStream in = AndroidFiles.read(context, new CRunApp(), name); ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            FileAccess.copy(in, out);
            return out.toByteArray();
        }
    }

    static void fallback(Context context, String original) throws Exception {
        boolean[] closed = {false};
        CRunApp app = new CRunApp() {
            @Override public HFile openHFile(String name) {
                check(original.equals(name));
                HFile file = new HFile() {
                    @Override public void close() {
                        closed[0] = true;
                        super.close();
                    }
                };
                file.stream = new ByteArrayInputStream(new byte[]{42});
                return file;
            }
        };
        try (InputStream in = AndroidFiles.read(context, app, original)) {
            check(in.read() == 42 && !closed[0]);
        }
        check(closed[0]);
    }

    static String save(Context context, String name, int value) throws IOException {
        String[] actual = {null};
        check(AndroidFiles.write(context, name, path -> {
            check(actual[0] == null);
            actual[0] = path;
            Files.write(Paths.get(path), new byte[]{(byte)value});
            return true;
        }));
        return actual[0];
    }

    public static void main(String[] args) throws Exception {
        Context context = new Context();
        if (args.length > 1) {
            check(read(context, "\\savings\\slot\\Main.sav")[0] == 77);
            check(read(context, "migration/previous")[0] == 37);
            check((AndroidFiles.localPath(context, "unregistered") != null) == args[1].equals("recover"));
            return;
        }
        if (!Files.exists(Paths.get(args[0]))) {
            fallback(context, "old");
            check(AndroidFiles.resolve(context, "/data/UI/Title.PNG") == null);
            save(context, "\\savings\\nested\\slot.sav", 42);
            check(read(context, "savings/nested/slot.sav")[0] == 42);
            System.out.println("Legacy Fusion fallback passed");
            return;
        }
        check(new String(read(context, "data\\chars\\..\\UI\\Title.PNG"), "UTF-8").equals("image"));
        check(new String(read(context, "/data\\UI/Title.PNG"), "UTF-8").equals("image"));
        check(new String(read(context, "data/chars/title.png"), "UTF-8").equals("character"));
        check(AndroidFiles.resolve(context, "data/UI/ambiguous") == null);
        check(!AndroidFiles.write(context, "/data/UI/Title.PNG", path -> false));
        check(!AndroidFiles.write(context, "data/UI/Title.PNG", path -> true));
        check(AndroidFiles.localPath(context, "data/UI/Title.PNG") == null);
        String copy = save(context, "/data/UI/Title.PNG", 17);
        check(copy.equals(save(context, "data/UI/Title.PNG", 17)));
        check(read(context, "data\\UI\\Title.PNG")[0] == 17);
        save(context, "data/UI/new/slot.png", 23);
        check(Arrays.equals(AndroidFiles.list(context, "/data\\UI/", false),
                new String[]{"data/UI/Title.PNG", "data/UI/ambiguous.jpg", "data/UI/ambiguous.png"}));
        String[] images = AndroidFiles.list(context, "data/chars/../UI", true);
        check(Arrays.equals(images, new String[]{"data/UI/Title.PNG", "data/UI/ambiguous.jpg",
                "data/UI/ambiguous.png", "data/UI/new/slot.png"}));
        check(read(context, images[0])[0] == 17 && read(context, images[3])[0] == 23);
        check(AndroidFiles.list(context, "data/missing", true).length == 0);
        check(AndroidFiles.list(context, "data/UI/Title.PNG", true).length == 0);
        try {
            AndroidFiles.list(context, "../outside", true);
            throw new AssertionError("Directory escaped game root");
        } catch (IOException expected) {}
        Files.delete(Paths.get(copy));
        check(new String(read(context, "/data/UI/Title.PNG"), "UTF-8").equals("image"));
        for (String path : new String[] {"/data/user/0/game/files/audio.ogg", "\\data\\unknown",
                "//data/UI/Title.PNG", "content://provider/test", "https://host/data/UI/Title.PNG"}) {
            check(AndroidFiles.resolve(context, path) == null);
        }
        String original = "/data/user/0/game/files/missing.dat";
        fallback(context, original);
        check(AndroidFiles.localPath(context, "data/UI/Title.PNG") == null);
        check(AndroidFiles.localPath(context, "content://provider/test") == null);
        check(AndroidFiles.localPath(context, "savings/missing") == null);
        fallback(context, "savings/missing");
        check(AndroidFiles.write(context, original, original::equals));
        check(new String(read(context, "data/中文🎵.ogg"), "UTF-8").equals("unicode"));
        check(new String(read(context, "settings/settings.ini"), "UTF-8").equals("default"));
        String path = save(context, "\\settings\\settings.ini", 43);
        check(read(context, "/settings/settings.ini")[0] == 43);
        check(read(context, "settings/settings.ini")[0] == 43);
        check(path.equals(AndroidFiles.localPath(context, "/settings/settings.ini")));
        Files.delete(Paths.get(path));
        check(AndroidFiles.localPath(context, "settings/settings.ini") == null);
        check(new String(read(context, "settings/settings.ini"), "UTF-8").equals("default"));
        String save = save(context, "/savings/slot/Main.sav", 77);
        check(save.equals(new File(context.getFilesDir(), "savings/slot/Main.sav").getCanonicalPath()));
        check(read(context, "\\savings\\slot\\Main.sav")[0] == 77);
        check(read(context, "savings/slot/Main.sav")[0] == 77);
        String script = "data\\dialogue\\_External\\External_剧本.asc";
        save(context, script, 99);
        check(read(context, "data/dialogue/_External/External_剧本.asc")[0] == 99);
        try { save(context, "savings/../../escape", 1); throw new AssertionError(); } catch (IOException expected) {}
        try (MediaSource.Resolver media = new MediaSource.Resolver(context, null);
             MediaSource clip = media.open("data/UI/Title.PNG", "", false);
             MediaSource prefixed = media.open("/data/UI/Title.PNG", "", false)) {
            check(Arrays.equals(Files.readAllBytes(Paths.get(clip.path)), "image".getBytes("UTF-8")));
            check(Arrays.equals(Files.readAllBytes(Paths.get(prefixed.path)), "image".getBytes("UTF-8")));
        }
        System.out.println("AndroidFiles and MediaSource passed");
    }
}
