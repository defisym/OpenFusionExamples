package Extensions;

import Actions.CActExtension;
import RunLoop.CCreateObjectInfo;
import Runtime.MMFRuntime;
import Services.CBinaryFile;
import _DeLib.AndroidFiles;
import _DeLib.FileAccess;
import _DeLib.FusionInput;
import android.content.Context;
import android.net.Uri;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

public final class CRunEncrypter extends CRunExtension {
    static {
        System.loadLibrary("ofe_encryption");
        System.loadLibrary("encrypter");
    }

    private static native boolean transform(boolean encrypt, String password,
                                            InputStream input, OutputStream output) throws IOException;

    @Override public boolean createRunObject(CBinaryFile file, CCreateObjectInfo cob, int version) {
        return true;
    }

    @Override public void action(int number, CActExtension action) {
        if (number != 0 && number != 1) return;
        String source = action.getParamFilename2(rh, 0);
        String destination = action.getParamFilename2(rh, 1);
        String key = action.getParamExpString(rh, 2);
        if (source == null || source.isEmpty() || destination == null || destination.isEmpty()) return;
        try {
            process(MMFRuntime.inst, number == 0, source, destination, key == null ? "" : key);
        } catch (IOException | SecurityException | IllegalArgumentException ignored) {
            // Windows exposes no error event or result. Never log paths or passwords.
        }
    }

    private void process(Context context, boolean encrypt, String source, String destination,
                         String key) throws IOException {
        boolean document = destination.startsWith("content://");
        String path = document ? "" : AndroidFiles.writePath(context, destination);
        if (!document && path.isEmpty()) return;
        File target = document ? null : new File(path);
        File directory = document ? context.getCacheDir() : target.getParentFile();
        if (directory == null) return;

        // Finish and close both streams before replacing a file, including in-place operations.
        File pending = File.createTempFile("ofe-", ".tmp", directory);
        try {
            try (InputStream in = AndroidFiles.input(context, FusionInput.opener(rh.rhApp), source);
                 OutputStream out = new FileOutputStream(pending)) {
                if (!transform(encrypt, key, in, out)) return;
            }
            if (document) {
                try (InputStream in = new FileInputStream(pending);
                     OutputStream out = context.getContentResolver().openOutputStream(
                             Uri.parse(destination), "wt")) {
                    if (out != null) FileAccess.copy(in, out);
                }
            } else if (!pending.renameTo(target)) {
                throw new IOException("Cannot replace Encrypter destination");
            }
        } finally {
            pending.delete();
        }
    }
}
