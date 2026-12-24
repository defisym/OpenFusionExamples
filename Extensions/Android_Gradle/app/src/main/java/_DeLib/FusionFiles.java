package _DeLib;

import Application.CRunApp;
import android.content.Context;

/** Uses Fusion's own embedded-file/OBB/path resolution without an exporter patch. */
public final class FusionFiles {
    private FusionFiles() {}
    public static MediaSource.Resolver resolver(CRunApp app, Context context) {
        return new MediaSource.Resolver(context, FusionInput.opener(app));
    }
}
