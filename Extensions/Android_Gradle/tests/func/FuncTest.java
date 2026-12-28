import Extensions.CRunFunc;
import Actions.CActExtension;
import Conditions.CCndExtension;
import RunLoop.CRun;
import Objects.CObject;
import Params.PARAM_OBJECT;

public final class FuncTest {
    static CRunFunc ext = new CRunFunc();
    static int events;
    static Object expression(int code, Object... args) {
        ext.ho.args = args;
        ext.ho.i = 0;
        Object result = ext.expression(code).v;
        assert ext.ho.i == args.length;
        return result;
    }
    static void action(int code, Object... args) {
        CActExtension a = new CActExtension();
        a.args = args;
        a.evtParams = new PARAM_OBJECT[]{new PARAM_OBJECT()};
        ext.action(code, a);
    }
    static boolean condition(int code, Object... args) {
        CCndExtension c = new CCndExtension();
        c.args = args;
        c.evtParams = new PARAM_OBJECT[]{new PARAM_OBJECT()};
        return ext.condition(code, c);
    }
    static void onFunc(int code) {
        events++;
        assert code == 0 && condition(0, "sub") && !condition(0, "SUB");
        if (expression(6, "sub").equals(2)) {
            assert !condition(4, "local") && expression(3, 0).equals("nested");
            action(6, "1|two");
            return;
        }
        assert expression(7).equals(2) && expression(31).equals("|🌺||-2.5|");
        assert expression(3, 0).equals("🌺") && expression(2, 1).equals(-2.5);
        assert !condition(5, 0) && condition(5, 1);
        action(12, "local", 5.25);
        action(2, "sub", "nested", 1);
        assert condition(4, "local") && expression(14, "local").equals(5.25);
        assert expression(4, 0).equals(1) && expression(5, 1).equals("two");
        action(14, 4.125);
        if (expression(16, "sub").equals(1)) action(8, "sub");
    }
    public static void main(String[] ignored) {
        CRun run = ext.rh = new CRun();
        run.rhApp = new Application.CRunApp();
        run.rhApp.run = run;
        run.rhApp.frame = new Frame.CRunFrame();
        run.rhEvtProg = run.rhApp.frame.evtProg = new Events.CEventProgram();
        ext.ho = new Objects.CExtension();
        assert ext.createRunObject(new Services.CBinaryFile(), null, 1);
        assert ext.getNumberOfConditions()==15 && !condition(11) && !condition(12);
        ext.ho.event = FuncTest::onFunc;
        for (int i=0; i<356; ++i) {
            action(17, "global", 1.5);
            assert condition(14,"global") && expression(18,"global").equals("1.5");
            action(16,"unicode","あ\u0000🌺");
            assert expression(18,"unicode").equals("あ\u0000🌺");
            action(2,"sub","|🌺||-2.5|",10);
            assert expression(8).equals(3) && expression(5,2).equals("4.125");
        }
        assert events==356*4 && !condition(1,0);
        action(3,0,"wrong","","sub","|🌺||-2.5|");
        assert events==356*4+2;
        assert expression(9,1,1.25,0).equals(1.25) && expression(10,0,"a","b").equals("b");
        assert expression(19,"a","A").equals(0) && expression(20,1,1.0000005).equals(1);
        assert expression(22,0).equals(1) && expression(24,1,0).equals(1);
        assert expression(1,"sub","").equals("") && expression(0,"sub","").equals(0);
        RunLoop.CObjInfo oil = run.rhOiList[0] = new RunLoop.CObjInfo();
        oil.oilName = "test";
        oil.oilNObjects = 1;
        oil.oilObject = 0;
        CObject obj = run.rhObjectList[0] = new CObject();
        obj.hoOiList = oil;
        assert condition(13,"test") && condition(10,0);
        action(26,"selection");
        oil.oilListSelected=-1;
        action(27,"selection");
        assert oil.oilListSelected==0;
        ext.ho.event = id -> {
            assert id==9 && condition(9,0,"each");
            assert expression(3,0).equals("abc");
            action(0,"iterated");
        };
        action(28,0,"each","abc");
        assert expression(5,0).equals("iterated");
        action(22,obj,88);
        assert expression(30,0).equals(88);
        ext.ho.event = id -> {throw new IllegalArgumentException("expected");};
        try { action(2,"error","",5); throw new AssertionError(); }
        catch (IllegalArgumentException ok) { assert expression(16,"error").equals(-1); }
        ext.ho.event = id -> ext.destroyRunObject(false);
        action(2,"end","",20);
        ext.destroyRunObject(false);
        assert ext.createRunObject(new Services.CBinaryFile(),null,1) && !condition(14,"global");
        ext.destroyRunObject(false);
        System.out.println("Func Runtime -> JNI -> C++ -> Runtime passed");
    }
}
