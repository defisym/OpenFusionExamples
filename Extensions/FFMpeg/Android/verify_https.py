"""Probe HTTPS with ffprobe or run a stalled Range seek through the host JNI player."""
import http.server
import re
import ssl
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

jni = sys.argv[1] == "--jni"
release = threading.Event()


def run(*args, check=True):
    return subprocess.run(args, check=check, text=True, capture_output=True, timeout=45)


with tempfile.TemporaryDirectory(prefix="ofe-tls-test-") as temp:
    root = Path(temp)
    video = root / "video.mp4"
    if jni:
        run("ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30",
            "-f", "lavfi", "-i", "sine=frequency=1000:sample_rate=48000", "-t", "5",
            "-c:v", "mpeg4", "-q:v", "2", "-c:a", "aac", "-movflags", "+faststart", str(video))
    else:
        probe = Path(sys.argv[1]).resolve()
        run("ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=25",
            "-t", "12", "-an", "-c:v", "mpeg4", "-q:v", "2", str(video))
    data = video.read_bytes()
    offsets = []

    def certificate(name, cn):
        key, cert = root / f"{name}.key", root / f"{name}.pem"
        run("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
            "-subj", f"/CN={cn}", "-addext", f"subjectAltName=DNS:{cn}",
            "-keyout", str(key), "-out", str(cert))
        return key, cert

    key, cert = certificate("server", "localhost")
    _, unknown = certificate("unknown", "other.test")

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            match = re.fullmatch(r"bytes=(\d+)-", self.headers.get("Range", ""))
            start = int(match[1]) if match else 0
            if start >= len(data):
                self.send_error(416)
                return
            offsets.append(start)
            self.send_response(206 if match else 200)
            self.send_header("Content-Type", "video/mp4")
            self.send_header("Content-Length", str(len(data)-start))
            self.send_header("Accept-Ranges", "bytes")
            if match:
                self.send_header("Content-Range", f"bytes {start}-{len(data)-1}/{len(data)}")
            self.end_headers()
            try:
                # Stall the initial playback read. A Range at the seek target
                # must succeed while that connection is still waiting.
                if jni and start < 100000:
                    self.wfile.write(data[start:start+100000])
                    release.wait(20)
                    return
                self.wfile.write(data[start:])
            except (ConnectionError, ssl.SSLError):
                pass

        def log_message(self, *args):
            pass

    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        server.socket = context.wrap_socket(server.socket, server_side=True)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            if jni:
                url = f"https://localhost:{server.server_port}/video.mp4"
                subprocess.run([*sys.argv[2:], url, str(cert)], check=True, timeout=12)
                assert any(offset >= 100000 for offset in offsets), offsets
                sys.exit(0)

            def request(host, trust):
                url = f"https://{host}:{server.server_port}/video.mp4"
                return run(str(probe), "-v", "error", "-rw_timeout", "10000000",
                           "-tls_verify", "1", "-ca_file", str(trust),
                           "-protocol_whitelist", "https,tls,tcp",
                           "-read_intervals", "8%+#1", "-show_entries", "packet=pts_time",
                           "-of", "csv=p=0", url, check=False)

            good = request("localhost", cert)
            assert good.returncode == 0 and good.stdout.strip(), good.stderr
            assert any(offset > 0 for offset in offsets), offsets
            for host, trust in [("localhost", unknown), ("127.0.0.1", cert)]:
                bad = request(host, trust)
                assert bad.returncode != 0 and ("certificate" in bad.stderr.lower()
                       or "verification" in bad.stderr.lower()), bad.stderr
            print("PASS: trusted HTTPS, Range seek, untrusted CA rejection, hostname mismatch rejection")
        finally:
            release.set()
            server.shutdown()
