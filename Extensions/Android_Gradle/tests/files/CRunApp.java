package Application;

import java.io.InputStream;
import java.io.IOException;

/** File-only fixture for tests that compile without the Fusion runtime. */
public class CRunApp {
    public class HFile {
        public InputStream stream;
        public void close() {
            try {
                if (stream != null) stream.close();
            } catch (IOException error) {
                throw new AssertionError(error);
            }
            stream = null;
        }
    }

    public HFile openHFile(String name) {
        throw new AssertionError("Unexpected Fusion fallback: " + name);
    }
}
