#!/usr/bin/env python3
"""A pretend NordVPN, for tests/nord.sh and the walks (option nord).

  nord.py DIR PORT API_PORT [MODE [SWEDEN]]

PORT is the secure proxy: it takes the login below, and answers for whatever it is asked to
reach (the page that says where one is, the BBC's playlists and pieces), like the real one would
from the UK. What is on 127.0.0.1 (live.py of the walks) is really fetched, with "X-From: GB". API_PORT says which servers there are. DIR gets the certificate to check it with.
"refuses": the login is never right. "blocked": the BBC turns everybody away. "all": the world sees
us in Sweden. SWEDEN is a second
port, for the Swedish servers ("X-From: SE"). While there is a file DIR/shut, the proxy answers nobody."""
import base64, http.client, http.server, json, os, re, socketserver, ssl, subprocess, sys, threading
USER, WORD = "abcdefghijklmnopqrstuvwx", "zyxwvutsrqponmlkjihgfedc"
where, port, api = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
sweden = int(sys.argv[5]) if len(sys.argv) > 5 else 0
mode = sys.argv[4] if len(sys.argv) > 4 else ""
cert, key = where + "/nord.pem", where + "/nord.key"
if not os.path.exists(cert):
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", cert + ".new", "-days", "2",
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost"], check=True, stderr=subprocess.DEVNULL)
    os.rename(cert + ".new", cert)
tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); tls.load_cert_chain(cert, key)
GOOD = "Basic " + base64.b64encode(("%s:%s" % (USER, WORD)).encode()).decode()
MAIN = "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360\nlow/v.m3u8\n#EXT-X-STREAM-INF:AVERAGE-BANDWIDTH=1,BANDWIDTH=5070016,RESOLUTION=1280x720\nhigh/v.m3u8\n"
LIST = "#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXT-X-KEY:METHOD=AES-128,URI=\"k.bin?a=1\"\n#EXTINF:6,\n1.ts\n#EXTINF:6,\n2.ts\n"


def page(host, path):
    if host == "api.nordvpn.com" and mode == "all": return 200, b'{"country": "Sweden", "country_code": "SE"}'
    if host == "api.nordvpn.com": return 200, json.dumps({"ip": "192.0.2.1", "country": "United Kingdom", "country_code": "GB", "protected": True}).encode()
    if host.endswith("akamaized.net"):
        if mode == "blocked": return 403, b"Access Denied"
        if path.endswith("/high/v.m3u8"): return 200, LIST.encode()
        if path.endswith("/high/2.ts"): return 200, b"G" * 3000000
        if path.endswith("/high/k.bin"): return 200, b"0123456789abcdef"
        if path.endswith("_v2.m3u8") or path.endswith("_v1.m3u8"): return 200, MAIN.encode()
    return 404, b"nothing here"


def head(f):
    lines = []
    while True:
        l = f.readline(65536)
        if not l: return None
        l = l.decode("latin-1").strip()
        if not l: return lines
        lines.append(l)


class Proxy(socketserver.BaseRequestHandler):
    def handle(self):
        if os.path.exists(where + "/shut"): return
        try:
            s = tls.wrap_socket(self.request, server_side=True); h = head(s.makefile("rb", 0))
            if not h or not h[0].startswith("CONNECT "): return
            given = [l.split(":", 1)[1].strip() for l in h if l.lower().startswith("proxy-authorization:")]
            if mode == "refuses" or given != [GOOD]:
                s.sendall(b"HTTP/1.1 407 Proxy Authentication Required\r\nProxy-Authenticate: Basic realm=\"nord\"\r\nContent-Length: 0\r\n\r\n"); return
            host, to = h[0].split()[1].rsplit(":", 1)
            s.sendall(b"HTTP/1.1 200 Connection established\r\n\r\n")
            # TLS again inside of it, as the host that was asked for.
            read, write, inner = ssl.MemoryBIO(), ssl.MemoryBIO(), None
            if to == "443": inner = tls.wrap_bio(read, write, server_side=True)
            def flush():
                d = write.read()
                if d: s.sendall(d)
            def call(what, *a):
                while True:
                    try: r = what(*a); flush(); return r
                    except ssl.SSLWantReadError:
                        flush(); d = s.recv(65536)
                        if not d: raise OSError("gone")
                        read.write(d)
            if inner: call(inner.do_handshake)
            rest = b""
            while True:
                while b"\r\n\r\n" not in rest:
                    d = call(inner.read, 65536) if inner else s.recv(65536)
                    if not d: return
                    rest += d
                ask, rest = rest.split(b"\r\n\r\n", 1)
                path, part = ask.split()[1].decode(), re.search(rb"(?i)range: bytes=(\d+)-(\d*)", ask)
                if host == "127.0.0.1" and mode != "blocked":
                    given = {k.strip(): v.strip() for k, v in (l.split(":", 1) for l in ask.decode("latin-1").split("\r\n")[1:])}
                    size = int(next((v for k, v in given.items() if k.lower() == "content-length"), 0))
                    while len(rest) < size:
                        d = s.recv(65536)
                        if not d: return
                        rest += d
                    c = http.client.HTTPConnection(host, int(to), 20); c.request(ask.split()[0].decode(), path, rest[:size] or None, dict(given, **{"X-From": "SE" if self.server.server_address[1] == sweden else "GB"}))
                    r = c.getresponse(); s.sendall(b"HTTP/1.1 %d X\r\n" % r.status + b"".join(b"%s: %s\r\n" % (k.encode(), v.encode()) for k, v in r.getheaders()) + b"\r\n")
                    while True:
                        d = r.read(1 << 16)
                        if not d: break
                        s.sendall(d)
                    return
                st, body = page(host, path.split("?")[0]); more = b""
                if st == 200 and part:
                    a, e = int(part[1]), int(part[2]) if part[2] else len(body) - 1
                    st, more, body = 206, b"Content-Range: bytes %d-%d/%d\r\n" % (a, e, len(body)), body[a:e + 1]
                out = b"HTTP/1.1 %d X\r\n%sContent-Length: %d\r\n\r\n" % (st, more, len(body)) + body
                for i in range(0, len(out), 16000):
                    if inner: call(inner.write, out[i:i + 16000])
                    else: s.sendall(out[i:i + 16000])
        except (OSError, ssl.SSLError): pass


class Api(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        gb = ("%5D=227&" in self.path or "%5D=208&" in self.path) and "proxy_ssl" in self.path
        body = json.dumps([{"hostname": "uk%d.nordvpn.com" % n} for n in (2611, 6003, 2283)] if gb else []).encode()
        self.send_response(200); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)


class Many(socketserver.ThreadingTCPServer): allow_reuse_address = daemon_threads = True


threading.Thread(target=http.server.ThreadingHTTPServer(("127.0.0.1", api), Api).serve_forever, daemon=True).start()
if sweden: threading.Thread(target=Many(("127.0.0.1", sweden), Proxy).serve_forever, daemon=True).start()
Many(("127.0.0.1", port), Proxy).serve_forever()
