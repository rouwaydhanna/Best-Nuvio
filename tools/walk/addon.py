#!/usr/bin/env python3
"""tools/preview/mock_addon.py with a bad day: what a real network does to the app.

    python3 tools/walk/addon.py MODE SEED MOCK.py PORT ART_DIR [FILM]

MODE  late     an ordinary evening: lists after 0.1 to 0.8 s, pictures after 0.2 to 1.5 s
      slow     every answer takes 0.2 to 4 s
      flaky    one in three answers is an error, cut short, empty or not JSON
      strange  valid JSON with surprising values: nulls, numbers as text, very long
               names, empty lists, missing fields, emoji
The same SEED gives the same faults for the same request number.
"""
import json, random, sys, threading, time

mode, seed, src = sys.argv[1], int(sys.argv[2]), sys.argv[3]
sys.argv = [src] + sys.argv[4:]
code = open(src).read().replace("ThreadingHTTPServer((", "SERVER = ThreadingHTTPServer((").replace(").serve_forever()", ")")
g = {"__name__": "mock", "__file__": src}
exec(compile(code, src, "exec"), g)
rnd, lock, H = random.Random(seed), threading.Lock(), g["H"]
plain = H.out
ODD = [None, "", 0, -1, 1e30, "12", [], {}, True, "x" * 6000, "\U0001f3ac\U0001f468\u200d\U0001f469\u200d\U0001f467 " * 40,
       "\u202e\u0627\u0644\u0639\u0631\u0628\u064a\u0629", "a\nb\tc\"d\\e", "%s%n%d", "\u0000"]


def warp(v, r, deep=0):
    if deep > 1 and r.random() < 0.05: return r.choice(ODD)
    if isinstance(v, dict): return {k: warp(x, r, deep + 1) for k, x in v.items() if deep < 2 or r.random() > 0.04}
    if isinstance(v, list): return [warp(x, r, deep + 1) for x in v]
    return v


def out(self, data, kind):
    with lock: r = random.Random(rnd.random())
    if mode == "late": time.sleep(r.uniform(0.1, 0.8) if kind == "application/json" else r.uniform(0.2, 1.5))
    if mode == "slow": time.sleep(r.uniform(0.2, 4))
    if mode == "strange" and kind == "application/json": data = json.dumps(warp(json.loads(data), r)).encode()
    if mode == "flaky" and r.random() < 0.34:
        what = r.randrange(6)
        if what == 0: return self.send_error(r.choice([404, 429, 500, 503]))
        if what == 1: data = data[:len(data) * r.randrange(1, 9) // 10]            # valid length, half a JSON
        if what == 2: data = b""
        if what == 3: data = b"<html><body>Bad gateway</body></html>"
        if what == 4: self.close_connection = True; self.connection.close(); return
        if what == 5:                                                                # promises more than it sends
            self.send_response(200); self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(data))); self.end_headers()
            self.wfile.write(data[:len(data) // 2]); self.close_connection = True; return
    try: plain(self, data, kind)
    except (BrokenPipeError, ConnectionResetError): pass


H.out = out
g["SERVER"].serve_forever()
