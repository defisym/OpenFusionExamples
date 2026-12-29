package _DeLib;

import android.content.Context;
import android.net.Uri;

import java.io.*;
import java.net.HttpURLConnection;
import java.net.URLConnection;
import java.nio.charset.StandardCharsets;

/** Platform providers only. The caller chooses whether to stream, buffer or cache. */
public final class AndroidFiles {
    private AndroidFiles() {}

    private static native void mount(byte[] index, byte[] root) throws IOException;
    private static native byte[] resolve(byte[] name, boolean write) throws IOException;
    private static native byte[] query(byte[] name, boolean directory) throws IOException;
    private static volatile Boolean mounted;

    private static synchronized boolean mount(Context context) throws IOException {
        if (mounted != null) return mounted;
        if (context.getAssets() == null) return false;
        InputStream index;
        try {
            index = context.getAssets().open("ofe/files.tsv");
        } catch (FileNotFoundException absent) {
            mounted = false;
            return false;
        }
        try (InputStream stream = index; ByteArrayOutputStream data = new ByteArrayOutputStream()) {
            FileAccess.copy(stream, data);
            try {
                System.loadLibrary("ofefiles");
                mount(data.toByteArray(), context.getFilesDir().getAbsolutePath().getBytes(StandardCharsets.UTF_8));
            } catch (LinkageError missing) {
                throw new IOException("Missing OFE Files runtime for packaged resources", missing);
            }
        }
        mounted = true;
        return true;
    }

    private static boolean indexed(Context context, String name) throws IOException {
        return !name.contains("://") && !new File(name).isAbsolute()
                && (mounted == null ? mount(context) : mounted);
    }

    // Null means no match. A user file has no package digest.
    public static final class FileInfo {
        public final String logicalName;
        public final String packagedMD5;

        private FileInfo(String description) {
            int split = description.indexOf('\n');
            logicalName = description.substring(0, split);
            packagedMD5 = description.substring(split + 1);
        }
    }

    public static FileInfo fileInfo(Context context, String name) throws IOException {
        if (!indexed(context, name)) return null;
        byte[] result = query(name.getBytes(StandardCharsets.UTF_8), false);
        return result == null ? null : new FileInfo(new String(result, StandardCharsets.UTF_8));
    }

    public static String[] listFiles(Context context, String directory) throws IOException {
        if (!indexed(context, directory)) return null;
        byte[] result = query(directory.getBytes(StandardCharsets.UTF_8), true);
        if (result == null) return null;
        return result.length == 0 ? new String[0] : new String(result, StandardCharsets.UTF_8).split("\n");
    }

    static String mapped(Context context, String name, boolean write) throws IOException {
        if (!indexed(context, name)) return null;
        byte[] result = resolve(name.getBytes(StandardCharsets.UTF_8), write);
        return result == null ? null : new String(result, StandardCharsets.UTF_8);
    }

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
        String target = mapped(context, name, true);
        if (target != null) return target;
        String path = local(name);
        if (path.contains("://")) return "";

        return FileAccess.target(context.getFilesDir(), path).getPath();
    }

    public static InputStream input(Context context, FileAccess.Opener opener, String name)
            throws IOException {
        String source = mapped(context, name, false);
        if (source != null) {
            if (source.startsWith("asset://")) return context.getAssets().open(source.substring(8));
            return new FileInputStream(source);
        }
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
