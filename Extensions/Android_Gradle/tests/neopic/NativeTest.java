package _DeLib;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashMap;

// Host JNI fixture. Match the production asset callback signatures.
final class NeoPicStorage {
    final HashMap<String,int[]> pixels = new HashMap<>();
    final HashMap<String,String> json = new HashMap<>();
    volatile int memory;
    volatile boolean background;
    final Thread main = Thread.currentThread();
    final java.util.concurrent.CountDownLatch staged = new java.util.concurrent.CountDownLatch(1);
    int memoryMB() { return memory; }
    String[] list(String folder) { return new String[]{folder+"/1",folder+"/missing",folder+"/2",folder+"/3"}; }
    int loads;
    int[] decode(String path) {
        ++loads;
        if (!pixels.containsKey(path)) throw new IllegalArgumentException("missing " + path);
        if (Thread.currentThread() != main && path.equals("tiles/1")) {
            background = true;
            staged.countDown();
            return new int[]{1,1,0xffef0000};
        }
        return pixels.get(path);
    }
    byte[] read(String path) { return json.get(path).getBytes(StandardCharsets.UTF_8); }
}

public final class NativeTest {
    static final NeoPicStorage files = new NeoPicStorage();
    static final String FILE = "\u56fe\ud83d\ude80.png";
    static final int[] info = new int[13];
    static final float[] scale = new float[3];
    static long app;
    static void check(boolean value) { if (!value) throw new AssertionError(); }
    static long create(String name, boolean library) {
        return NeoPicNative.create(app, name, library, false, true, 4, true, 1024);
    }
    static void action(long obj, int op, long peer, String path, double... v) {
        double[] p = Arrays.copyOf(v, 3);
        NeoPicNative.action(app, obj, files, op, peer, path, p[0], p[1], p[2], "", "");
    }
    static long frame(long obj) {
        return NeoPicNative.frame(app, obj, 101, 79, 23, 17, 0xffffffff, info, scale);
    }
    static ByteBuffer pixels(long obj, boolean premul) {
        long token = frame(obj);
        ByteBuffer buffer = ByteBuffer.allocateDirect(info[2]*info[3]*4);
        check(NeoPicNative.upload(app,obj,token,buffer,premul));
        return buffer;
    }
    static void expect(long obj, int... red) {
        ByteBuffer buffer = pixels(obj,false);
        check(buffer.capacity() == 4*red.length);
        for (int i = 0; i < red.length; ++i) check((buffer.get(4*i)&255) == red[i]);
    }
    static void waitFor(long lib) throws Exception {
        for (int i = 0; i < 5000; ++i) {
            if (NeoPicNative.tick(app,lib,files) == 1) {
                check(NeoPicNative.tick(app,lib,files)==0);
                return;
            }
            Thread.sleep(1);
        }
        throw new AssertionError("preload timeout");
    }
    static boolean cached(long lib, int i) { return NeoPicNative.condition(app,lib,4,"tiles/"+i); }
    static void samplers() {
        long lib = create("Shader",true), same = create("Shader",true), d = create("Target",false);
        int[] size = new int[2];
        String path = "mask";
        files.pixels.put(path,new int[]{1,1,0xffab1234});
        check(NeoPicNative.effectImage(app,d,files,d,1,path,"",size)==0);
        long old = NeoPicNative.effectImage(app,d,files,lib,1,path,"",size);
        check(old!=0 && size[0]==1 && size[1]==1 && frame(d)==0);
        check(old==NeoPicNative.effectImage(app,d,files,same,3,path,"",size));
        action(lib,2,0,"");
        check(NeoPicNative.condition(app,same,4,path));
        files.pixels.put(path,new int[]{1,1,0xffcc5555});
        action(same,4,0,path);
        long fresh = NeoPicNative.effectImage(app,d,files,lib,1,path,"",size);
        check(fresh!=0 && fresh!=old);
        NeoPicNative.close(app,lib);
        action(same,20,0,"",0);
        ByteBuffer buffer = ByteBuffer.allocateDirect(4);
        check(NeoPicNative.upload(app,d,old,buffer,false) && (buffer.get(0)&255)==0xab);
        check(NeoPicNative.upload(app,d,fresh,buffer,false) && (buffer.get(0)&255)==0xcc);
        NeoPicNative.clearEffectImage(app,d,3);
        check(!NeoPicNative.upload(app,d,old,buffer,false));
        check(NeoPicNative.upload(app,d,fresh,buffer,false));
        NeoPicNative.clearEffectImage(app,d,-1);
        check(!NeoPicNative.upload(app,d,fresh,buffer,false));
        action(same,2,0,"");
        check(!NeoPicNative.condition(app,same,4,path));
        NeoPicNative.close(app,d);
        NeoPicNative.close(app,same);
        System.out.println("PASS shader pins: two parameters, reload, cleanup, token ownership");
    }
    static void preload() throws Exception {
        long lib = create("Preload",true), same = create("Preload",true), display = create("",false);
        NeoPicNative.action(app,lib,files,26,0,"tiles",0,0,0,"","1|missing|2");
        NeoPicNative.close(app,lib);
        check(files.staged.await(5,java.util.concurrent.TimeUnit.SECONDS) && files.background);
        check(!cached(same,1));
        action(same,0,0,"tiles/1");
        waitFor(same);
        check(cached(same,1) && cached(same,2) && !cached(same,3));
        action(display,1,same,"tiles/1");
        expect(display,1); // A manual update during staging wins over the older worker image.
        NeoPicNative.action(app,same,files,21,0,"tiles",0,0,0,"","2");
        action(same,19,0,"tiles");
        waitFor(same);
        check(cached(same,3));
        files.memory = -1;
        NeoPicNative.tick(app,same,files);
        check(cached(same,1) && cached(same,2) && !cached(same,3));
        files.memory = 0;
        action(same,27,0,"");
        action(same,20,0,"",0);
        check(cached(same,1) && !cached(same,2));
        NeoPicNative.close(app,display);
        files.memory = 920;
        NeoPicNative.tick(app,same,files);
        check(!cached(same,1));
        files.memory = 0;
        action(same,19,0,"tiles");
        NeoPicNative.close(app,same);
        // No owner is active. Destroying the application must wake and join the job.
        System.out.println("PASS preload: reload wins, partial failure, owner handoff, pins, keep list, memory pressure");
    }
    public static void main(String[] args) throws Exception {
        app = NeoPicNative.open();
        long d = create("display",false), a = create("Lib",true), b = create("Lib",true);
        long other = create("lib",true), peer = create("peer",false);
        check(frame(d) == 0);
        files.pixels.put(FILE,new int[]{2,2,0x80804020,0xff020000,0xff030000,0xff040000});
        action(a,0,0,FILE);
        check(NeoPicNative.condition(app,b,4,FILE) && !NeoPicNative.condition(app,other,4,FILE));
        action(a,4,0,"absent");
        check(!NeoPicNative.condition(app,a,4,"absent"));
        action(d,1,b,FILE);
        action(peer,1,a,FILE);
        long first = frame(d);
        check(first != 0 && frame(peer) == first && files.loads == 1);
        check(NeoPicNative.text(app,d,14).equals(FILE));
        action(a,4,0,FILE);
        check(frame(d)==first); // No rebind for identical decoded pixels.
        check(info[0]==78 && info[1]==62 && info[4]==1 && info[5]==1 && info[10]==1);
        ByteBuffer pm = pixels(d,true);
        check(pm.get(0)==64 && pm.get(1)==32 && pm.get(2)==16 && (pm.get(3)&255)==128);
        action(d,6,0,"",-2,3);
        int[] nativeInfo = new int[14];
        check(NeoPicNative.frame(app,d,101,79,23,17,-1,nativeInfo,scale)==first);
        check(nativeInfo[13]==1 && scale[0]==2 && scale[1]==3);
        int handle = NeoPicNative.imageHandle(app,d,files,11,"","");
        int[] mirrored = NeoPicNative.bitmap(app,d,files,23,"","",handle,0);
        check(mirrored.length==8 && (mirrored[4]>>>16&255)==2 && (mirrored[5]>>>16&255)==128);
        check(NeoPicNative.frame(app,d,101,79,23,17,-1,nativeInfo,scale)==first && frame(peer)==first);
        expect(d,2,128,4,3);
        long flip = frame(d);
        check(flip != first && frame(d)==flip && frame(peer)==first);
        check(!NeoPicNative.upload(app,d,first,pm,true));
        action(d,6,0,"",0,1);
        check(frame(d) == 0);
        action(d,6,0,"",-2,3);
        action(d,7,0,"",90);
        check(frame(d)==flip && info[6]==6 && info[7]==4 && scale[0]==2 && scale[1]==3 && scale[2]==90);
        action(d,6,0,"",-1,-1);
        expect(d,4,3,2,128);
        action(d,6,0,"",1,1);
        action(d,7,0,"",0);
        action(d,16,0,"",1,0,1);
        expect(d,2,128,4,3);
        action(d,28,0,"",3,2);
        expect(d,2,128,2,4,3,4);
        files.pixels.put(FILE,new int[]{2,2,0xff050000,0xff060000,0xff070000,0xff080000});
        action(b,4,0,FILE);
        check(frame(peer) != first);
        expect(peer,5,6,7,8);
        expect(d,2,128,2,4,3,4);
        try { action(d,0,0,"missing"); throw new AssertionError(); }
        catch (IllegalArgumentException ok) { check(ok.getMessage().equals("missing missing")); }
        expect(d,2,128,2,4,3,4);

        StringBuilder json = new StringBuilder("{\"settings\":{\"stretch\":true},\"frames\":[");
        for (int i=1; i<=9; ++i) {
            if (i>1) json.append(',');
            json.append("{\"file\":\"").append(i).append("\"}");
            files.pixels.put("tiles/"+i,new int[]{1,1,0xff000000 | (i<<16)});
        }
        files.json.put("slice",json.append("]}").toString());
        action(d,42,b,"tiles");
        action(d,43,0,"slice");
        action(d,10,0,"",4,4);
        action(d,45,0,"");
        expect(d,1,2,2,3,4,5,5,6,4,5,5,6,7,8,8,9);
        long target = frame(d);
        NeoPicNative.tick(app,d,files);
        check(frame(d)==target);
        files.pixels.put("tiles/5",new int[]{1,1,0xff0a0000});
        action(b,4,0,"tiles/5");
        NeoPicNative.tick(app,d,files);
        check(frame(d)!=target && pixels(d,false).get(20)==10);
        action(d,44,0,"");

        files.json.put("anim","{\"info\":{\"name\":\"test\",\"speed\":100,\"loop\":false},"
            +"\"frames\":[{\"file\":\"5\",\"alpha\":51},{\"file\":\"6\"}]}");
        action(d,33,a,"tiles/");
        action(d,34,0,"anim");
        check(NeoPicNative.tick(app,d,files)==0 && frame(d)!=0 && (info[12]>>>24)==204);
        check(NeoPicNative.tick(app,d,files)==1 && frame(d)!=0 && pixels(d,false).get(0)==6);
        action(d,35,0,"");
        for (long id : new long[]{d,peer,a,b,other}) NeoPicNative.close(app,id);
        long again = create("Lib",true);
        check(NeoPicNative.condition(app,again,4,FILE));
        samplers();
        preload();
        long parent = app;
        app = NeoPicNative.open();
        check(!NeoPicNative.condition(app,create("Lib",true),4,FILE));
        try { frame(again); throw new AssertionError(); } catch (IllegalStateException ok) {}
        NeoPicNative.close(parent,0);
        NeoPicNative.close(app,0);
        System.out.println("PASS JNI: RGBA, shared variants, scrolling, offset, mosaic, reload, nine-slice, animation, lifetimes");
    }
}
