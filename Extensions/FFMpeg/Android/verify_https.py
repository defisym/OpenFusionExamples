"""Probe FFmpeg HTTPS, certificate rejection and HTTP Range using a silent fixture."""
import http.server
import re
import ssl
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

probe = Path(sys.argv[1]).resolve()


def run(*args, check=True):
    return subprocess.run(args, check=check, text=True, capture_output=True, timeout=45)


with tempfile.TemporaryDirectory(prefix="ofe-tls-test-") as temp:
    root = Path(temp)
    video = root / "video.mp4"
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
            server.shutdown()
