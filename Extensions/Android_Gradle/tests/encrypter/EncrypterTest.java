import Actions.CActExtension;
import Extensions.CRunEncrypter;
import java.io.*;
import java.lang.reflect.*;
import java.nio.file.*;
import java.util.Arrays;

public class EncrypterTest {
    public static void main(String[] args) throws Exception {
        CRunEncrypter e = new CRunEncrypter();
        assert e.createRunObject(null, null, 1);
        Path root = Paths.get(System.getProperty("sandbox"));
        Path fixture = Paths.get(args[0]);
        Path result = root.resolve("文件😀");
        String name = result.getFileName().toString();
        String key = "12345678ABCDEFGH";
        byte[] original = Files.readAllBytes(fixture.resolve("Test_Origin.jpg"));
        byte[] ciphertext = Files.readAllBytes(fixture.resolve("Test_Encrypt.dat"));
        e.action(0, new CActExtension(fixture.resolve("Test_Origin.jpg").toString(), name, key));
        assert Arrays.equals(ciphertext, Files.readAllBytes(result));
        e.action(1, new CActExtension(name, name, key));
        assert Arrays.equals(original, Files.readAllBytes(result));

        // Win32 Encrypter/Func.h EncryptCore output concatenated in the order below.
        java.security.MessageDigest reference = java.security.MessageDigest.getInstance("SHA-256");
        for (int size : new int[]{0, 1, 15, 16, 17, 65535, 65536, 65537, 300001}) {
            byte[] data = new byte[size];
            for (int i = 0; i < size; ++i) data[i] = (byte)(17*i + 23);
            int index = 0;
            for (String password : new String[]{"", "密钥😀", "1234567890123456ABCD中文"}) {
                Files.write(result, data);
                e.action(0, new CActExtension(name, name, password));
                byte[] encrypted = Files.readAllBytes(result);
                reference.update(encrypted);
                if (args.length > 1) {
                    byte[] win32 = Files.readAllBytes(Paths.get(args[1], size + "-" + index++ + ".bin"));
                    assert Arrays.equals(encrypted, win32);
                }
                assert Files.size(result) == (size / 16 + 1) * 16;
                e.action(1, new CActExtension(name, name, password));
                assert Arrays.equals(data, Files.readAllBytes(result));
            }
        }
        assert String.format("%064x", new java.math.BigInteger(1, reference.digest())).equals(
                "0db56ac6a1a384a5af4757047635f45a030ab1917dd7365758119d4ba976aea9");
        byte[] cut = Arrays.copyOf(ciphertext, ciphertext.length - 1);
        Files.write(result, cut);
        e.action(1, new CActExtension(name, name, key));
        e.action(0, new CActExtension("missing", name, key));
        e.action(7, new CActExtension());
        assert Arrays.equals(cut, Files.readAllBytes(result));

        e.action(0, new CActExtension("embedded", name, key));
        byte[] embedded = Files.readAllBytes(result);
        assert embedded.length == 16;
        e.action(0, new CActExtension("content://test/input", "content://test/output", key));
        assert Arrays.equals(embedded, Files.readAllBytes(root.resolve("document")));
        e.action(1, new CActExtension(name, name, key));
        assert Arrays.equals(new byte[]{1,2,3}, Files.readAllBytes(result));
        try (java.util.stream.Stream<Path> paths = Files.list(root)) {
            assert !paths.anyMatch(p -> p.getFileName().toString().endsWith(".tmp"));
        }

        Method transform = CRunEncrypter.class.getDeclaredMethod("transform", boolean.class,
            String.class, InputStream.class, OutputStream.class);
        transform.setAccessible(true);
        for (boolean failRead : new boolean[]{true, false}) {
            InputStream input = failRead ? new InputStream() {
                public int read() throws IOException { throw new IOException("read"); }
            } : new ByteArrayInputStream(original);
            OutputStream output = new OutputStream() {
                public void write(int b) throws IOException { throw new IOException("write"); }
            };
            try {
                transform.invoke(null, true, key, input, output);
                throw new AssertionError("Stream failure lost");
            } catch (InvocationTargetException ex) {
                assert ex.getCause() instanceof IOException;
                assert ex.getCause().getMessage().equals(failRead ? "read" : "write");
            }
        }
        System.out.println("PASS: legacy asset, 27 Win32 matches and round trips, in-place failure, Fusion resources, URI and JNI I/O errors");
    }
}
