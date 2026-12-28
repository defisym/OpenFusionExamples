"""Exercise production Java, JNI and the C++ core without a licensed exporter."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ANDROID = HERE.parents[1]
EXT = ANDROID.parent
sys.path.insert(0, str(ANDROID/'cmake/Encrypter'))
import build


def main(libraries):
    fixture = {
        'RunLoop/CRun': 'public Application.CRunApp rhApp = new Application.CRunApp();',
        'RunLoop/CCreateObjectInfo': '',
        'Services/CBinaryFile': '',
        'Extensions/CRunExtension': '''
            public RunLoop.CRun rh = new RunLoop.CRun();
            public boolean createRunObject(Services.CBinaryFile f, RunLoop.CCreateObjectInfo c, int v) {return false;}
            public void action(int number, Actions.CActExtension action) {}
        ''',
        'Actions/CActExtension': '''
            private String[] args;
            private int next;
            public CActExtension(String... args) {this.args = args;}
            public String getParamFilename2(RunLoop.CRun rh, int n) {
                if (n != next++ || n > 1) throw new AssertionError("filename");
                return args[n];
            }
            public String getParamExpString(RunLoop.CRun rh, int n) {
                if (n != next++ || n != 2) throw new AssertionError("key");
                return args[n];
            }
        ''',
        'Application/CRunApp': '''
            public static class HFile {
                public java.io.InputStream stream = new java.io.ByteArrayInputStream(new byte[]{1,2,3});
                public void close() {}
            }
            public HFile openHFile(String name) {return name.equals("embedded") ? new HFile() : null;}
        ''',
        'Runtime/MMFRuntime': '''
            public static android.content.Context inst = new android.content.Context();
        ''',
        'android/net/Uri': '''
            java.net.URI uri;
            public static Uri parse(String path) {Uri u = new Uri();u.uri = java.net.URI.create(path);return u;}
            public String getHost() {return uri.getHost();}
            public String getPath() {return uri.getPath();}
        ''',
        'android/content/Context': '''
            public java.io.File getFilesDir() {return new java.io.File(System.getProperty("sandbox"));}
            public java.io.File getCacheDir() {return getFilesDir();}
            public Context getAssets() {return this;}
            public Context getContentResolver() {return this;}
            public java.io.InputStream openInputStream(android.net.Uri uri) {
                return new java.io.ByteArrayInputStream(new byte[]{1,2,3});
            }
            public java.io.OutputStream openOutputStream(android.net.Uri uri,String mode) throws java.io.IOException {
                if (!"wt".equals(mode)) throw new AssertionError();
                return new java.io.FileOutputStream(new java.io.File(getFilesDir(),"document"));
            }
            public java.io.InputStream open(String name) throws java.io.IOException {
                throw new java.io.FileNotFoundException();
            }
        '''
    }
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        sources = [ANDROID/'app/src/main/java'/name for name in build.JAVA]
        for name, body in fixture.items():
            path = root/(name+'.java')
            path.parent.mkdir(exist_ok=True, parents=True)
            package = '.'.join(Path(name).parts[:-1])
            path.write_text(f'package {package}; public class {path.stem} {{ {body} }}')
            sources.append(path)
        subprocess.run(['javac', '--release', '8', '-encoding', 'UTF-8', '-d', root,
                        *sources, HERE/'EncrypterTest.java'], check=True)
        subprocess.run(['java', '-Xcheck:jni', '-ea', '-cp', root, '-Dsandbox='+str(root),
                        '-Djava.library.path='+os.pathsep.join(map(str, libraries)), 'EncrypterTest',
                        EXT/'NeoPic/ToInstall/Files/Examples/NeoPic',
                        *([os.environ['ENCRYPTER_REFERENCE']] if 'ENCRYPTER_REFERENCE' in os.environ else [])],
                       check=True)


if __name__ == '__main__':
    main([Path(arg).resolve() for arg in sys.argv[1:]])
