package _DeLib;

import java.nio.ByteBuffer;

/** JNI entry points use app-scoped IDs. Fusion events run after leaving JNI. */
public final class NeoPicNative {
    static { System.loadLibrary("neopic"); }
    private NeoPicNative() {}
    static synchronized native long open();
    public static synchronized native long create(long app, String name, boolean library,
                                                  boolean keepAngle, boolean quality, int anchor,
                                                  boolean clean, int memoryLimit);
    public static synchronized native void close(long app, long object);
    public static synchronized native void action(long app, long object, NeoPicStorage storage, int op,
                                                  long peer, String path, double x, double y, double z,
                                                  String key, String list);
    public static synchronized native int eventStep(long app, long object, boolean begin);
    public static synchronized native int coordinate(long app, long object, int op, int coord,
                                                     boolean real, int origin, int extent);
    public static synchronized native int imageHandle(long app, long object, NeoPicStorage storage,
                                                      int op, String path, String key);
    static synchronized native int publishList(long app, String list);
    static synchronized native void capture(long app, long object, int width, int height, Object snapshot);
    static synchronized native Object snapshot(long app, long object, long token);
    public static synchronized native void preserveCaptures(long app);
    static synchronized native int publishBitmap(long app, Object bitmap, int mode);
    static synchronized native int publishImage(long app, int width, int height, int[] data);
    static synchronized native void releaseHandle(long app, int handle);
    static synchronized native int[] bitmap(long app, long object, NeoPicStorage storage,
                                           int op, String path, String key, int width, int height);
    public static synchronized native long effectImage(long app, long object, NeoPicStorage storage,
                                                      long peer, int parameter, String path, String key, int[] size);
    public static synchronized native void clearEffectImage(long app, long object, int parameter);
    public static synchronized native int tick(long app, long object, NeoPicStorage storage);
    public static synchronized native long frame(long app, long object, int x, int y, int scrollX,
                                                 int scrollY, int rgba, int[] geometry, float[] transform);
    static synchronized native boolean upload(long app, long object, long token,
                                              ByteBuffer pixels, boolean premultiply);
    public static synchronized native boolean condition(long app, long object, int op, String path);
    public static synchronized native double number(long app, long object, int op);
    public static synchronized native String text(long app, long object, int op);
}
