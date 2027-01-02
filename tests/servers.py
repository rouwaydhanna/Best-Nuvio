"""Servers with certificates of every kind, for tests/servers.sh: servers.py DIR
Writes DIR/roots.pem (the list to check with) and DIR/ports: good expired name self lost leads."""
import datetime, http.server, os, ssl, subprocess, sys, threading
d = sys.argv[1]
run = lambda *a, **k: subprocess.run(a, check=True, cwd=d, stderr=subprocess.DEVNULL, **k)
open(d + "/ca.cnf", "w").write("[ca]\ndefault_ca=c\n[c]\ndir=.\ndatabase=index\nnew_certs_dir=.\nserial=serial\ndefault_md=sha256\npolicy=p\ncopy_extensions=copy\nunique_subject=no\n[p]\ncommonName=supplied\n")
open(d + "/index", "w").close(); open(d + "/serial", "w").write("1000\n")
for ca in ("ca", "ca2"):
    run("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", ca + ".key", "-out", ca + ".pem", "-days", "3650", "-subj", "/CN=Test " + ca)
def made(name, san, ca="ca", start="20200101000000Z", end="20490101000000Z"):
    run("openssl", "req", "-newkey", "rsa:2048", "-nodes", "-keyout", name + ".key", "-out", name + ".csr", "-subj", "/CN=" + name, "-addext", "subjectAltName=" + san)
    run("openssl", "ca", "-batch", "-config", "ca.cnf", "-cert", ca + ".pem", "-keyfile", ca + ".key", "-in", name + ".csr", "-out", name + ".pem", "-startdate", start, "-enddate", end, "-notext", stdout=subprocess.DEVNULL)
HERE = "DNS:localhost,IP:127.0.0.1"
made("good", HERE); made("expired", HERE, end="20210101000000Z"); made("early", HERE, start="20480101000000Z"); made("name", "DNS:other.example"); made("lost", HERE, ca="ca2")
run("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", "self.key", "-out", "self.pem", "-days", "3650", "-subj", "/CN=localhost", "-addext", "subjectAltName=" + HERE)
ports = {}


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        with open(d + "/asked", "a") as f: f.write("%s %s\n" % (self.server.name, self.headers.get("Authorization", "-")))
        if self.path.startswith("/to/"):
            self.send_response(302); self.send_header("Location", "https://localhost:%d/x" % ports[self.path[4:]]); self.send_header("Content-Length", "0"); return self.end_headers()
        b = b"hello from " + self.server.name.encode()
        self.send_response(200); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    do_POST = do_GET
    def log_error(self, *a): pass


class S(http.server.ThreadingHTTPServer):
    def handle_error(self, *a): pass


for n in ("good", "expired", "early", "name", "self", "lost"):
    s = S(("127.0.0.1", 0), H); s.name = n; ports[n] = s.server_address[1]
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(d + "/%s.pem" % n, d + "/%s.key" % n)
    s.socket = c.wrap_socket(s.socket, server_side=True, do_handshake_on_connect=False)
    threading.Thread(target=s.serve_forever, daemon=True).start()
# A list as long as a real one: one shorter than that is taken for broken.
open(d + "/roots.pem", "w").write(open(d + "/ca.pem").read() + "# nothing\n" * 3000)
open(d + "/ports.new", "w").write(" ".join(str(ports[n]) for n in ("good", "expired", "early", "name", "self", "lost")) + "\n")
os.rename(d + "/ports.new", d + "/ports")
threading.Event().wait()
