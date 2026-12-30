package _DeLib;

import Application.CRunApp;
import android.content.Context;
import android.net.Uri;

import java.io.*;
import java.net.HttpURLConnection;
import java.net.URLConnection;
import java.util.HashSet;
import java.util.Set;
import java.util.TreeSet;

/** Platform providers only. The caller chooses whether to stream, buffer or cache. */
public final class AndroidFiles {
    private AndroidFiles() {}

    private static boolean packaged(Context context, String path) throws IOException {
        try (InputStream ignored = context.getAssets().open(path)) {
            return true;
        } catch (FileNotFoundException missing) {
            return false;
        }
    }

    // The index contains logical names only. Never use persisted text as a native path.
    private static final String INDEX = ".ofe-private-v1";
    private static File indexedRoot;
    private static final Set<String> privateFiles = new HashSet<>();
    private static boolean dirty;

    private static String gamePath(String name) throws IOException {
        if (name.isEmpty() || name.indexOf(':') >= 0) return null;
        String path = name.replace('\\', '/');
        if (path.startsWith("//")) return null;
        // Keep platform paths; a single slash elsewhere can come from an empty Apppath$.
        if (path.startsWith("/data/user/") || path.startsWith("/data/user_de/")
                || path.startsWith("/data/data/") || path.startsWith("/storage/")
                || path.startsWith("/sdcard/") || path.startsWith("/mnt/")
                || path.startsWith("/tmp/")) return null;
        StringBuilder parts = new StringBuilder();
        for (String part : path.split("/")) {
            if (part.isEmpty() || part.equals(".")) continue;
            if (part.equals("..")) {
                if (parts.length() == 0) throw new IOException("Outside game directory");
                parts.setLength(Math.max(0, parts.lastIndexOf("/")));
            } else {
                if (parts.length() > 0) parts.append('/');
                parts.append(part);
            }
        }
        String key = parts.toString();
        if (key.startsWith(INDEX)) throw new IOException("Reserved private index");
        return key.isEmpty() ? null : key;
    }

    // Called under AndroidFiles.class. Rebuild just once on upgrade or damaged metadata.
    private static void loadIndex(File root) throws IOException {
        if (root.equals(indexedRoot)) return;
        indexedRoot = null;
        privateFiles.clear();
        dirty = false;
        try (DataInputStream in = new DataInputStream(new BufferedInputStream(
                new FileInputStream(new File(root, INDEX))))) {
            int count = in.readInt();
            if (count < 0) throw new IOException("Invalid index");
            for (int i = 0; i < count; i++) {
                String key = in.readUTF();
                if (!key.equals(gamePath(key)) || !privateFiles.add(key))
                    throw new IOException("Invalid private path");
            }
            if (in.read() != -1) throw new IOException("Trailing index data");
        } catch (IOException missingOrDamaged) {
            privateFiles.clear();
            listPrivate(root.getCanonicalFile(), "", true, privateFiles);
            dirty = true;
        }
        indexedRoot = root;
        persist();
    }

    private static void persist() throws IOException {
        if (!dirty) return;
        File tmp = new File(indexedRoot, INDEX + ".tmp");
        File index = new File(indexedRoot, INDEX);
        try {
            try (DataOutputStream out = new DataOutputStream(new BufferedOutputStream(
                    new FileOutputStream(tmp)))) {
                out.writeInt(privateFiles.size());
                for (String path : privateFiles) out.writeUTF(path);
            }
            // Android rename replaces atomically. Some Windows host JDKs refuse
            // to replace a target. A missing index is rebuilt on the next open.
            if (!tmp.renameTo(index) &&
                    !(File.separatorChar == '\\' && index.delete() && tmp.renameTo(index)))
                throw new IOException("Cannot replace private index");
            dirty = false;
        } catch (IOException error) {
            // The file itself remains authoritative on the next launch.
            index.delete();
            throw error;
        }
    }

    private static synchronized String privatePath(File root, String path) throws IOException {
        loadIndex(root);
        if (!privateFiles.contains(path)) return null;
        File file = FileAccess.target(root, path);
        if (file.isFile()) return file.getPath();
        privateFiles.remove(path);
        dirty = true;
        persist();
        return null;
    }

