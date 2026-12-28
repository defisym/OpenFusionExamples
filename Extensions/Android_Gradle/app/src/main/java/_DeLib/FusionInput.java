package _DeLib;

import Application.CRunApp;

import java.io.FilterInputStream;
import java.io.IOException;

/** Uses Fusion's own embedded-file/OBB/path resolution without an exporter patch. */
public final class FusionInput {
    private FusionInput() {}

    public static FileAccess.Opener opener(CRunApp app) {
        return name -> {
            CRunApp.HFile file = app.openHFile(name);
            if (file == null) return null;

            if (file.stream == null) {
                file.close();
                return null;
            }

            return new FilterInputStream(file.stream) {
                @Override
                public void close() throws IOException {
                    file.close();
                }
            };
        };
    }
}
