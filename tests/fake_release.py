"""Tiny stand-in for GitHub: python3 fake_release.py <scenario> <port> [version]. Serves /api and the installer."""
import hashlib, http.server, json, sys
scenario, port = sys.argv[1], int(sys.argv[2])
version = sys.argv[3] if len(sys.argv) > 3 else "1.3.0"
exe_path = sys.argv[4] if len(sys.argv) > 4 else None
exe = open(exe_path, "rb").read() if exe_path else b"MZ" + bytes(range(256)) * 40
digest = hashlib.sha256(exe).hexdigest()
if scenario == "badhash": digest = "0" * 64
base = f"http://127.0.0.1:{port}"
assets = [{"name": "FileOrganizer-Setup.exe", "browser_download_url": base + "/dl/FileOrganizer-Setup.exe"}]
if scenario != "nohash":
    assets.append({"name": "FileOrganizer-Setup.exe.sha256", "browser_download_url": base + "/dl/FileOrganizer-Setup.exe.sha256"})
tag = ("v" + version if len(sys.argv) > 3 else "v1.1.0") if scenario == "same" else "v" + version
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        if self.path == "/api" and scenario != "notfound": body, ct = json.dumps({"tag_name": tag, "assets": assets}).encode(), "application/json"
        elif self.path == "/dl/FileOrganizer-Setup.exe": body, ct = exe, "application/octet-stream"
        elif self.path == "/dl/FileOrganizer-Setup.exe.sha256": body, ct = (digest + "  FileOrganizer-Setup.exe\n").encode(), "text/plain"
        else: self.send_response(404); self.end_headers(); return
        self.send_response(200); self.send_header("Content-Type", ct); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
http.server.ThreadingHTTPServer(("127.0.0.1", port), H).serve_forever()
