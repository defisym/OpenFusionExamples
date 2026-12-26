package _DeLib;

import java.io.*;
import java.util.HashMap;
import java.util.Map;

/**
 * Application-scoped files for Fusion events. Stream-only inputs need a temporary file only when
 * the downstream consumer requires a path or seek.
 */
public final class FileAccess implements AutoCloseable {
    public interface Opener {
        InputStream open(String name) throws IOException;
    }

    public interface Producer {
        void write(OutputStream out) throws Exception;
    }

    private final Map<String, Entry> entries = new HashMap<>();
    private boolean closed;

    public static File target(File root, String name) throws IOException {
        if (name.isEmpty() || name.contains("://")) throw new IOException("Expected a local file");

        File path = new File(name);
        if (path.isAbsolute()) return path;

        File file = new File(root, name).getCanonicalFile();
        if (!file.getPath().startsWith(root.getCanonicalPath() + File.separator))
            throw new IOException("Outside application files");
        return file;
    }

    public static InputStream open(File root, String name, Opener resources) throws IOException {
        if (!name.contains("://")) {
            File file = target(root, name);
            if (file.isFile()) return new FileInputStream(file);
        }

        InputStream stream = resources.open(name);
        if (stream == null) throw new FileNotFoundException(name);
        return stream;
    }

    public static void copy(InputStream input, OutputStream out) throws IOException {
        byte[] buffer = new byte[65536];
        int n;

        while ((n = input.read(buffer)) != -1) {
            out.write(buffer, 0, n);
        }
    }

    private static final class Entry {
        final String name;
        final File file;
        int references;
        boolean cached;

        Entry(String name, File file) {
            this.name = name;
            this.file = file;
        }
    }

    public final class Lease implements AutoCloseable {
        private Entry entry;
        public final String path;

        private Lease(Entry e) {
            entry = e;
            path = e.file.getAbsolutePath();
            ++e.references;
        }

        @Override
        public void close() {
            synchronized (FileAccess.this) {
                if (entry == null) return;

                if (--entry.references == 0 && !entry.cached) {
                    entries.values().remove(entry);
                    entry.file.delete();
                }

                entry = null;
            }
        }
    }

    public synchronized Lease acquire(
            File directory, String identity, String name, boolean cache, Producer producer)
            throws Exception {
        if (closed) throw new IOException("Application ended");

        Entry entry = entries.get(identity);
        if (entry == null) {
            File file = File.createTempFile("ofe-", ".bin", directory);

            try (OutputStream out = new FileOutputStream(file)) {
                producer.write(out);
            } catch (Exception | Error e) {
                file.delete();
                throw e;
            }

            entry = new Entry(name, file);
            entries.put(identity, entry);
        }

        entry.cached |= cache;
        return new Lease(entry);
    }

    // An explicitly cached file can be reused without materializing a new one.
    public synchronized Lease findCached(String identity) {
        if (closed) throw new IllegalStateException("Application ended");
        Entry entry = entries.get(identity);
        return entry != null && entry.cached && entry.file.isFile() ? new Lease(entry) : null;
    }

    public synchronized void erase(String name) {
        java.util.Iterator<Entry> it = entries.values().iterator();

        while (it.hasNext()) {
            Entry e = it.next();
            if (name.isEmpty() || name.equals(e.name)) {
                it.remove();
                e.cached = false;
                if (e.references == 0) e.file.delete();
            }
        }
    }

    @Override
    public synchronized void close() {
        closed = true;
        erase("");
    }
}
