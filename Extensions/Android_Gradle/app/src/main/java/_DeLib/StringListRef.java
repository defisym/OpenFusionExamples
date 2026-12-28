package _DeLib;

import Objects.CExtension;
import Objects.CObject;

/** Borrow a snapshot from a live Fusion object in the current application. */
public interface StringListRef {
    String[] strings();

    static String[] resolve(CExtension caller, int ref) {
        CObject object = caller.getObjectFromFixed(ref);
        if (!(object instanceof CExtension) || object.fixedValue() != ref ||
                (object.hoFlags & CObject.HOF_DESTROYED) != 0) return null;
        Object owner = ((CExtension)object).ext;
        return owner instanceof StringListRef ? ((StringListRef)owner).strings() : null;
    }
}
