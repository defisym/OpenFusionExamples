import _DeLib.FileAccess;

import java.io.*;
import java.nio.file.Files;

public class FileAccessTest {
    static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    public static void main(String[] args) throws Exception {
        File dir = Files.createTempDirectory("resources").toFile();
        FileAccess store = new FileAccess();
        FileAccess.Opener assets = n -> new ByteArrayInputStream(new byte[] {42});
        try (InputStream in = FileAccess.open(dir, "foo", assets)) {
            check(in.read() == 42);
        }

        File file = FileAccess.target(dir, "foo");
        Files.write(file.toPath(), new byte[] {43});
        try (InputStream in = FileAccess.open(dir, "foo", assets)) {
            check(in.read() == 43);
        }

        try {
            FileAccess.target(dir, "../outside");
            throw new AssertionError();
        } catch (IOException expected) {
        }

        try {
            store.acquire(dir, "failed", "foo", false, out -> {
                out.write(1);
                throw new IOException("Interrupted copy");
            });
            throw new AssertionError("Failed copy returned a lease");
        } catch (IOException expected) {
            check(dir.list().length == 1 && file.isFile());
        }

        FileAccess.Lease first = store.acquire(dir, "id", "foo", true, out -> out.write(1));
        store.erase("foo");

        FileAccess.Lease next = store.acquire(dir, "id", "foo", false, out -> out.write(2));
        check(!first.path.equals(next.path));

        store.close();
        first.close();
        first.close();
        check(!new File(first.path).exists());
        check(new File(next.path).exists());

        next.close();

        check(file.delete() && dir.delete());
    }
}
