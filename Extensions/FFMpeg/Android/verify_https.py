"""Probe HTTPS with ffprobe or run a stalled Range seek through the host JNI player."""
import http.server
import re
import ssl
import struct
import time
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

jni = sys.argv[1] == "--jni"
release = threading.Event()


def run(*args, check=True):
    return subprocess.run(args, check=check, text=True, capture_output=True, timeout=45)


def separate_tracks(source):
    # This generated faststart fixture has two 32-bit chunk tables followed
    # by a single mdat. Preserve timestamps, grouping the chunks by track.
    start = source.index(b"mdat") + 4
    tables = list(re.finditer(b"stco", source[:start]))
    assert len(tables) == 2
    chunks = []
    for track, match in enumerate(tables):
        count = struct.unpack_from(">I", source, match.end() + 4)[0]
        for i in range(count):
            field = match.end() + 8 + 4 * i
            chunks.append((struct.unpack_from(">I", source, field)[0], track, field))
    chunks.sort()
    assert chunks[0][0] == start
    result = bytearray(source[:start])
    for track in range(2):
        for i, (offset, owner, field) in enumerate(chunks):
            if owner != track:
                continue
            end = chunks[i + 1][0] if i + 1 < len(chunks) else len(source)
            struct.pack_into(">I", result, field, len(result))
            result.extend(source[offset:end])
    assert len(result) == len(source)
    return bytes(result)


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
    split_data = separate_tracks(data) if jni else None
    split_offsets = []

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
            split = jni and self.path.startswith("/split.MP4?")
            payload = split_data if split else data
            if start >= len(payload):
                self.send_error(416)
                return
            if split:
                split_offsets.append(start)
                time.sleep(.025)  # Cost of a new Range request.
            else:
                offsets.append(start)
            self.send_response(206 if match else 200)
            self.send_header("Content-Type", "video/mp4")
            self.send_header("Content-Length", str(len(payload)-start))
            self.send_header("Accept-Ranges", "bytes")
            if match:
                self.send_header("Content-Range", f"bytes {start}-{len(payload)-1}/{len(payload)}")
            self.end_headers()
            try:
                # Stall the initial playback read. A Range at the seek target
                # must succeed while that connection is still waiting.
                if jni and not split and start < 100000:
                    self.wfile.write(data[start:start+100000])
                    release.wait(20)
                    return
                self.wfile.write(payload[start:])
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
                release.set()
                split_url = f"https://localhost:{server.server_port}/split.MP4?token=test"
                subprocess.run([*sys.argv[2:], split_url, str(cert), "split"], check=True, timeout=15)
                assert 0 < len(split_offsets) <= 8, split_offsets
                print(f"PASS: separated MP4 tracks used {len(split_offsets)} HTTPS requests")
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
