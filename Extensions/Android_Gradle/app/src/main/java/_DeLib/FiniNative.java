package _DeLib;

import Runtime.MMFRuntime;

/** JNI boundary uses real UTF-16 Java strings, never modified UTF-8. */
public final class FiniNative {
    static { System.loadLibrary("fini"); }
    private FiniNative() {}
    // Called synchronously by the shared document writer, including automatic flushes.
    private static boolean write(String name, byte[] data) {
        try {
            return AndroidFiles.write(MMFRuntime.inst, name, path -> {
                try (java.io.FileOutputStream out = new java.io.FileOutputStream(path)) {
                    out.write(data);
                }
                return true;
            });
        } catch (java.io.IOException error) {
            throw new IllegalArgumentException("Cannot save " + name, error);
        }
    }

    public static native long create();
    public static native void transfer(long from, long to);
    public static native void destroy(long state);
    public static native String request(long state, String operation, String arguments);
}