    // Resolve once. A null source leaves the original name to the platform provider.
    static String resolve(Context context, String name) throws IOException {
        String key = gamePath(name);
        if (key == null) {
            String path = local(name);
            if (path == null || path.contains("://") || path.isEmpty()) return null;
            File file = FileAccess.target(context.getFilesDir(), path);
            return file.isFile() ? file.getPath() : null;
        }
        String local = privatePath(context.getFilesDir(), key);
        if (local != null) return local;
        String asset = "ofe/content/" + key;
        return packaged(context, asset) ? "asset://" + asset : null;
    }

    public interface Writer {
        boolean write(String path) throws IOException;
    }

    public static boolean write(Context context, String name, Writer writer) throws IOException {
        String key = gamePath(name);
        if (key == null) {
            String path = local(name);
            return path != null && !path.contains("://") && (path.startsWith("/") || new File(path).isAbsolute())
                    && writer.write(path);
        }
        File root = context.getFilesDir();
        synchronized (AndroidFiles.class) { loadIndex(root); }
        File file = FileAccess.target(root, key);
        File parent = file.getParentFile();
        if (!parent.isDirectory() && !parent.mkdirs() && !parent.isDirectory())
            throw new IOException("Cannot create " + parent);
        // Never hold the index lock while invoking an extension.
        if (!writer.write(file.getPath()) || !file.isFile()) return false;
        synchronized (AndroidFiles.class) {
            loadIndex(root);
            dirty |= privateFiles.add(key);
            persist();
        }
        return true;
    }

    // Only enumerate game directories. External providers stay with the caller.
    public static String[] list(Context context, String directory, boolean recursive) throws IOException {
        String path = gamePath(directory);
        if (path == null) return new String[0];
        Set<String> names = new TreeSet<>();
        listPrivate(FileAccess.target(context.getFilesDir(), path), path, recursive, names);
        listAssets(context, path, recursive, names);
        return names.toArray(new String[0]);
    }

    private static void listPrivate(File folder, String path, boolean recursive, Set<String> names)
            throws IOException {
        File[] children = folder.listFiles();
        if (children == null) return;
        for (File child : children) {
            // Do not follow links into another tree or back to an ancestor.
            if (!child.equals(child.getCanonicalFile())) continue;
            String name = path.isEmpty() ? child.getName() : path + "/" + child.getName();
            if (name.startsWith(INDEX) || name.contains(":") || name.contains("\\")) continue;
            if (child.isFile()) names.add(name);
            else if (recursive && child.isDirectory()) listPrivate(child, name, true, names);
        }
    }

    private static void listAssets(Context context, String path, boolean recursive, Set<String> names)
            throws IOException {
        String[] children = context.getAssets().list("ofe/content/" + path);
        if (children == null) return;
        for (String child : children) {
            String name = path + "/" + child;
            if (packaged(context, "ofe/content/" + name)) names.add(name);
            else if (recursive) listAssets(context, name, true, names);
        }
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
        String path = local(name);
        if (path.contains("://")) return "";

        return FileAccess.target(context.getFilesDir(), path).getPath();
    }

    public static String localPath(Context context, String name) throws IOException {
        return localPath(resolve(context, name));
    }

    static String localPath(String source) {
        return source != null && !source.startsWith("asset://") ? source : null;
    }

    // The HFile also owns any connection associated with the stream.
    static InputStream openFusion(CRunApp app, String name) {
        if (app == null) return null;
        CRunApp.HFile file = app.openHFile(name);
        if (file == null) return null;
        if (file.stream == null) {
            file.close();
            return null;
        }
        return new FilterInputStream(file.stream) {
            @Override public void close() {
                file.close();
            }
        };
    }

    public static InputStream read(Context context, CRunApp app, String name)
            throws IOException {
        return read(context, app, name, resolve(context, name));
    }

    // MediaSource already resolved the path while checking for a local file.
    static InputStream read(Context context, CRunApp app, String name, String source)
            throws IOException {
        if (source != null) {
            if (source.startsWith("asset://")) return context.getAssets().open(source.substring(8));
            return new FileInputStream(source);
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

        if (asset == null) {
            InputStream input = openFusion(app, name);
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
