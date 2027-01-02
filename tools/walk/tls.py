"""The pretend add-on once more, behind a certificate it made itself (option shady in journeys.txt).
  tls.py PORT TO DIR"""
import socket, ssl, subprocess, sys, threading
port, to, d = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", d + "/shady.key", "-out", d + "/shady.pem", "-days", "2",
                "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost"], check=True, stderr=subprocess.DEVNULL)
c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(d + "/shady.pem", d + "/shady.key")
def both(s):
    try:
        s = c.wrap_socket(s, server_side=True); o = socket.create_connection(("127.0.0.1", to))
        def up():
            try:
                while True:
                    b = s.recv(65536)
                    if not b: break
                    o.sendall(b)
            except OSError: pass
            o.close()
        threading.Thread(target=up, daemon=True).start()
        while True:
            b = o.recv(65536)
            if not b: break
            s.sendall(b)
    except OSError: pass
    finally: s.close()
l = socket.socket(); l.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); l.bind(("127.0.0.1", port)); l.listen(50)
while True: threading.Thread(target=both, args=(l.accept()[0],), daemon=True).start()
