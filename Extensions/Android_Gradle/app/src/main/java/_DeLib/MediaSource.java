package _DeLib;

import android.content.Context;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.HashMap;
import java.util.Map;

/** Shared source materialization. Fusion supplies its native application file opener. */
public final class MediaSource implements AutoCloseable {
    public final String path;
    private final FileAccess.Lease lease;
    private MediaSource(String path, FileAccess.Lease lease) {
        this.path=path;
        this.lease=lease;
    }
    private static String identity(String name, String key) throws Exception {
        byte[] digest=MessageDigest.getInstance("SHA-256").digest((name+"\0"+key).getBytes(StandardCharsets.UTF_8));
        StringBuilder out=new StringBuilder(); for(byte b:digest)out.append(String.format("%02x",b&255)); return out.toString();
    }
    /** Each Fusion application owns its resolver through CExtStorage. */
    public static final class Resolver implements AutoCloseable {
        private final Context context;
        private final FileAccess.Opener opener;
        private final FileAccess store=new FileAccess();
        private boolean closed;
        public Resolver(Context context, FileAccess.Opener opener) {
            this.context=context.getApplicationContext();
            this.opener=opener;
        }
        public synchronized MediaSource open(String name,String key,boolean cache) throws Exception {return open(name,key,cache,false);}
        public synchronized MediaSource openFile(String name,String key) throws Exception {return open(name,key,false,true);}
        private MediaSource open(String name,String key,boolean cache,boolean localOnly) throws Exception {
            if(closed)throw new IllegalStateException("Media source application ended");
            if(name==null||name.isEmpty()||key==null||name.indexOf('\0')>=0)throw new IllegalArgumentException("Invalid media path or key");
            String local=AndroidFiles.mapped(context,name,false);
            if (local==null) local=AndroidFiles.local(name);
            if (!local.contains("://")) local=FileAccess.target(context.getFilesDir(),local).getPath();
            // The Android FFmpeg SDK has no TLS backend. Let Android handle HTTP redirects and TLS.
            boolean protocol=name.contains("://")&&!name.startsWith("asset://")&&!name.startsWith("content://")
                &&!name.startsWith("http://")&&!name.startsWith("https://")&&!name.startsWith("file://");
            if(key.isEmpty()&&!cache&&(new File(local).isFile()||(!localOnly&&protocol)))
                return new MediaSource(local,null);
            FileAccess.Lease lease=store.acquire(context.getCacheDir(),identity(name,key),name,cache,output -> {
                try(InputStream input=AndroidFiles.input(context,opener,name)) {
                    if(key.isEmpty()) FileAccess.copy(input,output);
                    else try(MediaCrypto cipher=new MediaCrypto(key)) {
                        byte[] buffer=new byte[65536];
                        int count;
                        while((count=input.read(buffer))!=-1) output.write(cipher.update(buffer,count));
                        output.write(cipher.finish());
                    }
                }
            });
            return new MediaSource(lease.path,lease);
        }
        public synchronized MediaSource findCached(String name,String key) throws Exception {
            if(closed)throw new IllegalStateException("Media source application ended");
            FileAccess.Lease lease=store.findCached(identity(name,key));
            return lease==null?null:new MediaSource(lease.path,lease);
        }
        public synchronized void cache(String name,String key) throws Exception {try(MediaSource source=open(name,key,true)) {}}
        public synchronized void erase(String name) {store.erase(name);}
        @Override public synchronized void close(){closed=true;store.close();}
    }
    // Compatibility API for standalone consumers. Fusion adapters use their own
    // native application storage, not this process-wide convenience cache.
    private static final Map<Context,Resolver> defaults=new HashMap<>();
    private static synchronized Resolver defaults(Context context) {
        Context application=context.getApplicationContext();Resolver resolver=defaults.get(application);
        if(resolver==null){resolver=new Resolver(application,null);defaults.put(application,resolver);}return resolver;
    }
    public static MediaSource open(Context context,String name,String key,boolean cache)throws Exception{return defaults(context).open(name,key,cache);}
    public static MediaSource openFile(Context context,String name,String key)throws Exception{return defaults(context).openFile(name,key);}
    public static void cache(Context context,String name,String key)throws Exception{defaults(context).cache(name,key);}
    public static void erase(Context context,String name)throws Exception{defaults(context).erase(name);}
    // Kept for existing callers/tests; the original shared C++ KeyGen is authoritative.
    static byte[] keyMaterial(String key) { return MediaCrypto.material(key); }
    @Override public void close(){if(lease!=null)lease.close();}
}
