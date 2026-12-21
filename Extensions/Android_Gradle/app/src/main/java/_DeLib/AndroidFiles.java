package _DeLib;

import android.content.Context;
import android.net.Uri;

import java.io.*;
import java.net.HttpURLConnection;
import java.net.URLConnection;

/** Platform providers only. The caller chooses whether to stream, buffer or cache. */
public final class AndroidFiles {
    private AndroidFiles() {}

    public static String local(String name) {
        if (name.startsWith("file://") && !name.startsWith("file:///android_asset/")) {
            Uri uri = Uri.parse(name);
            if (uri.getHost() != null
                    && !uri.getHost().isEmpty()
                    && !"localhost".equalsIgnoreCase(uri.getHost())) {
                return name;
            }

            return uri.getPath();
        }
        return name;
    }

    // An empty destination lets read-only resources load without enabling auto-save.
    public static String writePath(Context context, String name) throws IOException {
        String path = local(name);
        if (path.contains("://")) return "";

        return FileAccess.target(context.getFilesDir(), path).getPath();
    }

    public static InputStream input(Context context, FileAccess.Opener opener, String name)
            throws IOException {
        String local = local(name);
        if (!local.contains("://")) {
            File file = FileAccess.target(context.getFilesDir(), local);
            if (file.isFile()) return new FileInputStream(file);
        }

        if (name.startsWith("content://")) {
            InputStream input = context.getContentResolver().openInputStream(Uri.parse(name));
            if (input == null) throw new FileNotFoundException(name);
            return input;
        }

        String asset = null;
        if (name.startsWith("asset://")) {
            asset = name.substring(8);
        } else if (name.startsWith("file:///android_asset/")) {
            asset = Uri.parse(name).getPath().substring("/android_asset/".length());
        }

        if (asset == null && opener != null) {
            InputStream input = opener.open(name);
            if (input != null) return input;
        }

        if (name.startsWith("https://") || name.startsWith("http://")) {
            URLConnection connection = new java.net.URL(name).openConnection();
            connection.setConnectTimeout(15000);
            connection.setReadTimeout(15000);

            try {
                InputStream stream = connection.getInputStream();

                return new FilterInputStream(stream) {
                    @Override
                    public void close() throws IOException {
                        try {
                            super.close();
                        } finally {
                            if (connection instanceof HttpURLConnection)
                                ((HttpURLConnection) connection).disconnect();
                        }
                    }
                };
            } catch (IOException error) {
                if (connection instanceof HttpURLConnection)
                    ((HttpURLConnection) connection).disconnect();
                throw error;
            }
        }

        if (asset == null) asset = name.replace('\\', '/');

        try {
            return context.getAssets().open(asset);
        } catch (IOException first) {

            try {
                return context.getAssets().open("mmf/" + asset);
            } catch (IOException missing) {
                missing.addSuppressed(first);
                throw missing;
            }
        }
    }
}
