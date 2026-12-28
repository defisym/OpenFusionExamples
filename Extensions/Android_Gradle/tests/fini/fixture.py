"""Small SDK doubles for ACE behavior; not an Android/exporter replacement."""
from pathlib import Path

def create(root):
    files={
    'android/app/Activity.java': 'package android.app; public class Activity extends android.content.Context { private final Application app=new Application(); public Application getApplication(){return app;} public boolean isFinishing(){return false;} public boolean isDestroyed(){return false;} }',
    'android/app/Application.java': 'package android.app; public class Application {public java.util.ArrayList<ActivityLifecycleCallbacks> callbacks=new java.util.ArrayList<>(); public void registerActivityLifecycleCallbacks(ActivityLifecycleCallbacks c){callbacks.add(c);} public void unregisterActivityLifecycleCallbacks(ActivityLifecycleCallbacks c){callbacks.remove(c);} public interface ActivityLifecycleCallbacks {void onActivityCreated(Activity a,android.os.Bundle b);void onActivityStarted(Activity a);void onActivityResumed(Activity a);void onActivityPaused(Activity a);void onActivityStopped(Activity a);void onActivitySaveInstanceState(Activity a,android.os.Bundle b);void onActivityDestroyed(Activity a);}}',
    'android/os/Bundle.java': 'package android.os; public class Bundle {}',
    'android/os/Looper.java': 'package android.os; public class Looper {public static Looper getMainLooper(){return new Looper();}}',
    'android/os/Handler.java': 'package android.os; public class Handler {public Handler(Looper l){} public boolean postDelayed(Runnable r,long t){return true;} public void removeCallbacks(Runnable r){}}',
    'android/util/Log.java': 'package android.util; public class Log {public static int e(String tag,String message,Throwable error){throw new AssertionError(message,error);}}',
    'Expressions/CValue.java': '''package Expressions; public class CValue {
        public static final int TYPE_INT=0;
        private Object value;
        public CValue(Object value){this.value=value;}
        public int getType(){return value instanceof Integer ? TYPE_INT : 1;}
        public int getInt(){return ((Number)value).intValue();}
        public double getDouble(){return ((Number)value).doubleValue();}
        public String getString(){return (String)value;}
        public void forceInt(int v){value=v;}
        public void forceDouble(double v){value=v;}
    }''',
    'Extensions/CExtStorage.java': 'package Extensions; public class CExtStorage {public int id;}',
    'RunLoop/CRun.java': '''package RunLoop; import Extensions.CExtStorage;
    public class CRun {
        public Application.CRunApp rhApp=new Application.CRunApp();
        public int rh2PauseCompteur;
        public CExtStorage getStorage(int id){for(CExtStorage e:rhApp.extensionStorage)if(e.id==id)return e;return null;}
        public void delStorage(int id){rhApp.extensionStorage.remove(getStorage(id));}
        public void addStorage(CExtStorage data,int id){data.id=id;rhApp.extensionStorage.add(data);}
    }''',
    'RunLoop/CCreateObjectInfo.java': 'package RunLoop; public class CCreateObjectInfo {}',
    'RunLoop/CObjInfo.java':'package RunLoop; public class CObjInfo {public String oilName="Fini";}',
    'Application/CRunApp.java': '''package Application; public class CRunApp {
        public CRunApp parentApp;
        public Object file=new Object();
        public RunLoop.CRun run;
        public static final int SL_QUIT=1,SL_RESTART=2;
        public int appRunningState;
        public java.util.ArrayList<Extensions.CExtStorage> extensionStorage=new java.util.ArrayList<>();
        public String[] playerNames = new String[4];
        public class HFile {public java.io.InputStream stream;public void close(){try{stream.close();}catch(java.io.IOException e){throw new RuntimeException(e);}}}
        public HFile openHFile(String path){try{HFile f=new HFile();f.stream=new java.io.FileInputStream(path);return f;}catch(java.io.IOException e){return null;}}
    }''',
    'Services/CBinaryFile.java':'''package Services; public class CBinaryFile {private int p;private byte[] data;public CBinaryFile(int... values){data=new byte[values.length];for(int i=0;i<values.length;i++)data[i]=(byte)values[i];}public byte readByte(){return data[p++];}}''',
    'Objects/CObject.java':'''package Objects; public class CObject {
        public static final int HOF_DESTROYED=1;public int hoX,hoY,hoType=2,hoFlags;public RunLoop.CObjInfo hoOiList=new RunLoop.CObjInfo();
        public Values.CRVal rov=new Values.CRVal();public Com roc=new Com();public static class Com {public boolean rcChanged;}
    }''',
    'Objects/CExtension.java':'''package Objects; public class CExtension extends CObject {
        public Extensions.CRunExtension ext;public java.util.Map<Integer,CObject> objects=new java.util.HashMap<>();
        public java.util.ArrayDeque<Expressions.CValue> params=new java.util.ArrayDeque<>();
        public java.util.function.IntConsumer listener=n->{};
        public CObject getObjectFromFixed(int fixed){return objects.get(fixed);}
        public Expressions.CValue getExpParam(){return params.remove();}
        public void generateEvent(int n,int p){listener.accept(n);}
    }''',
    'Values/CRVal.java':'''package Values; public class CRVal {
        public int rvValueFlags,rvNumberOfValues=2,rvNumberOfStrings=2;
        public Expressions.CValue[] rvValues={new Expressions.CValue(0),new Expressions.CValue(0)};public String[] rvStrings={"",""};
        public Expressions.CValue getValue(int n){return rvValues[n];}public String getString(int n){return rvStrings[n];}public void setString(int n,String s){rvStrings[n]=s;}
    }''',
    'Actions/CActExtension.java':'''package Actions; public class CActExtension {
        Object[] p;public CActExtension(Object... p){this.p=p;}
        public String getParamExpString(RunLoop.CRun rh,int n){return (String)p[n];}public String getParamFilename2(RunLoop.CRun rh,int n){return (String)p[n];}
        public int getParamExpression(RunLoop.CRun rh,int n){return ((Number)p[n]).intValue();}public float getParamExpFloat(RunLoop.CRun rh,int n){return ((Number)p[n]).floatValue();}
    }''',
    'Conditions/CCndExtension.java':'''package Conditions; public class CCndExtension {Object[] p;public CCndExtension(Object... p){this.p=p;}public String getParamExpString(RunLoop.CRun rh,int n){return (String)p[n];}}''',
    'Extensions/CRunExtension.java':'''package Extensions; public abstract class CRunExtension {
        public RunLoop.CRun rh=new RunLoop.CRun();public Objects.CExtension ho=new Objects.CExtension();
        public CRunExtension(){ho.ext=this;}public abstract int getNumberOfConditions();
        public abstract boolean createRunObject(Services.CBinaryFile file,RunLoop.CCreateObjectInfo cob,int version);
        public abstract void destroyRunObject(boolean fast);public abstract int handleRunObject();
        public abstract boolean condition(int n,Conditions.CCndExtension c);public abstract void action(int n,Actions.CActExtension a);public abstract Expressions.CValue expression(int n);
    }''',
    'android/util/Base64.java':'''package android.util; public class Base64 {public static final int NO_WRAP=2;public static String encodeToString(byte[] b,int flags){return java.util.Base64.getEncoder().encodeToString(b);}}''',
    'android/net/Uri.java': '''package android.net;
    public class Uri {
        private final java.net.URI value;

        private Uri(String name) {
            value = java.net.URI.create(name);
        }

        public static Uri parse(String name) { return new Uri(name); }
        public String getHost() { return value.getHost(); }
        public String getPath() { return value.getPath(); }
    }''',
    'android/content/Context.java': r'''package android.content;
    public class Context {
        public java.io.File getFilesDir() { return null; }
        public Context getAssets() { return this; }
        public Context getContentResolver() { return this; }

        public java.io.InputStream open(String name) throws java.io.IOException {
            if (!name.equals("sample file.ini")) throw new java.io.FileNotFoundException(name);

            String ini = "[asset]\nkey=packaged\n";
            return new java.io.ByteArrayInputStream(ini.getBytes("UTF-8"));
        }

        public java.io.InputStream openInputStream(android.net.Uri uri) { return null; }
    }''',
    'Runtime/MMFRuntime.java':'''package Runtime; public class MMFRuntime extends android.app.Activity {public static MMFRuntime inst=new MMFRuntime();public java.io.File getFilesDir(){return new java.io.File(System.getProperty("java.io.tmpdir"));}}'''
    }
    for name,text in files.items():
        p=root/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(text)
