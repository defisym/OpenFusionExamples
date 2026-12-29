"""Exercise the actual JNI library through Fusion-shaped Java calls."""
from pathlib import Path
import ctypes as ct
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
android = here.parents[1]
java = android/'app/src/main/java'
sys.path.insert(0, str(android/'tests/fini'))
import fixture
sys.path.insert(0,str(android/"tests"))
from fusion_compile_fixture import FIXTURES

def encrypted(common, data):
    lib = ct.CDLL(str(common))
    key, iv = ct.create_string_buffer(16), ct.create_string_buffer(16)
    password = '剧本🔑'.encode('utf-16-le')
    assert lib.Encryption_DeriveKeyAndIv(password, ct.c_size_t(len(password)), key, iv) == 0
    output = ct.create_string_buffer(len(data)+16)
    written = ct.c_size_t()
    assert lib.Encryption_EncryptBuffer(key, iv, data, ct.c_size_t(len(data)), output,
                                        ct.c_size_t(len(output)), ct.byref(written)) == 0
    return output.raw[:written.value]

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    fixture.create(root)
    def put(path, text):
        file = root/path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(text)
    put('Expressions/CValue.java', '''package Expressions;
    public class CValue {
        Object value;
        public CValue(Object v){value=v;}
        public int getInt(){return ((Number)value).intValue();}
        public String getString(){return (String)value;}
    }''')
    for name in ('RunLoop/CRun','Extensions/CExtStorage','Application/CRunApp'):
        put(name+'.java', 'package '+name.split('/')[0]+'; '+FIXTURES[name])
    for name, body in {
    'android/app/Activity.java': 'package android.app; public class Activity extends android.content.Context { private final Application app=new Application(); public Application getApplication(){return app;} public boolean isFinishing(){return false;} public boolean isDestroyed(){return false;} }',
    'android/app/Application.java': 'package android.app; public class Application {public java.util.ArrayList<ActivityLifecycleCallbacks> callbacks=new java.util.ArrayList<>(); public void registerActivityLifecycleCallbacks(ActivityLifecycleCallbacks c){callbacks.add(c);} public void unregisterActivityLifecycleCallbacks(ActivityLifecycleCallbacks c){callbacks.remove(c);} public interface ActivityLifecycleCallbacks {void onActivityCreated(Activity a,android.os.Bundle b);void onActivityStarted(Activity a);void onActivityResumed(Activity a);void onActivityPaused(Activity a);void onActivityStopped(Activity a);void onActivitySaveInstanceState(Activity a,android.os.Bundle b);void onActivityDestroyed(Activity a);}}',
    'android/os/Bundle.java': 'package android.os; public class Bundle {}',
    'android/os/Looper.java': 'package android.os; public class Looper {public static Looper getMainLooper(){return new Looper();}}',
    'android/os/Handler.java': 'package android.os; public class Handler {public Handler(Looper l){} public boolean postDelayed(Runnable r,long t){return true;} public void removeCallbacks(Runnable r){}}',
    'android/util/Log.java': 'package android.util; public class Log {public static int e(String tag,String message,Throwable error){throw new AssertionError(message,error);}}',
    }.items():
        put(name,body)
    runtime = 'Runtime/MMFRuntime.java'
    put(runtime,(root/runtime).read_text().replace('extends android.content.Context','extends android.app.Activity'))
    obj = 'Objects/CObject.java'
    put(obj, (root/obj).read_text().replace('class CObject {','class CObject { public int fixedValue(){return 65537;}'))
    native, common = [Path(s).resolve() for s in sys.argv[1:3]]
    script = root/'encrypted.asc'
    script.write_bytes(encrypted(common, '开头😀\r\n#goto\r\n終'.encode('utf-8-sig')))
    sources = [java/'_DeLib'/(name+'.java') for name in ('StringListRef','FusionStorage','FileAccess','AndroidFiles','FusionInput')]
    sources += [java/'Extensions/CRunStringSplitter.java', here/'IntegrationTest.java', *root.rglob('*.java')]
    subprocess.run(['javac','-encoding','UTF-8','--release','8','-d',root,*sources],check=True)
    process = subprocess.run(['java','-Xcheck:jni','-Djava.library.path='+str(native),'-cp',root,
                    'Extensions.IntegrationTest', script, android.parent/'StringSplitter/ToInstall/Files/Examples/StringSpliter'],
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    print(process.stdout.decode(errors='replace'))
    if process.returncode or b'WARNING in native method' in process.stdout:
        raise RuntimeError('JNI integration failure')
