package Extensions;

import Runtime.MMFRuntime;
import Actions.CActExtension;
import Conditions.CCndExtension;
import Expressions.CValue;
import _DeLib.StringListRef;
import java.util.*;

public class IntegrationTest {
    static CRunStringSplitter ext = new CRunStringSplitter();
    static void check(boolean value) { if (!value) throw new AssertionError(); }
    static void act(int id, Object... args) { ext.action(id, new CActExtension(args)); }
    static CValue exp(int id, Object... args) {
        for (Object arg : args) ext.ho.params.add(new CValue(arg));
        CValue result = ext.expression(id);
        check(ext.ho.params.isEmpty());
        return result;
    }
    static int num(int id, Object... args) { return exp(id,args).getInt(); }
    static String str(int id, Object... args) { return exp(id,args).getString(); }
    static boolean cond(int id, Object... args) { return ext.condition(id,new CCndExtension(args)); }
    public static void main(String[] args) throws Exception {
        check(ext.getNumberOfConditions() == 6 && ext.createRunObject(null,null,1));
        act(6, "\\r\\n", "^\\s*$|\\s*Lang\\[EN\\].*", "//[^\\r\\n]*", "^\\s+|\\s+$", "#.*");
        act(17,1); act(21,1);
        ext.rh.rhApp.embedded.put("embedded.asc",java.nio.file.Files.readAllBytes(java.nio.file.Paths.get(args[0])));
        act(1,"embedded.asc","剧本🔑",0);
        check(num(7) == 3 && str(8,0).equals("开头😀") && str(8,2).equals("終"));
        check(num(1,"😀Z1","Z",0)==2 && str(2).equals("Z"));
        act(1,args[0],"wrong",1);
        act(1,args[0]+".missing","",1);
        check(num(7) == 3 && str(8,1).equals("#goto"));
        for (int i=0;i<1036;++i) check(str(8,i%3).length()>0);
        check(str(8,-1).isEmpty() && str(8,3).isEmpty());
        check(num(11,0,"")==1 && str(10,0,"#g.*").equals("#goto") && num(11,1,"")==-1);
        check(num(12)==1 && num(14,0)==1 && num(14,-1)==-1 && str(13,0).equals("#goto"));
        check(cond(3,"foo","foo") && cond(4,"","#goto") && !cond(3,"foo","["));
        act(3); act(4,0); act(5,1); check(cond(3,"Ab","ab")); act(5,0); check(!cond(3,"Ab","ab"));
        act(7,"\\r\\n"); act(8,"^\\s*$|\\s*Lang\\[EN\\].*"); act(9,"//[^\\r\\n]*");
        act(10,"^\\s+|\\s+$"); act(11,"#.*");
        act(2," //test\r\n  #next  \r\n Lang[EN]skip\r\nLang[ZH]保留");
        act(12);
        check(num(7)==2 && str(8,1).equals("Lang[ZH]保留") && !str(17).contains("//test"));
        check(str(0,"ab","(b)","$1$1").equals("abb") && str(3,"a1a2","\\d",-1).equals("2"));
        List<String> events = new ArrayList<>();
        ext.ho.listener = id -> {
            check(cond(id,"outer") && !cond(id,"wrong"));
            if (id==0) events.add(str(9));
            if (id==1) events.add(str(15)+num(16));
            if (id==2) events.add(str(6));
        };
        act(13,"outer"); act(14,"outer");
        check(events.equals(Arrays.asList("#next","Lang[ZH]保留","#next0")));
        act(1,args[1]+"/Test_Pic.asc","",1);
        act(15,"","([^=:]+\\.(png|jpg|jpeg|bmp))");
        check(num(4)==7 && str(5,0).contains("玄白") && str(5,6).endsWith(".png"));
        act(16,"outer"); check(events.size()==10);
        int ref = num(20);
        ext.ho.objects.put(ref,ext.ho);
        check(StringListRef.resolve(ext.ho,ref).length==7 && StringListRef.resolve(ext.ho,ref+1)==null);
        act(15,"abc","(?=.)|$"); check(num(4)==4);
        ext.ho.listener = id -> {
            check(id==5);
            if (cond(5,"inner")) { act(19,"done"); return; }
            check(cond(5,"outer"));
            String token=str(18);
            act(18,"inner","inner","inner");
            check(str(19).equals("done") && str(18).equals(token) && cond(5,"outer"));
            if (token.equals("<Code>")) act(19,"ZH");
            if (token.equals("<Name_ZH>")) act(19,"中文");
        };
        act(20,"<Name_<Code>>","<[^<>]+>","outer");
        check(str(19).equals("中文"));
        act(15,"abc","["); check(num(4)==0);
        act(0); check(num(7)==0 && str(8,0).isEmpty());
        act(7,","); act(2,"a,b,c");
        ext.ho.listener = id -> { throw new IllegalStateException("callback"); };
        try { act(13,"fail"); throw new AssertionError(); }
        catch (IllegalStateException error) { check("callback".equals(error.getMessage())); }
        ext.ho.listener = id -> ext.destroyRunObject(false);
        act(13,"destroy");
        check(StringListRef.resolve(ext.ho,ref)==null);
        ext.destroyRunObject(false);
        Object cache=ext.rh.getStorage(0x4c505353);
        check(ext.createRunObject(null,null,1) && ext.rh.getStorage(0x4c505353)==cache);
        ext.destroyRunObject(false);
        ext.rh.rhApp.playerNames = new String[4];
        check(ext.createRunObject(null,null,1) && ext.rh.getStorage(0x4c505353)!=cache);
        ext.destroyRunObject(false);
        for (android.app.Application.ActivityLifecycleCallbacks callback :
             new ArrayList<>(MMFRuntime.inst.getApplication().callbacks))
            callback.onActivityDestroyed(MMFRuntime.inst);
        check(ext.rh.getStorage(0x4c505353)==null);
        System.out.println("All 49 ACEs, 1036 row lookups, encryption, references and nested callbacks passed");
    }
}
