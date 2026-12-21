package Extensions;

import Actions.CActExtension;
import Conditions.CCndExtension;
import Expressions.CValue;
import Objects.CObject;
import Objects.CExtension;
import RunLoop.CCreateObjectInfo;
import Services.CBinaryFile;
import _DeLib.FiniNative;
import _DeLib.FileAccess;
import _DeLib.FusionInput;
import _DeLib.AndroidFiles;
import org.json.*;
import java.util.*;
import java.io.*;
import android.util.Base64;
import Runtime.MMFRuntime;
import Application.CRunApp;

/** Fini's original ACE IDs. Runtime objects and events are accessed only in Java. */
public class CRunFini extends CRunExtension {
    private long state;
    private boolean cf25p, allowRVforCS, keep;
    private int localizationFixed;
    private boolean linked;
    private String section="", item="", sectionLoop="", itemLoop="";

    // Move the live document without serializing it between frames.
    private static final class Saved implements AutoCloseable {
        private long handle = FiniNative.create();

        Saved(long source) {
            try {
                FiniNative.transfer(source, handle);
            } catch (RuntimeException error) {
                close();
                throw error;
            }
        }

        @Override
        public void close() {
            if (handle == 0) return;

            FiniNative.destroy(handle);
            handle = 0;
        }

        // A weak application key may disappear without a subsequent frame.
        @Override
        protected void finalize() throws Throwable {
            try {
                close();
            } finally {
                super.finalize();
            }
        }
    }

    private static final class FrameData {
        final String[] generation;
        final Map<String, Saved> documents = new HashMap<>();

        FrameData(CRunApp app) {
            generation = app.playerNames;
        }
    }

    private static final Map<CRunApp, FrameData> saved = new WeakHashMap<>();

    private static FrameData frameData(CRunApp app) {
        // initGlobal replaces this array on application restart, including in subapps.
        FrameData data = saved.get(app);
        if (data != null && data.generation == app.playerNames) return data;

        if (data != null) {
            for (Saved document : data.documents.values()) {
                document.close();
            }
        }

        data = new FrameData(app);
        saved.put(app, data);
        return data;
    }

    public String lastError="";

    private Object call(String op, Object... args) {
        if(state==0) throw new IllegalStateException("Closed Fini object");
        try { return new JSONTokener(FiniNative.request(state,op,new JSONArray(Arrays.asList(args)).toString())).nextValue(); }
        catch(JSONException e) { throw new IllegalArgumentException(e); }
    }
    private String str(String op,Object... a) { return (String)call(op,a); }
    private String writePath(String name) throws IOException {
        return AndroidFiles.writePath(MMFRuntime.inst, name);
    }

    private void setFileTarget(String operation, String name, String key) throws IOException {
        String path;
        try {
            path = writePath(name);
        } catch (IOException | SecurityException | IllegalArgumentException error) {
            // Let beginFile flush the previous document before clearing its target.
            call(operation, "", "");
            throw error;
        }

        call(operation, path, key);
    }

    private String readBytes(String name) throws IOException {
        try (InputStream stream=AndroidFiles.input(MMFRuntime.inst,FusionInput.opener(rh.rhApp),name)) {
            ByteArrayOutputStream bytes=new ByteArrayOutputStream();
            FileAccess.copy(stream,bytes);
            return Base64.encodeToString(bytes.toByteArray(),Base64.NO_WRAP);
        }
    }
    private String objectName() {return ho.hoOiList.oilName;}
    @Override public int getNumberOfConditions(){return 4;}
    @Override public boolean createRunObject(CBinaryFile file,CCreateObjectInfo cob,int version) {
        cf25p=version>=2&&file.readByte()!=0; allowRVforCS=version>=2&&file.readByte()!=0; keep=version>=3&&file.readByte()!=0;
        state=FiniNative.create();
        if (keep) {
            try (Saved previous = frameData(rh.rhApp).documents.remove(objectName())) {
                if (previous != null) FiniNative.transfer(previous.handle, state);
            }
        }

        return state != 0;
    }

