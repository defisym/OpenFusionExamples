package _DeLib;
import java.nio.ByteBuffer;
import java.nio.file.*;
import java.util.*;
public final class DecodeTest {
    private static void check(boolean valid, String message) { if (!valid) throw new AssertionError(message); }
    private static int awaitTick(FFMpegPlayer player) throws InterruptedException {
        long deadline = System.nanoTime() + 3_000_000_000L;
        do {
            int state = player.tick();
            if (state != 0) return state;
            Thread.sleep(1);
        } while (System.nanoTime() < deadline);
        throw new AssertionError("timed out waiting for a frame or EOF");
    }
    public static void main(String[] args) throws Exception {
        byte[] expected = Files.readAllBytes(Paths.get(args[1]));
        try (FFMpegPlayer p = new FFMpegPlayer(args[0], null, 2, "", "", true)) {
            check(p.info()[0] == 64 && p.info()[1] == 48, "dimensions");
            ByteBuffer pixels = ByteBuffer.allocateDirect(64*48*4);
            p.start(0, true);
            check(p.info()[6] == 1 && p.tick() == 0, "paused first frame");
            p.tempo(0.5f); // Allow headroom for pixel comparisons on a busy host.
            p.play(true);
            int count = 0;
            while (awaitTick(p) == 1) {
                p.copyPixels(pixels); byte[] actual = new byte[pixels.capacity()]; pixels.position(0); pixels.get(actual);
                check(Arrays.equals(actual, Arrays.copyOfRange(expected, count*actual.length, (count+1)*actual.length)), "RGBA frame " + count);
                ++count;
            }
            check(count == 12, "all frames including delayed frames: " + count);
            for (int sign : new int[]{1, -1}) {
                check(!p.seek(0, sign * (1 | (1 << 16)), true), "NoGoto delivered a frame");
                check(p.seek(0, sign * (1 | (1 << 17)), true), "signed seek missed frame");
            }
            check(!p.seek(0, 1, false), "fast seek delivered a frame");
            check(p.seek(500, 1, true) && p.info()[3] >= 500, "accurate seek");
            p.seek(0, 1, true); check(awaitTick(p) == 1 && p.info()[3] == 0, "rewind after preview");
            p.suspend(true); long frozen = p.clock(); Thread.sleep(10); check(p.clock() == frozen, "pause clock");
            p.tempo(2); p.suspend(false); Thread.sleep(15); check(p.clock() > frozen + 15, "tempo clock");
            p.close(); p.close();
            try { p.info(); throw new AssertionError("closed handle"); } catch (IllegalStateException correct) {}
        }
        try (FFMpegPlayer p = new FFMpegPlayer(args[0], null, 2, "", "", true)) {
            p.start(0, true);
            ByteBuffer pixels = ByteBuffer.allocateDirect(64*48*4);
            p.copyPixels(pixels);
            byte[] actual = new byte[pixels.capacity()];
            pixels.get(actual);
            check(Arrays.equals(actual, Arrays.copyOf(expected, actual.length)), "copy before first tick");
            p.copyPixels(pixels);
            check(p.tick() == 0 && p.info()[3] == 0, "paused reads advanced playback");
        }
        try { new FFMpegPlayer(args[0]+".missing", null, 0, "", "", true); throw new AssertionError("missing file"); }
        catch (IllegalStateException correct) {}
        try { new FFMpegPlayer(args[0]+"\0x", null, 0, "", "", true); throw new AssertionError("NUL path"); }
        catch (IllegalStateException correct) {}
        check(Arrays.equals(FFMpegSource.keyMaterial("1234567890abcdef"), "1234567890abcdef".getBytes("UTF-16LE")), "Windows AES material");
        check(Arrays.equals(FFMpegSource.keyMaterial("1234567890abcdefZ"), "khinolmbcj;89>?<".getBytes("UTF-16LE")), "Windows long-key derivation");
        try (FFMpegPlayer image = new FFMpegPlayer(args[2], null, 0, "", "", true)) {
            image.play(true);
            check(awaitTick(image) == 1, "still image frame");
            ByteBuffer straight = ByteBuffer.allocateDirect(16*16*4), premultiplied = ByteBuffer.allocateDirect(16*16*4);
            image.copyPixels(straight); image.copyPixels(premultiplied, true);
            int alpha = straight.get(3) & 255;
            check(alpha > 0 && alpha < 255, "source transparency retained");
            check((premultiplied.get(0) & 255) == ((straight.get(0) & 255) * alpha + 127) / 255, "premultiplied Fusion output");
            check(premultiplied.get(3) == straight.get(3), "alpha unchanged");
            try { image.copyPixels(ByteBuffer.allocateDirect(1)); throw new AssertionError("buffer bounds"); }
            catch (IllegalStateException correct) {}
            for (int i = 0; i < 10; ++i) {
                Thread.sleep(5);
                check(image.tick() == 0 && image.info()[5] == 0, "still image held without finish");
            }
            image.seek(0, 1, true); check(image.info()[6] != 0, "still image seek retains texture");
        }
        System.out.println("PASS: JNI RGBA/reference parity, delayed EOF, seek, clock, lifetime and errors");
    }
}
