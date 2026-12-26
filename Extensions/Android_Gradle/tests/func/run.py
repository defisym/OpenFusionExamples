"""Load the production JNI library from Java 8 Fusion fixtures. No exporter files."""
import os
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
helpers = runpy.run_path(str(HERE.parent / 'object_helpers/run.py'))
classes, bases = helpers['FIXTURES'], helpers['EXTENDS']
classes['Application/CRunApp'] += 'public CRunApp parentApp;'
classes['RunLoop/CRun'] += '''
    public Application.CRunApp rhApp;
    public Generator spriteGen;
    public static class Generator { public void modifSpriteEffect(Object s,int a,int b,int c) {} }
'''
classes['Objects/CObject'] = classes['Objects/CObject'].replace('public boolean hidden;',
    'public int rsEffect,rsEffectParam,rsEffectShader; public boolean hidden;') + '''
    public int fixedValue(){return hoNumber;}
    public Common roc = new Common();
    public Effect hoEffect;
    public static class Common { public boolean rcChanged; public Object rcSprite; }
    public static class Effect { public int getRGBA(){return 0;} public void setRGBA(int v){} }
'''
classes['Conditions/CCndExtension'] = '''
    public Object[] args;
    public String getParamExpString(RunLoop.CRun r,int i){return (String)args[i];}
    public int getParamExpression(RunLoop.CRun r,int i){return ((Number)args[i]).intValue();}
'''
bases['Actions/CActExtension']='Conditions.CCndExtension'
classes.update({
    'Actions/CActExtension': '''
        public double getParamExpDouble(RunLoop.CRun r,int i){return ((Number)args[i]).doubleValue();}
        public Objects.CObject getParamObject(RunLoop.CRun r,int i){return (Objects.CObject)args[i];}
    ''',
    'Expressions/CValue': '''
        public Object v;
        public CValue(Object value){v=value;}
        public String getString(){return (String)v;}
        public int getInt(){return ((Number)v).intValue();}
        public double getDouble(){return ((Number)v).doubleValue();}
    ''',
    'Extensions/CRunExtension': '''
        public RunLoop.CRun rh;
        public Objects.CExtension ho;
        public static final int REFLAG_ONESHOT=2;
        public int getNumberOfConditions(){return 0;}
        public boolean createRunObject(Services.CBinaryFile f,RunLoop.CCreateObjectInfo c,int v){return false;}
        public void destroyRunObject(boolean f){}
        public int handleRunObject(){return 0;}
        public boolean condition(int id,Conditions.CCndExtension c){return false;}
        public void action(int id,Actions.CActExtension a){}
        public Expressions.CValue expression(int id){return null;}
    ''',
    'Objects/CExtension': '''
        public java.util.function.IntConsumer event;
        public Object[] args;
        public int i;
        public void generateEvent(int code,int param){event.accept(code);}
        public Expressions.CValue getExpParam(){return new Expressions.CValue(args[i++]);}
    ''',
    'Services/CBinaryFile':'public byte readByte(){return 1;}',
    'RunLoop/CCreateObjectInfo':'',
    'Runtime/MMFRuntime':'public static MMFRuntime inst; public void runOnUiThread(Runnable r){}',
    'Services/CServices':'public static int SemiTranspToAlpha(int a){return 255-a*2;} public static int swapRGB(int v){return v;}',
    'OpenGL/GLRenderer':'public static int BOP_MASK=4095,BOP_EFFECTEX=13,BOP_RGBAFILTER=4096,BOP_BLEND=1,BOP_COPY=0;',
    'android.app/AlertDialog': '''
        public static class Builder {
            public Builder(Object o){}
            public Builder setTitle(String s){return this;}
            public Builder setMessage(String s){return this;}
            public Builder setPositiveButton(String s,Object o){return this;}
            public void show(){}
        }''',
})
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    for name, body in classes.items():
        package, cls = name.split('/')
        extension = f' extends {bases[name]}' if name in bases else ''
        path = root / (name + '.java')
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(f'package {package}; public class {cls}{extension} {{\n{body}\n}}')
    with zipfile.ZipFile(sys.argv[2]) as archive:
        for item in archive.namelist():
            if item.endswith('.java'):
                archive.extract(item, root)
    java = Path(os.environ['JAVA_HOME']) / 'bin'
    subprocess.run([java / 'javac', '--release', '8', '-encoding', 'UTF-8', '-d', root,
                    *root.rglob('*.java'), HERE / 'FuncTest.java'], check=True)
    subprocess.run([java / 'java', '-Xcheck:jni', '-ea', '-Djava.library.path=' + sys.argv[1],
                    '-cp', root, 'FuncTest'], check=True, timeout=30)