    @Override
    public void destroyRunObject(boolean fast) {
        if (state == 0) return;

        try {
            call("flush");
        } catch (RuntimeException error) {
            lastError = error.getMessage();
        }

        try {
            if (keep && (Boolean) call("initialized")) {
                Map<String, Saved> documents = frameData(rh.rhApp).documents;
                String name = objectName();
                if (!documents.containsKey(name)) documents.put(name, new Saved(state));
            }
        } finally {
            FiniNative.destroy(state);
            state = 0;
        }
    }

    private CObject object(int fixed) {CObject o=ho.getObjectFromFixed(fixed);return o!=null&&(o.hoFlags&CObject.HOF_DESTROYED)==0?o:null;}
    private CRunFini linkedObject() {CObject o=object(localizationFixed);if(o instanceof CExtension&&((CExtension)o).ext instanceof CRunFini)return (CRunFini)((CExtension)o).ext;return null;}
    @Override public int handleRunObject() {return 0;}
    private long linkedHandle() {
        CRunFini other = linked ? linkedObject() : null;
        if (other == null || other.state == 0) {
            linked = false;
            return 0;
        }
        return other.state;
    }
    @Override public boolean condition(int n,CCndExtension c) {
        try {switch(n){
            case 0:return sectionLoop.equals(c.getParamExpString(rh,0));
            case 1:return itemLoop.equals(c.getParamExpString(rh,0));
            case 2:return (Boolean)call("hasItem",c.getParamExpString(rh,0),c.getParamExpString(rh,1));
            case 3:return (Boolean)call("hasSection",c.getParamExpString(rh,0));
        }}catch(RuntimeException e){lastError=e.getMessage();}return false;
    }
    private boolean valuesAllowed(CObject o) {return o!=null&&o.rov!=null&&(o.hoType>=32||o.hoType==2||((o.hoType==3||o.hoType==7)&&cf25p&&allowRVforCS));}
    private int valueCount(CObject o){return cf25p?o.rov.rvNumberOfValues:Math.min(26,o.rov.rvNumberOfValues);}
    private int stringCount(CObject o){return cf25p?o.rov.rvNumberOfStrings:Math.min(10,o.rov.rvNumberOfStrings);}
    private String packValues(CObject o) throws JSONException {
        if(!valuesAllowed(o))return "";
        JSONObject data=new JSONObject();data.put("flags",o.rov.rvValueFlags&0xffffffffL);
        JSONArray values=new JSONArray(),strings=new JSONArray();

        for (int i = 0; i < valueCount(o); i++) {
            CValue v = o.rov.getValue(i);
            JSONObject value = new JSONObject();

            if (v.getType() == CValue.TYPE_INT) {
                value.put("type", 0);
                value.put("value", v.getInt());
            } else {
                // JSON cannot carry NaN or infinities as floating-point numbers.
                value.put("type", 2);
                value.put("bits", Double.doubleToRawLongBits(v.getDouble()));
            }

            values.put(value);
        }

        for(int i=0;i<stringCount(o);i++)strings.put(o.rov.getString(i)==null?"":o.rov.getString(i));
        data.put("values",values);data.put("strings",strings);return str("packValues",data);
    }
    private void unpackValues(CObject o,String text) throws JSONException {
        if(!valuesAllowed(o))return;
        JSONObject data=(JSONObject)call("unpackValues",text,valueCount(o),stringCount(o));
        JSONArray values=data.getJSONArray("values"),strings=data.getJSONArray("strings");
        o.rov.rvValueFlags=(int)data.getLong("flags");

        for (int i = 0; i < values.length(); i++) {
            JSONObject value = values.getJSONObject(i);
            CValue dst = o.rov.getValue(i);

            if (value.getInt("type") == 0)
                dst.forceInt(value.getInt("value"));
            else
                dst.forceDouble(Double.longBitsToDouble(value.getLong("bits")));
        }

        for(int i=0;i<strings.length();i++)o.rov.setString(i,strings.getString(i));
    }
    @Override public void action(int n,CActExtension a) {
        try {lastError="";switch(n){
            case 0:call("new");break;case 1:call("release");break;
            case 2: {
                String file = a.getParamFilename2(rh, 0);
                String key = a.getParamExpString(rh, 1);

                setFileTarget("beginFile", file, key);
                call("fileData", readBytes(file), key);
                break;
            }
            case 3:call("fileSave",writePath(a.getParamFilename2(rh,0)),a.getParamExpString(rh,1));break;
            case 4:call("setNumber",a.getParamExpString(rh,0),a.getParamExpString(rh,1),a.getParamExpFloat(rh,2));break;
            case 5:call("set",a.getParamExpString(rh,0),a.getParamExpString(rh,1),a.getParamExpString(rh,2));break;
            case 6:call("delete",a.getParamExpString(rh,0),a.getParamExpString(rh,1));break;
            case 7:{sectionLoop=a.getParamExpString(rh,0);JSONArray names=(JSONArray)call("sections");String loop=sectionLoop;for(int i=0;i<names.length()&&state!=0;i++){sectionLoop=loop;section=names.getString(i);ho.generateEvent(0,0);}break;}
            case 8:{String sec=a.getParamExpString(rh,0);itemLoop=a.getParamExpString(rh,1);if(!sec.isEmpty())section=sec;sec=section;String loop=itemLoop;JSONArray names=(JSONArray)call("items",sec);for(int i=0;i<names.length()&&state!=0;i++){section=sec;itemLoop=loop;item=names.getString(i);ho.generateEvent(1,0);}break;}
            case 9:call("load",a.getParamExpString(rh,0));break;
            case 10:
                setFileTarget("autoOn", a.getParamFilename2(rh, 0), a.getParamExpString(rh, 1));
                break;
            case 11:call("autoOff");break;
            case 12:call("copy",a.getParamExpString(rh,0),a.getParamExpString(rh,1),a.getParamExpression(rh,2)!=0);break;
            case 13:{int fixed=a.getParamExpression(rh,0);String text=a.getParamExpString(rh,1);unpackValues(object(fixed),text);break;}
            case 14:{int fixed=a.getParamExpression(rh,0);String text=a.getParamExpString(rh,1);CObject o=object(fixed);if(o!=null){JSONArray xy=(JSONArray)call("unpackPosition",text);o.hoX=xy.getInt(0);o.hoY=xy.getInt(1);if(o.roc!=null)o.roc.rcChanged=true;}break;}
            case 15:case 19:call("loadEncoded",a.getParamExpString(rh,0),n==15);break;
            case 16:{linked=false;String file=a.getParamFilename2(rh,0),key=a.getParamExpString(rh,1);call("clearLocalization");if(!file.isEmpty())call("localBytes",readBytes(file),key);break;}
            case 17:call("language",a.getParamExpString(rh,0));break;
            case 18:localizationFixed=a.getParamExpression(rh,0);linked=true;call("clearLocalization");break;
        }}catch(Exception e){lastError=e.getMessage();}
    }

    @Override public CValue expression(int n) {
        try {switch(n){
            case 0:return new CValue(((Number)call("number",ho.getExpParam().getString(),ho.getExpParam().getString())).doubleValue());
            case 1:{String sec=ho.getExpParam().getString(),key=ho.getExpParam().getString();return new CValue(str("get",sec,key,linkedHandle()));}
            case 2:return new CValue(section);case 3:return new CValue(item);case 4:return new CValue(str("save"));
            case 5:return new CValue(packValues(object(ho.getExpParam().getInt())));
            case 6:{CObject o=object(ho.getExpParam().getInt());return new CValue(o==null?"":str("packPosition",o.hoX,o.hoY));}
            case 7:case 8:return new CValue(str("encode",str("save"),n==7));
            case 9:case 10:{String text=ho.getExpParam().getString();boolean compressed=ho.getExpParam().getInt()!=0;return new CValue(str(n==9?"encode":"decode",text,compressed));}
        }}catch(Exception e){lastError=e.getMessage();}return n==0?new CValue(0):new CValue("");
    }
}
