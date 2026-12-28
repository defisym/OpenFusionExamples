package _DeLib;

import android.content.Context;
import java.io.*;
import java.nio.file.*;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

public class PackageTest {
    static void check(boolean value) {
        if (!value) throw new AssertionError();
    }

    static byte[] read(Context context, String name) throws Exception {
        try (InputStream in = AndroidFiles.input(context, n -> {
            throw new AssertionError("Unexpected Fusion fallback: " + n);
        }, name); ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            FileAccess.copy(in, out);
            return out.toByteArray();
        }
    }

    public static void main(String[] args) throws Exception {
        Context context = new Context();
        Path index = Paths.get(args[0], "ofe/files.tsv");
        if (!Files.exists(index)) {
            try (InputStream in = AndroidFiles.input(context, n -> new ByteArrayInputStream(new byte[]{42}), "old")) {
                check(in.read() == 42);
            }
            System.out.println("Legacy Fusion fallback passed");
            return;
        }
        long count = 0;
        for (String line : Files.readAllLines(index, StandardCharsets.UTF_8)) {
            String[] entry = line.split("\t");
            if (entry.length != 4) continue;
            String mapped = AndroidFiles.mapped(context, entry[1].replace('/', '\\'), false);
            check(mapped.equals("asset://ofe/content/" + entry[2]));
            AndroidFiles.FileInfo info = AndroidFiles.fileInfo(context, entry[1]);
            check(info.logicalName.equals(entry[1]) && info.packagedMD5.equals(entry[3]));
            check(Files.isRegularFile(Paths.get(args[0], "ofe/content", entry[2])));
            count++;
        }
        check(count > 0);
        check(AndroidFiles.listFiles(context, "").length == count);
        System.out.println("JNI verified " + count + " package mappings");
        if (args.length > 1) return;
        check(new String(read(context, "Data\\chars\\..\\UI\\title"), "UTF-8").equals("image"));
        check(AndroidFiles.fileInfo(context, "Data/UI/title").logicalName.equals("data/UI/Title.PNG"));
        check(AndroidFiles.fileInfo(context, "data/UI/ambiguous") == null);
        check(AndroidFiles.listFiles(context, "data/UI").length == 3);
        check(new String(read(context, "data/中文🎵"), "UTF-8").equals("unicode"));
        check(AndroidFiles.writePath(context, "data/UI/title.png").isEmpty());
        String path = AndroidFiles.writePath(context, "Settings\\settings.ini");
        check(new String(read(context, "settings/settings.ini"), "UTF-8").equals("default"));
        Files.write(Paths.get(path), new byte[]{43});
        check(read(context, "SETTINGS/settings.ini")[0] == 43);
        check(AndroidFiles.fileInfo(context, "settings/settings.ini").packagedMD5.isEmpty());
        Files.delete(Paths.get(path));
        check(new String(read(context, "settings/settings.ini"), "UTF-8").equals("default"));
        String save = AndroidFiles.writePath(context, "savings\\slot\\Main.sav");
        Files.write(Paths.get(save), new byte[]{77});
        check(read(context, "savings/slot/Main.sav")[0] == 77);
        String script = "data\\dialogue\\_External\\External_剧本.asc";
        Files.write(Paths.get(AndroidFiles.writePath(context, script)), new byte[]{99});
        check(read(context, "data/dialogue/_External/External_剧本.asc")[0] == 99);
        check(AndroidFiles.listFiles(context, "data/dialogue").length == 1);
        check(AndroidFiles.writePath(context, "data/dialogue/other.asc").isEmpty());
        try { read(context, "data/unknown"); throw new AssertionError(); } catch (IOException expected) {}
        try { AndroidFiles.writePath(context, "savings/../../escape"); throw new AssertionError(); } catch (IOException expected) {}
        try (MediaSource.Resolver media = new MediaSource.Resolver(context, null);
             MediaSource clip = media.open("data/UI/title.png", "", false)) {
            check(Arrays.equals(Files.readAllBytes(Paths.get(clip.path)), "image".getBytes("UTF-8")));
        }
        System.out.println("AndroidFiles and MediaSource passed");
    }
}
