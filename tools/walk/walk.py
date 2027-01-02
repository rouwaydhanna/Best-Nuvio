#!/usr/bin/env python3
"""Walks the real app like somebody on the sofa, and says what broke.

    python3 tools/walk/walk.py                    # every journey in journeys.txt
    python3 tools/walk/walk.py play corner        # just these
    python3 tools/walk/walk.py --mash 8           # 8 rounds of random remote keys
    python3 tools/walk/walk.py --mash 1 --seed 7  # the same keys as round 7 again
    python3 tools/walk/walk.py --film             # is every movement smooth? (motion.py)
    python3 tools/walk/walk.py --src /other/tree  # another checkout

Each walk is the whole app (tools/build-linux.sh with AddressSanitizer and
UBSan, plus probe.c) in its own virtual screen, with its own data folder and
its own local addon, so several run at once. What makes a walk fail:

  * the app died, froze, or closed by itself
  * a memory error or undefined behaviour (the report names the source line)
  * an `expect` of the journey that did not come true
  * a black screen, or keys that lead nowhere: Back from any place must
    end on Home in a few presses

Slow frames are listed, not failed: CPU time of the UI thread, with the
memory checks off (--timing).

Output: DIR (default /tmp/nuvio-walk) with report.txt, and per walk the keys
pressed, the app's log, the sanitizer's report and a picture of every step.
"""
import argparse, concurrent.futures as cf, ctypes, glob, json, os, random, re, shutil, signal, socket
import subprocess, sys, tempfile, time, urllib.error, urllib.parse, urllib.request, zlib, struct

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
WHERE = "walk"

# Look > Interface style, as settings.c writes it (applyPreset20). In these
# files 0 is the first choice of the row, which for a switch means ON. A file
# without all of them gets the app's own preset, over whatever else it says.
def style_rows(style, classic):
    old = 0 if style == 0 else 1
    return dict(style20Local=style, colorLocal=1 - old, colorFromLocal=0, oneRowLocal=old, tonightLocal=old,
                threePlacesLocal=old, estilo16Local=classic, fonteTitulosLocal=classic, focoBrilhoLocal=classic,
                focoEscureceLocal=classic, fundoOledLocal=classic, barraDireitaLocal=classic, epFinosLocal=classic,
                paginaAbasLocal=classic, modernLandscapePostersEnabled=1 - classic, continueWatchingCardStyle=1 - classic)
LOOKS = {"2.0": style_rows(0, 0), "1.6": style_rows(1, 0), "classic": style_rows(2, 1)}


def with_me():
    """In a child: go when the walker goes, however it goes (a film left alone fills the disk)."""
    try: ctypes.CDLL(None).prctl(1, signal.SIGKILL)   # PR_SET_PDEATHSIG, Linux only
    except Exception: pass


def png(ppm, path):
    d = open(ppm, "rb").read(); os.unlink(ppm)
    m = re.match(rb"P6\n(\d+) (\d+)\n255\n", d); w, h = int(m[1]), int(m[2]); px = d[m.end():]
    raw = b"".join(b"\0" + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
    def chunk(t, b): return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                           chunk(b"IDAT", zlib.compress(raw, 1)) + chunk(b"IEND", b""))
    return px


class Broken(Exception):
    pass


class App:
    """One running app: its screen, its addon, its data folder and the probe."""
    def __init__(self, a, name, opts):
        self.a, self.name, self.opts = a, name, opts
        self.opts_seed = int(re.sub(r"\D", "", name) or 0)
        self.dir = os.path.join(a.out, name); shutil.rmtree(self.dir, ignore_errors=True); os.makedirs(self.dir)
        self.tmp = tempfile.mkdtemp(prefix="nuvio-walk-")
        self.data = os.path.join(self.tmp, "data"); os.makedirs(self.data)
        self.procs, self.app, self.sock, self.keys, self.n = [], None, None, [], 0
        self.mashing = False
        self.trail = []    # after each press: where the app was
        self.frames = []   # (cpu ms, wall ms, what was on)
        self.where = {}    # number of keys pressed -> where the app was then
        self.start()

    def start(self):
        o, a = self.opts, self.a
        prev = os.path.join(a.src, "tools", "preview")
        if "logged-out" not in o: self.session()
        if "fresh" not in o and "logged-out" not in o and os.path.exists(prev + "/seed.py"):
            subprocess.run([sys.executable, prev + "/seed.py", self.data], check=True, stdout=subprocess.DEVNULL,
                           env=dict(os.environ, NV_SEED_AWAY="21" if "away" in o else "", NV_SEED_EARLY="1" if "early" in o else "",
                                    NV_SEED_UNDATED="1" if "undated" in o else "",
                                    NV_SEED_COMING=next((x[7:] for x in o if x.startswith("coming:")), "")))
        if "queue" in o:       # lined up to watch next: three titles of the catalog and one that is on no row
            open(self.data + "/fila-p1.txt", "w").write("maratona 0\n" + "".join("tt99%05d\t%s\t%s\n" % t for t in (
                (12, "movie", "The Martian"), (39, "series", "Game of Thrones"), (45, "movie", "Prisoners: Part 2"), (99999, "movie", "A Film Nobody Has a Picture Of"))))
        on = [x[4:] for x in o if x.startswith("row:")]
        if on: open(self.data + "/fileirasui-p1.txt", "w").write("limite 20\nordem 1\n" + "".join("linha %s\t0\t0\t0\t0\tSchedule\nligada %s\n" % (k, k) for k in on))
        if "trailers" in o:    # every title has one, already looked up (src/trailer_imdb.c readDisk), and
            # Apple has none (src/trailer_apple.c readDisk): on a machine with internet the real
            # Apple answers for a real film's name, with an address that this build can't play.
            os.makedirs(self.data + "/trailer", exist_ok=True)
            open(self.data + "/trailer/.limpo-v4", "w").close()   # the one-time clean-up is done
            for i in range(60):
                open(self.data + "/trailer/tt99%05d" % i, "w").write("9999999999 Trailer\n720 %s\n" % film(a, still=a.film))
                apple = self.data + "/trailer/tt99%05d-apple" % i
                open(apple, "w").write("9999999999\n%s\n-\n" % ("http://127.0.0.1:9/a.m3u8" if "apple-dies" in o else "-"))
                if "apple-dies" in o:   # ... or one for every title, which never plays
                    open(apple + ".m3u8", "w").write("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=5000000,RESOLUTION=1920x800,"
                                                     'CODECS="avc1.640028"\nhttp://127.0.0.1:9/v.m3u8\n')
        sets = dict(x[4:].split("=", 1) for x in o if x.startswith("set:"))
        look = [x[5:] for x in o if x.startswith("look:")]
        if sets or look: sets = {**LOOKS[look[-1] if look else "2.0"], **sets}
        if sets:
            with open(self.data + "/ajustes.txt", "a") as f:
                for k, v in sets.items(): f.write("%s %s\n" % (k, v))
        port = self.port = free_port()
        art = os.path.join(self.tmp, "app", "art"); os.makedirs(art)
        real = os.path.join(a.src, "deploy", "app")
        for f in os.listdir(real + "/art"): os.symlink(real + "/art/" + f, art + "/" + f)
        os.symlink(real + "/fonts", self.tmp + "/app/fonts")
        if "no-addon" not in o:
            open(art + "/addons.txt", "w").write("Mock\thttp://127.0.0.1:%d/manifest.json\t1\t1\t0\n" % port) \
                if not os.path.lexists(art + "/addons.txt") else self.relink(art + "/addons.txt", port)
            cmd = [sys.executable, prev + "/mock_addon.py", str(port), real + "/art"]
            if "no-film" not in o: cmd.append(dubbed(a, self.tmp, "dub" in o) if {"dub", "dub-signs"} & set(o) else only_dub(a, self.tmp) if "wrong-all" in o else film(a, still=a.film))
            net = [x[4:] for x in o if x.startswith("net:")]
            phone = [x[6:] for x in o if x.startswith("saved:")]
            if phone: self.phone_saves(phone[0])
            rates = [x[6:] for x in o if x.startswith("rated:")]
            if rates: self.phone_rates(rates[0])
            given = [x[8:] for x in o if x.startswith("dropped:")]
            if given: self.phone_drops(given[0])
            if net: cmd[1:1] = [HERE + "/addon.py", net[0], str(len(self.name) * 7 + self.opts_seed)]
            self.procs.append(subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, preexec_fn=with_me,
                                               env=dict(os.environ, MOCK_TORRENTS="1" if "torrents" in o else "", MOCK_SEEN="1" if {"seen", "rewatch", "premiere", "aired"} & set(o) else "",
                                                        MOCK_AGAIN="1" if "rewatch" in o else "", MOCK_SAVED=self.tmp + "/watchlist" if phone else "",
                                                        MOCK_DROPPED=self.tmp + "/dropped" if given else "",
                                                        MOCK_RATED=self.tmp + "/ratings" if rates else "",
                                                        MOCK_FAKES=short(a, self.tmp) if "fakes" in o else "",
                                                        MOCK_NOTICE="".join(x[7:] or "always" for x in o if x.split("-")[0] == "notice"),
                                                        MOCK_CLIP=short(a, self.tmp, 30) if any(x.split("-")[0] == "notice" for x in o) else "",
                                                        MOCK_IN_CINEMAS="1" if "in-cinemas" in o else "", MOCK_PREMIERE="1" if "premiere" in o else "", MOCK_AIRED="1" if "aired" in o else "",
                                                        MOCK_WRONG=only_dub(a, self.tmp) if "wrong" in o else "",
                                                        MOCK_LATE="".join(x[5:] for x in o if x.startswith("late:")),
                                                        MOCK_GRAPH="".join(x[6:] for x in o if x.startswith("graph:")),
                                                        MOCK_STRAIGHT=self.data + "/straight.txt" if "nord:all" in o else "",
                                                        MOCK_DEVMODE="".join(x[8:] for x in o if x.startswith("devmode:")))))
            wait_port(port)
            if "shady" in o:       # a second add-on, whose server can't prove who it is (tls.py)
                own = free_port()
                self.procs.append(subprocess.Popen([sys.executable, HERE + "/tls.py", str(own), str(port), self.tmp], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, preexec_fn=with_me))
                wait_port(own)
                with open(art + "/addons.txt", "a") as f: f.write("Shady\thttps://localhost:%d/manifest.json\t1\t1\t0\n" % own)
            if "tmdb" in o:
                for f, t in (("tmdb.txt", "0123456789abcdef0123456789abcdef\n"), ("trakt.txt", "mock\tmock\n")):
                    if os.path.lexists(art + "/" + f): os.remove(art + "/" + f)
                    open(art + "/" + f, "w").write(t)
        live = [int(x[5:]) for x in o if x.startswith("live:")]
        if live:               # Live TV is on, with a pretend list of this many channels (live.py); live:0 = nothing added yet
            with open(self.data + "/ajustes.txt", "a") as f: f.write("liveTvLocal 0\n")
            if live[0]:
                tv = free_port()
                self.procs.append(subprocess.Popen([sys.executable, HERE + "/live.py", str(tv), str(live[0]), film(a, still=a.film)], env=dict(os.environ, **dict(x[4:].split("=", 1) for x in o if x.startswith("env:"))), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, preexec_fn=with_me))
                wait_port(tv)
                open(self.data + "/live-sources-p1.txt", "w").write("source\t1\t%d\thttp://127.0.0.1:%d/list.m3u\t\t\t\t\t0\t0\n" % (1, tv))
        # A display number of our own (the addon's port): letting several Xvfb pick
        # one at the same moment (-displayfd) sometimes left a walk without a screen.
        disp, x11 = str(port), "/tmp/.X11-unix/X%d" % port
        self.procs.append(subprocess.Popen(["Xvfb", ":" + disp, "-screen", "0", "%dx%dx24" % a.size, "-nolisten", "tcp"],
                                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, preexec_fn=with_me))
        for _ in range(400):
            t = socket.socket(socket.AF_UNIX)
            try: t.connect(x11); break
            except OSError: time.sleep(0.025)
            finally: t.close()
        env = dict(os.environ, DISPLAY=":" + disp, NUVIO_DADOS=self.data, HOME=self.tmp,
                   NUVIO_LOG=self.dir + "/app.log", NV_PROBE_SOCK=self.tmp + "/s", TMPDIR=self.tmp,
                   NV_PROBE_SPEED=str(a.speed), NV_PROBE_BLIND="0" if a.draw else "1", NV_PROBE_TIMING="1" if a.timing else "0",
                   SDL_VIDEODRIVER="x11", SDL_VIDEO_X11_FORCE_EGL="1", SDL_OPENGL_ES_DRIVER="1",
                   SDL_AUDIODRIVER="dummy", XDG_RUNTIME_DIR=self.tmp, LP_NUM_THREADS="1",
                   ASAN_OPTIONS="halt_on_error=0:detect_leaks=0:handle_segv=2:handle_abort=2:handle_sigbus=2:"
                                "handle_sigfpe=2:handle_sigill=2:detect_stack_use_after_return=1:log_path=%s/san" % self.dir,
                   UBSAN_OPTIONS="print_stacktrace=1:log_path=%s/san" % self.dir,
                   TSAN_OPTIONS="halt_on_error=0:handle_segv=2:log_path=%s/san" % self.dir)
        if "trailers" in o: env["NV_TRAILERS"] = "1"
        if "trakt-mute" in o and not os.path.lexists(art + "/trakt.txt"): open(art + "/trakt.txt", "w").write("none\tnone\n")
        env.pop("NV_FAKE_NET", None)
        if live: env.update(NV_LIVE_ONE_GUIDE="1")   # no guide from the net, only the list's own
        dev = [x[8:] for x in o if x.startswith("devmode:")]
        if "tmdb" in o or "seekr" in o or dev: env["NV_FAKE_NET"] = "http://127.0.0.1:%d" % port
        nord = [x[4:].lstrip(":") for x in o if x.split(":")[0] == "nord"]
        if nord:            # a pretend NordVPN (tests/nord.py); nord:refuses, nord:blocked; nord:in = logged in already; nord:all = and everything goes through it
            way, api = free_port(), free_port()
            if nord[0] in ("in", "all"): open(self.data + "/nord.txt", "w").write("abcdefghijklmnopqrstuvwx\nzyxwvutsrqponmlkjihgfedc\n")
            os.makedirs(self.tmp + "/nord")
            self.procs.append(subprocess.Popen([sys.executable, a.src + "/tests/nord.py", self.tmp + "/nord", str(way), str(api)] + nord[:1], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, preexec_fn=with_me))
            wait_port(way)
            if nord[0] == "all":
                env["NV_WORLD"] = str(port)     # the add-on is out in the world, not at home
                with open(self.data + "/ajustes.txt", "a") as f: f.write("nordAllLocal 0\n")
            env["NV_FAKE_NORD"] = "%d http://127.0.0.1:%d %s/nord/nord.pem" % (way, api, self.tmp)
        if dev:             # a TV that deletes its apps, refuses them its storage, and has a database that survives
            os.makedirs(self.tmp + "/luna")
            if dev[0] != "hidden": open(self.tmp + "/luna/devmode_enabled", "w").write("0123456789abcdef" * 4)
            service = free_port()
            env.update(NV_DEVMODE_DIR=self.tmp + "/luna", NV_BACKUP_DIR="/proc/refused", NV_SERVICE="http://127.0.0.1:%d" % service)
            self.procs.append(subprocess.Popen(["node", a.src + "/plugin-service/src/index.js"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, preexec_fn=with_me,
                                               env=dict(os.environ, NODE_PATH=a.src + "/tests/webos", DB8_FILE=self.tmp + "/db8", NUVIO_PLUGIN_TEST="1",
                                                        DB8_MODE="".join(x[3:] for x in o if x.startswith("db:")),
                                                        NUVIO_PLUGIN_PORT=str(service), NUVIO_PLUGIN_FETCH_PORT=str(free_port()))))
            wait_port(service)
        if "seekr" in o:    # the key lives in a file named after the account (src/seekr.c nameAccount)
            h = 1469598103934665603
            for b in b"demo": h = (h ^ b) * 1099511628211 & (1 << 64) - 1
            open("%s/seekr-%016x-key.txt" % (self.data, h), "w").write("sk_live_" + "0" * 64)
        if {"rewatch", "account", "aired"} & set(o): env["NV_PROBE_ACCOUNT"] = "1"
        if a.film: env["NV_PROBE_FILM"] = self.tmp + "/film"
        for x in o:
            if x.startswith("hitch:"): env["NV_PROBE_HITCH"] = x[6:]
            if x.startswith("env:"): env.update([x[4:].split("=", 1)])
        for k in ("http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "all_proxy"): env.pop(k, None)
        self.launch([a.bin, art], env)

    def session(self):
        import base64
        load = base64.urlsafe_b64encode(b'{"sub":"demo","exp":9999999999}').rstrip(b"=").decode()
        open(self.data + "/sessao.txt", "w").write("eyJhbGciOiJub25lIn0.%s.x\nrefresh\n0\n" % load)

    def phone_saves(self, titles):
        """The Trakt watchlist is now these titles (5+33), whoever changed it."""
        open(self.tmp + "/watchlist", "w").write(titles.replace("+", " "))

    def phone_rates(self, ratings):
        """The ratings on Trakt are now these (5=8+21=9), whoever gave them; with "down" Trakt takes none."""
        open(self.tmp + "/ratings", "w").write(ratings.replace("+", " "))

    def phone_drops(self, shows):
        """The shows dropped on Trakt are now these (15+33, none), whoever dropped them; with "down" Trakt takes none."""
        open(self.tmp + "/dropped", "w").write(shows.replace("none", "").replace("+", " "))

    def reinstall(self):
        """LG's Developer Mode ran out: the TV deleted the app with its folder, and it is installed again."""
        def wipe(): shutil.rmtree(self.data); os.makedirs(self.data)
        self.again(wipe)

    def launch(self, cmd, env):
        self.cmd, self.env = cmd, env
        self.app = subprocess.Popen(cmd, env=env, stdout=open(self.dir + "/out.txt", "a"), stderr=subprocess.STDOUT,
                                    preexec_fn=with_me)
        t = time.time() + 40
        while time.time() < t:
            if self.app.poll() is not None: raise Broken("the app closed while starting (code %s)" % self.app.returncode)
            s = socket.socket(socket.AF_UNIX)
            try: s.connect(self.tmp + "/s"); s.settimeout(30); self.sock = s; self.buf = b""; return
            except OSError: s.close(); time.sleep(0.05)
        raise Broken("the app never drew a frame")

    def again(self, between=lambda: None):
        """The TV closes the app without a word, as it does behind another one, and it is opened again."""
        self.keys.append("again"); self.sock.close(); self.sock = None
        self.app.kill(); self.app.wait(); between()
        if os.path.exists(self.tmp + "/s"): os.unlink(self.tmp + "/s")
        if os.path.exists(self.dir + "/app.log"): os.replace(self.dir + "/app.log", self.dir + "/app-before.log")
        self.launch(self.cmd, self.env)

    def crashed(self):
        """A crash, as src/crash.c writes it down in the signal (the sanitizer keeps the real one to itself)."""
        self.again(lambda: open(self.data + "/falha.txt", "w").write("versao 0\nsinal 11 codigo 1 endereco 0x1c fio 1 nuvio\npc ? 0x0\n"))

    def closes(self, how="closes"):
        """The TV closes the app and lets it say goodbye, or Back is held down, and it is opened again."""
        self.keys.append(how); self.ask("close" if how == "closes" else "key Exit 0"); self.sock.close(); self.sock = None
        try: rc = self.app.wait(15)
        except subprocess.TimeoutExpired: raise Broken("the app did not close in 15 s")
        if rc: raise Broken("the app died on its way out (code %s)" % rc)
        if os.path.exists(self.data + "/sessao-viva.txt"): raise Broken("the app closed without saying goodbye")
        os.unlink(self.tmp + "/s"); os.replace(self.dir + "/app.log", self.dir + "/app-before.log")
        self.launch(self.cmd, self.env)

    def relink(self, p, port):
        os.unlink(p); open(p, "w").write("Mock\thttp://127.0.0.1:%d/manifest.json\t1\t1\t0\n" % port)

    def ask(self, line):
        try:
            self.sock.sendall(line.encode() + b"\n")
            while b"\n" not in self.buf:
                d = self.sock.recv(65536)
                if not d: raise ConnectionError
                self.buf += d
        except socket.timeout:
            self.app.send_signal(signal.SIGABRT); time.sleep(1.5)   # the sanitizer prints where it was
            raise Broken("the app froze (no frame for 30 s) after: %s" % " ".join(self.keys[-8:]))
        except OSError:
            try: rc = self.app.wait(8)
            except subprocess.TimeoutExpired: rc = "?"
            if rc == 0: raise Broken("the app closed itself after: %s" % " ".join(self.keys[-8:]))
            raise Broken("the app died (code %s) after: %s" % (rc, " ".join(self.keys[-8:])))
        r, self.buf = self.buf.split(b"\n", 1)
        return r.decode()

    def state(self):
        s = json.loads(self.ask("state"))
        self.trail.append("%-6s %s %s%s" % (self.keys[-1] if self.keys else "", s["screen"], "+".join(s["open"]),
                                            " " + s["title"] if s["title"] else ""))
        self.where[len(self.keys)] = s["screen"] + ("+" + "+".join(s["open"]) if s["open"] else "")
        self.frames.append((s["cpu"], s["wall"], s["screen"] + ("+" + "+".join(s["open"]) if s["open"] else ""),
                            " ".join(self.keys[-3:]), s.get("stacks")))
        return s

    def press(self, key, hold=0, settle=900):
        self.keys.append(("hold:" if hold else "") + key)
        if self.ask("key %s %d" % (key, hold)) != "ok": raise SystemExit("unknown key: " + key)
        self.ask("settle %d" % (settle + hold) if settle >= 0 else "wait %d" % -settle)
        if self.a.film: self.state()

    def shot(self, label=""):
        if self.a.timing: return 255   # nothing is drawn: there is no picture
        p = "%s/%02d%s.png" % (self.dir, self.n, "-" + re.sub(r"\W+", "_", label)[:40] if label else ""); self.n += 1
        self.ask("shot " + self.tmp + "/s.ppm")
        px = png(self.tmp + "/s.ppm", p)
        return max(px[::997]) if px else 0

    def reports(self):
        return "".join(open(f, errors="replace").read() for f in sorted(glob.glob(self.dir + "/san.*")))

    def stop(self):
        try:
            if self.sock: self.sock.close()
        except OSError: pass
        for p in [self.app] + self.procs[::-1]:
            if p and p.poll() is None:
                p.terminate()
                try: p.wait(2)   # after a video it can hang here: the stand-in player lets go of its picture in a signal
                except subprocess.TimeoutExpired: p.kill(); p.wait()
        self.motion, self.nframes = [], 0
        if self.a.film and os.path.exists(self.tmp + "/film"):
            shutil.move(self.tmp + "/film", self.dir + "/film")
            json.dump({"keys": self.keys, "where": self.where}, open(self.dir + "/film.json", "w"))
            self.motion, self.nframes = look(self.a, self.dir)
        open(self.dir + "/keys.txt", "w").write(" ".join(self.keys) + "\n")
        open(self.dir + "/trail.txt", "w").write("\n".join(self.trail) + "\n")
        shutil.rmtree(self.tmp, ignore_errors=True)


def look(a, folder):
    """Runs motion.py on the film of one walk."""
    for x in glob.glob(folder + "/*-frame*.png"): os.remove(x)
    r = subprocess.run([sys.executable, HERE + "/motion.py", folder + "/film", a.bin, folder], text=True, capture_output=True, stdin=open(folder + "/film.json"))
    if r.returncode: raise Broken("motion.py: " + r.stderr.strip().split("\n")[-1])
    return json.loads(r.stdout)


def free_port():
    s = socket.socket(); s.bind(("127.0.0.1", 0)); p = s.getsockname()[1]; s.close(); return p


def wait_port(p):
    for _ in range(200):
        try: socket.create_connection(("127.0.0.1", p), 1).close(); return
        except OSError: time.sleep(0.05)
    raise Broken("the local addon did not start")


def film(a, still=False):
    """48 minutes of test card (the length the addon announces) with two audio and two subtitle tracks, made once.
    The still one is a single colour: when looking for things that jump, the film itself must not move."""
    p = os.path.join(tempfile.gettempdir(), "nuvio-walk-film-%s48.mkv" % ("still-" if still else ""))
    if os.path.exists(p): return p
    d = tempfile.mkdtemp()
    srt = "".join("%d\n%s --> %s\nLine %d of the film\n\n" % (i + 1, stamp(i * 5 + 1), stamp(i * 5 + 4), i + 1) for i in range(570))
    open(d + "/a.srt", "w").write(srt)
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "color=c=0x2a4a6a:s=480x270:r=6:d=2880" if still else "testsrc=s=480x270:r=6:d=2880",
                    "-f", "lavfi", "-i", "sine=f=220:d=2880", "-i", d + "/a.srt", "-map", "0:v", "-map", "1:a", "-map", "1:a",
                    "-map", "2:s", "-map", "2:s", "-c:v", "libx264", "-preset", "ultrafast", "-g", "12", "-pix_fmt", "yuv420p",
                    "-c:a", "aac", "-b:a", "24k", "-c:s", "srt", "-metadata:s:a:0", "language=eng", "-metadata:s:a:1", "language=por",
                    "-metadata:s:s:0", "language=eng", "-metadata:s:s:1", "language=por", d + "/f.mkv"], check=True)
    os.replace(d + "/f.mkv", p); shutil.rmtree(d); return p


def dubbed(a, folder, whole=True):
    """The same film with a Czech dub before the English audio. Its subtitles: Czech, English
    with only the signs ("Forced") and, when whole, all of the English."""
    p = folder + "/dub.mkv"
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", film(a, still=a.film), "-map", "0:v", "-map", "0:a", "-map", "0:s:1", "-map", "0:s:0",
                    *(["-map", "0:s:0"] if whole else []), "-c", "copy", "-metadata:s:a:0", "language=cze", "-metadata:s:a:1", "language=eng",
                    "-metadata:s:s:0", "language=cze", "-metadata:s:s:1", "language=eng", "-metadata:s:s:1", "title=Forced", "-disposition:s:1", "forced",
                    *(["-metadata:s:s:2", "language=eng"] if whole else []), p], check=True)
    return p


def only_dub(a, folder):
    """The film with a Czech dub and nothing else to listen to."""
    p = folder + "/wrong.mkv"
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", film(a, still=a.film), "-map", "0:v", "-map", "0:a:0", "-map", "0:s:0", "-c", "copy",
                    "-metadata:s:a:0", "language=cze", "-metadata:s:s:0", "language=eng", p], check=True)
    return p


def short(a, folder, sec=150):
    """What a fake source plays: the first two minutes and a half of it. An add-on's notice: 30 seconds."""
    p = folder + "/fake.mkv"
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", film(a, still=a.film), "-map", "0", "-c", "copy", "-t", str(sec), p], check=True)
    return p


def stamp(s): return "%02d:%02d:%02d,000" % (s // 3600, s // 60 % 60, s % 60)


def go_home(app, tries=14):
    """Back from anywhere must end on Home, or close the app from there."""
    for i in range(tries):
        s = app.state()
        # The trailer playing behind Home is Home.
        s["open"] = [o for o in s["open"] if o != "trailer" or s["screen"] != "home"]
        if s["screen"] == "home" and not s["open"]: return
        # Signed out on the way: there is no Home to go back to.
        if s["screen"] == "login" and app.mashing: return
        app.press("Back")
    s = app.state()
    if s["screen"] != "home" or [o for o in s["open"] if o != "trailer"]:
        raise Broken("%d Backs did not lead Home: still at %s %s" % (tries, s["screen"], s["open"]))


def check(app, cond, s=None):
    """screen=home  open=player  !open=detail  corner=1  log=REGEX  title  pos>5  playing=0  watched=1  saved=1  left=0  season=1/8+6  runs=14/16  audio=eng  sub~REGEX"""
    s = s or app.state()
    neg = cond.startswith("!"); c = cond[1:] if neg else cond
    if c.startswith("before="): ok = re.search(c[7:], open(app.dir + "/app-before.log", errors="replace").read()) is not None
    elif c.startswith("log="): ok = re.search(c[4:], open(app.dir + "/app.log", errors="replace").read()) is not None
    elif c.startswith("file="):   # file=ajustes.txt:REGEX - in the app's folder
        name, what = c[5:].split(":", 1); p = os.path.join(app.data, name)
        ok = os.path.exists(p) and re.search(what, open(p, errors="replace").read()) is not None
    elif c.startswith("open="): ok = c[5:] in s["open"]
    elif c.startswith("live~"): ok = re.search(c[5:], s["live"]) is not None
    elif c.startswith("sub~"): ok = re.search(c[4:], s["sub"]) is not None
    elif ">" in c: k, v = c.split(">"); ok = float(s[k]) > float(v)
    elif "<" in c: k, v = c.split("<"); ok = float(s[k]) < float(v)
    elif "=" in c: k, v = c.split("=", 1); ok = str(s[k]) == v
    else: ok = bool(s[c])
    return ok != neg, s


def until(app, cond, ms=20000):
    t = time.time() + ms / 1000
    while True:
        ok, s = check(app, cond)
        if ok: return
        if time.time() > t:
            raise Broken("expected %s, but: screen=%s open=%s title=%s video=%s pos=%s corner=%s audio=%s sub=%s live=%s" % (
                cond, s["screen"], s["open"], s["title"], s["video"], s["pos"], s["corner"], s["audio"], s["sub"], s["live"]))
        app.ask("wait 150")


def boot(app):
    until(app, "!open=opening", 25000)   # it eats the key that would skip it
    for _ in range(80):
        s = app.state()
        if s["screen"] in ("home", "login", "profiles") and s["pending"] == 0 and s["draws"] > 3: break
        app.ask("wait 200")
    # Rows still arrive from the addon after the first picture and move the others.
    if "no-addon" not in app.opts and "logged-out" not in app.opts:
        came = "log=catalogo da rede publicado|catalog built with"
        if any(o.startswith("net:") for o in app.opts):   # on a bad day it may never come
            t = time.time() + 6
            while time.time() < t and not check(app, came)[0]: app.ask("wait 300")
        else: until(app, came, 30000)
    app.ask("settle 2500")


def journey(app, todo):
    boot(app); steps(app, todo); app.shot("end")
    if app.state()["screen"] not in ("login", "profiles"): go_home(app); app.shot("home")


def steps(app, todo):
    for st in todo:
        m = re.match(r"(\w+):(.*)", st)
        k, v = (m[1], m[2]) if m else (st, "") if st in ("home", "controls", "keyboard-cut", "again", "closes", "heldback", "crashed", "hidden", "shown", "break", "reinstall", "sign-in") else ("press", st)
        if k == "press":
            mm = re.match(r"(.+)\*(\d+)$", v); v, n = (mm[1], int(mm[2])) if mm else (v, 1)
            for _ in range(n): app.press(v)
        elif k in ("fast", "burst"):   # fast:Right*6,OK - an impatient thumb; burst: in the middle of an animation
            for part in v.split(","):
                if part.startswith("shot="):   # as it looks while the thumb is still at it
                    app.ask("wait 500"); app.shot(part[5:]); continue
                part, n = part.split("*") if "*" in part else (part, 1)
                for _ in range(int(n)): app.press(part, settle=-130 if k == "fast" else -50)
            app.ask("settle 1500")
        elif k == "hold": app.press(v, hold=1100)
        elif k == "expect": until(app, v)
        elif k == "stays":   # stays:pos>60 - true now, and at every look for the next three seconds
            for _ in range(30):
                ok, s = check(app, v)
                if not ok: raise Broken("%s did not stay so: pos=%s screen=%s open=%s" % (v, s["pos"], s["screen"], s["open"]))
                app.ask("wait 100")
        elif k == "until":   # until:Back:corner=1 - as often as it takes, four at most
            key, cond = v.split(":", 1)
            for _ in range(4):
                if check(app, cond)[0]: break
                app.press(key)
            until(app, cond, 5000)
        elif k == "controls":   # hidden, OK pauses and shows them with Play in focus; the second one goes on
            until(app, "controls=0"); app.press("OK"); app.press("OK")
        elif k == "pause": time.sleep(float(v))
        elif k == "wait":    # in pieces: filmed on a slow machine a long one takes longer than ask() allows
            for left in range(int(v), 0, -5000): app.ask("wait %d" % min(left, 5000))
        elif k == "again": app.again(); boot(app)
        elif k in ("closes", "heldback"): app.closes(k); boot(app)
        elif k == "crashed": app.crashed(); boot(app)
        elif k == "reinstall": app.reinstall(); boot(app); until(app, "screen=login")
        elif k == "sign-in":
            open(app.data + "/perfis.txt", "w").write("1\t0\t1\t0\t#E0A030\tSomebody\t\t\n2\t0\t0\t0\t#3080E0\tElse\t\t\n")
            app.session(); app.ask("sign-in"); boot(app)
        elif k in ("hidden", "shown"): app.ask("window " + k); app.ask("settle 900")
        elif k == "saves": app.phone_saves(v)
        elif k == "rates": app.phone_rates(v)
        elif k == "drops": app.phone_drops(v)
        elif k == "break": app.ask("break"); app.ask("settle 900")
        elif k == "type": app.ask("text " + v); app.ask("settle 900")
        elif k == "nord":    # nord:shut - its servers answer nobody from now on; nord:open
            p = app.tmp + "/nord/shut"
            open(p, "w").close() if v == "shut" else os.path.exists(p) and os.unlink(p)
        elif k == "phone":   # what the phone sends to the page behind the QR code, and what it hears back
            # A pretend Seekr key, put together here: a whole one in the file looks like a leak.
            key = "sk_live_" + "0123456789abcdef" * 4
            at = "http://127.0.0.1:%d" % app.port
            text, status = {"whole": ('Key: "%s".' % key, 200), "cut": (key[:31], 422), "words": ("see you at eight", 422),
                            "login": ("Host: %s\nUsername: anna\nPassword: secret1" % at, 200), "wrong-login": (at + " anna secret2", 200),
                            "nord": ("Username\nabcdefghijklmnopqrstuvwx\nPassword\nzyxwvutsrqponmlkjihgfedc", 200)}.get(v) or (v if "://" in v else at + "/live/%s.m3u" % v, 200)
            url = app.ask("phone").strip()
            if not url: raise Broken("no page for the phone")
            net = urllib.request.build_opener(urllib.request.ProxyHandler({}))
            try:
                with net.open(url, timeout=10) as r: r.read()
                app.ask("settle 900")
                with net.open(url, urllib.parse.urlencode({"k": text}).encode(), timeout=10) as r: heard = r.status
            except urllib.error.HTTPError as e: heard = e.code
            except OSError as e: raise Broken("the phone's page did not answer: %s" % e)
            if heard != status: raise Broken("the phone heard %s, expected %s" % (heard, status))
        elif k == "picks": picks(app, v)
        elif k == "keyboard-cut":   # the same key pasted into LG's keyboard: SDL delivers 31 characters of it
            app.ask("text sk_live_" + "0123456789abcdef" * 4); app.ask("settle 900")
        elif k == "shot":
            if app.shot(v) < 24: raise Broken("the screen is black at '%s'" % v)
        elif k == "home": go_home(app)
        else: raise SystemExit("journeys.txt: unknown step " + st)


def picks(app, what):
    """What the page for choosing channels does on the phone (src/live_pick.js): picks:Sweden,United.Kingdom/-Kids,one-show,+Arena.1/keep
    = these countries; without a kind, with the one-show channels, with this one; and then Keep. "here" takes the choice back from the TV."""
    net = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    for _ in range(200 if what == "ready" else 1):       # from My channels the page comes once the list is read
        url = app.ask("phone").strip()
        if url: break
        app.ask("wait 100")
    if not url: raise Broken("no page for the phone")
    def get(name):
        with net.open(url + "/" + name, timeout=10) as r: return r.read()
    def post(**f):
        with net.open(url + "/f", urllib.parse.urlencode(f, safe=",").encode(), timeout=10) as r:
            if r.status != 204: raise Broken("the phone heard %d for its choice" % r.status)
        app.ask("settle 600")
    def at(want):
        for _ in range(200):
            s = json.loads(get("s"))
            if s["at"] == want: return s["id"]
            app.ask("wait 100")
        raise Broken("the phone's page is at %s, not %s" % (s["at"], want))
    if what == "ready": at("pick"); app.ask("settle 600"); return      # the list is read and the TV shows it
    if what == "here": post(id=at("tv"), do="here"); at("pick"); return
    groups, _, more = what.replace(".", " ").partition("/")
    more, _, do = more.partition("/")
    if b"pick.js" not in get("pick") or b"XMLHttpRequest" not in get("pick.js"): raise Broken("the phone's page is not whole")
    d, ways = (at("pick"), json.loads(get("d")))[1], [x for x in more.split(",") if x]
    def those(rows, names):      # the numbers of what is called so
        known = {r[1]: r[0] for r in rows}
        for x in names:
            if x not in known: raise Broken("the phone has no %s, only %s" % (x, ", ".join(known)))
        return [known[x] for x in names]
    kinds, singles = [k[1] for k in d["kinds"]], [(i, c[0]) for i, c in enumerate(d["c"])]
    away = sum(1 << t for t in those(d["kinds"], [x[1:] for x in ways if x[0] == "-" and x[1:] in kinds]))
    post(id=d["id"], g=",".join(map(str, those(d["groups"], [g for g in groups.split(",") if g]))), t=away, o=0 if "one-show" in ways else 1,
         **{"in": ",".join(map(str, those(singles, [x[1:] for x in ways if x[0] == "+"])))},
         out=",".join(map(str, those(singles, [x[1:] for x in ways if x[0] == "-" and x[1:] not in kinds]))), **({"do": do} if do else {}))


# What a thumb does: mostly arrows and OK, some Back, the odd colour key, and
# bursts, because that is what an impatient person does.
MASH = ["Up"] * 9 + ["Down"] * 14 + ["Left"] * 9 + ["Right"] * 14 + ["OK"] * 13 + ["Back"] * 6 + \
       ["Blue", "Red", "Green", "Yellow", "ChUp", "ChDown", "Play", "Pause", "0"]


# The rounds take turns: the default app, then each way it can be set up or let down.
MASH_KINDS = [[], ["net:strange"], ["look:1.6"], ["net:flaky"], ["set:cornerLocal=1", "no-film"], ["look:classic"],
              ["net:slow"], ["set:colorLocal=2"], ["fresh"], ["net:strange", "set:threePlacesLocal=1"],
              ["set:oneRowLocal=1"], ["look:1.6", "net:slow"], ["set:animacoes=1"], ["tmdb"], ["tmdb", "net:strange"],
              ["live:60"], ["live:520", "tmdb"]]


# Where a round starts, and where it is put back when it gets stuck in one place.
PLACES = ["", "Up Right*2 OK Down", "Up Right OK Down*2", "Down*2 OK wait:2500 Back", "Up Right*8 OK Down Right OK", "Up Right OK", "Up Right*2 OK", "Up Right*8 OK Down", "Down*2 OK", "Down OK", "Up Right*2 OK Down*2",
          "Up Right*8 OK Down*2 OK", "Down*3 Right*2 OK", "Up Right*7 OK", "hold:OK", "Blue"]


def mash(app, seed, count):
    rnd = random.Random(seed); app.mashing = True; boot(app); left = count; here, stuck = None, 99
    while left > 0:
        if stuck > 45:
            if here: go_home(app)
            place = rnd.choice(PLACES) if here else PLACES[seed % len(PLACES)]
            steps(app, place.split()); stuck, here = 0, "?"
        k = rnd.choice(MASH)
        if k == "Back" and here == "home": continue   # it would close the app, as it should
        burst = rnd.choice([1, 1, 1, 1, 1, 2, 3, 6]) if k in ("Up", "Down", "Left", "Right") else 1
        hold = 1100 if k in ("OK", "Down", "Right") and rnd.random() < 0.06 else 0
        for _ in range(burst): app.press(k, hold, settle=rnd.choice([0, 0, 60, 200, 700]))
        left -= burst
        if rnd.random() < 0.03: app.ask("wait %d" % rnd.choice([800, 2500]))
        s = app.state(); now = s["screen"] + "+".join(s["open"])
        # Random OKs soon end in the player from anywhere: it gets a shorter stay.
        stuck = stuck + burst * (3 if "player" in s["open"] else 1) if now == here or "player" in s["open"] else stuck // 2
        here = now
        if "log" in s["open"]: app.press("Back")   # the log panel eats every key
        if len(app.keys) % 60 < burst and app.shot() < 12: raise Broken("the screen is black")
    app.shot("end"); go_home(app)


def summary(text):
    """One line per distinct sanitizer finding: what, and the first line of ours."""
    seen = {}
    for block in re.split(r"(?=^=+\d+=+ERROR|^\S+:\d+:\d+: runtime error|^WARNING: ThreadSanitizer)", text, flags=re.M):
        m = re.search(r"ERROR: \w+Sanitizer:? ([\w-]+)|runtime error: (.*)|ThreadSanitizer: (.*?) \(", block)
        if not m: continue
        frames = re.findall(r"#\d+ \S+ in (\S+) (?:\S*/)?src/([\w.]+:\d+)", block) or \
                 re.findall(r"#\d+ (\S+) (?:\S*/)?src/([\w.]+:\d+)", block)
        at = re.match(r"(?:\S*/)?src/([\w.]+:\d+)", block)
        what = next(x for x in m.groups() if x)
        where = " < ".join("%s %s" % f for f in frames[:3]) or (at[1] if at else "?")
        seen.setdefault((what if "runtime" not in block[:200] else re.sub(r"0x\w+|\d{3,}", "N", what),
                         frames[0][1] if frames else where), [where, 0])[1] += 1
    return ["%s at %s (x%d)" % (k[0], v[0], v[1]) for k, v in seen.items()]


def one(a, name, opts, fn):
    t0, app, problem = time.time(), None, None
    try:
        app = App.__new__(App); App.__init__(app, a, name, opts); fn(app)
    except Broken as e: problem = str(e)
    except Exception as e: problem = "walk.py: %s: %s" % (type(e).__name__, e)
    finally:
        try: app.stop()
        except Exception as e: problem = problem or "stop: %s" % e
    san = summary(app.reports())
    r = {"name": name, "ok": not problem and not san, "problem": problem, "san": san, "keys": len(getattr(app, "keys", [])),
         "s": time.time() - t0, "frames": app.frames, "last": app.keys[-12:], "motion": getattr(app, "motion", []), "n": getattr(app, "nframes", 0)}
    print("%-4s %-22s %4d keys %5.1fs%s" % ("ok" if r["ok"] else "FAIL", name, r["keys"], r["s"],
          "" if r["ok"] else "  " + (problem or san[0])), flush=True)
    return r


def selftest(a):
    """Breaks the app on purpose in four ways: a walk that calls any of them fine is useless."""
    def bad(i):
        def run(app):
            boot(app)
            if i: app.sock.settimeout(4); app.ask("oops %d" % i)
            else: app.ask("oops 0")
            app.ask("settle 300"); app.state()
        return run
    names = ["crash", "use-after-free", "freeze", "closes"]
    with cf.ThreadPoolExecutor(4) as ex: rs = list(ex.map(lambda i: one(a, "self-" + names[i], [], bad(i)), range(4)))
    missed = [r["name"] for r in rs if r["ok"]] + ([] if rs[0]["san"] and rs[1]["san"] else ["no sanitizer report"])
    print("selftest: " + ("the walk missed " + ", ".join(missed) if missed else "all four faults caught (the FAIL lines above are wanted)"))
    sys.exit(1 if missed else 0)


_names = {}


def culprit(a, stacks):
    """The deepest chain of our own functions that most samples of the frame share."""
    want = sorted({pc for st in stacks for pc in st} - set(_names))
    if want:
        r = subprocess.run(["addr2line", "-f", "-e", a.bin] + ["%x" % max(0, pc - 1) for pc in want],
                           capture_output=True, text=True).stdout.split("\n")
        for i, pc in enumerate(want):
            fn, at = r[2 * i], r[2 * i + 1]
            _names[pc] = "%s %s" % (fn, os.path.basename(at).split(" ")[0]) if "/src/" in at or at.startswith("src/") else None
    count = {}
    for st in stacks:
        chain = [_names[pc].split(" ")[0] for pc in reversed(st) if _names.get(pc) and not _names[pc].startswith(("main ", "sample "))]
        for d in range(1, len(chain) + 1): count[tuple(chain[:d])] = count.get(tuple(chain[:d]), 0) + 1
    good = [c for c, n in count.items() if n * 2 >= len(stacks)]
    best = max(good, key=len, default=())
    leaf = max((c for c in count if len(c) > len(best) and c[:len(best)] == best), key=lambda c: count[c], default=best)
    return list(best) or list(leaf)[:3]


SEEN = os.path.join(HERE, "motion-seen.txt")


def motions(rs, accept=False):
    """The findings of all walks, each kind of place once, the most visible first."""
    seen = {}
    for r in rs:
        for x in r["motion"]:
            k = (x["kind"], x["who"])
            v = seen.setdefault(k, [x, 0, set()]); v[1] += 1
            v[2].add("%s %s %s" % (r["name"], x["kind"], x["who"].split(" ")[0]))
            if x["size"] > v[0]["size"]: v[0] = x
    # What somebody already looked at and let through (motion-seen.txt) goes to the end, one line each.
    order = ["jump", "blink", "flash", "flicker", "wobble", "stall", "cut", "shift"]
    known = {l.strip() for l in open(SEEN) if l.strip() and l[0] != "#"} if os.path.exists(SEEN) else set()
    found = sorted(seen.values(), key=lambda v: (order.index(v[0]["kind"]), -v[0]["size"]))
    old = [v for v in found if v[2] <= known]; found = [v for v in found if not v[2] <= known]
    if accept and found:
        with open(SEEN, "a") as f: f.write("".join(l + "\n" for l in sorted(set().union(*(v[2] for v in found)) - known)))
    out = ["", "%d frames looked at, %d new movements an eye could trip over (and %d seen before):" % (sum(r["n"] for r in rs), len(found), len(old))]
    for x, n, _ in found:
        b = x["box"]
        out += ["", "%-8s %s%s" % (x["kind"], x["note"], "  (%d times)" % n if n > 1 else ""),
                "         %s, %d frames after %s, at %d,%d %dx%d%s" % (x["where"], x["after"], x["pressed"], b[0], b[1], b[2] - b[0], b[3] - b[1],
                                                               ", with %d more" % x["also"] if x["also"] else ""),
                "         drawn by %s" % x["who"], "         " + x["pic"]]
    return out + ([""] if old else []) + ["seen     %-8s %s  %s" % (x["kind"], x["who"].split(" ")[0], x["pic"]) for x, _, _ in old]


def journeys(path):
    out = []
    for l in open(path):
        l = l.split("#")[0].strip()
        if not l: continue
        name, opts, steps = (x.strip() for x in l.split("|"))
        out.append((name, opts.split(), steps.split()))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--file", default=os.path.join(HERE, "journeys.txt"), help="another list of journeys")
    p.add_argument("names", nargs="*"); p.add_argument("--mash", type=int, default=0, metavar="ROUNDS")
    p.add_argument("--seed", type=int, default=1); p.add_argument("--keys", type=int, default=250)
    p.add_argument("--opt", action="append", default=[], help="one more option for every walk (as in journeys.txt)")
    p.add_argument("--src", default=ROOT); p.add_argument("--bin"); p.add_argument("-o", dest="out", default="/tmp/nuvio-walk")
    p.add_argument("-j", type=int, default=0); p.add_argument("--timing", action="store_true")
    p.add_argument("--speed", type=float, default=None); p.add_argument("--draw", action="store_true")
    p.add_argument("--film", action="store_true", help="record every frame on a 60 per second clock and list what jumps, blinks or stutters")
    p.add_argument("--again", action="store_true", help="with --film: look at the films of the last run again (after changing motion.py)")
    p.add_argument("--accept", action="store_true", help="with --film: you looked at the pictures; list these as seen from now on")
    p.add_argument("--selftest", action="store_true", help="check that broken apps are noticed")
    p.add_argument("--size", default="960x540")
    a = p.parse_args(); a.src = os.path.abspath(a.src); a.size = tuple(int(x) for x in a.size.split("x"))
    if a.speed is None: a.speed = 1.0 if a.timing or a.film else 2.0
    if a.film: a.draw = True; a.size = (480, 270)   # software drawing: four times the pixels, four times the wait
    if not a.bin:
        a.bin = "/tmp/nuvio-walk-fast" if a.timing or a.film else "/tmp/nuvio-walk-san"
        subprocess.run(["bash", ROOT + "/tools/build-linux.sh"], check=True,
                       env=dict(os.environ, NV_SRC=a.src, NV_SAIDA=a.bin, NV_PROBE="1", NV_SAN="" if a.timing or a.film else "1"))
    os.makedirs(a.out, exist_ok=True)
    if a.selftest: film(a); selftest(a)
    if a.mash:
        kinds = [MASH_KINDS[s % len(MASH_KINDS)] if not a.opt else a.opt for s in range(a.seed + a.mash)]
        jobs = [("mash-%d" % s, kinds[s], (lambda s: lambda app: mash(app, s, a.keys))(s)) for s in range(a.seed, a.seed + a.mash)]
    else:
        js = journeys(a.file)
        if a.names: js = [j for j in js if j[0] in a.names]
        if any(o.startswith("look:") for o in a.opt): js = [j for j in js if "only:2.0" not in j[1]]
        if not js: sys.exit("no journey called " + " ".join(a.names))
        jobs = [(n, o + a.opt, (lambda st: lambda app: journey(app, st))(st)) for n, o, st in js]
    if a.again:
        def one_again(x):
            m, n = look(a, os.path.dirname(x)); return dict(name=x.split("/")[-2], motion=m, n=n)
        with cf.ThreadPoolExecutor(a.j or os.cpu_count() or 2) as ex: rs = list(ex.map(one_again, sorted(glob.glob(a.out + "/*/film"))))
        text = "\n".join(motions(rs, a.accept)); open(a.out + "/report.txt", "w").write(text + "\n"); print(text); return
    film(a, still=a.film); t0 = time.time()
    n = a.j or (1 if a.timing else os.cpu_count() or 2)
    with cf.ThreadPoolExecutor(n) as ex: rs = list(ex.map(lambda j: one(a, *j), jobs))
    # An `expect` that came too late on a busy machine gets a second chance, alone.
    # A crash, a freeze or a memory error never does.
    again = [i for i, x in enumerate(rs) if not x["ok"] and not x["san"] and re.match("expected|walk.py: ", x["problem"] or "")]
    for i in again if len(again) <= 3 else []:
        first = rs[i]["problem"]; rs[i] = one(a, *jobs[i]); rs[i]["first"] = first
    out = ["%d of %d walks fine, %d keys in %.0f s" % (sum(r["ok"] for r in rs), len(rs), sum(r["keys"] for r in rs), time.time() - t0)]
    for r in rs:
        if r["ok"] and r.get("first"): out += ["", "SECOND TRY %s   the first time: %s" % (r["name"], r["first"])]
        if r["ok"]: continue
        out += ["", "FAIL %s   (%s/%s)" % (r["name"], a.out, r["name"])]
        if r["problem"]: out.append("  " + r["problem"])
        out += ["  memory: " + x for x in r["san"]]
    seen = {}
    for r in rs:
        for f in r["frames"]: seen[f[2]] = seen.get(f[2], 0) + 1
    if a.mash and seen:
        total = sum(seen.values())
        out += ["", "Where the keys landed (screen + what was open over it):"] + \
               ["  %4.1f%%  %s" % (100 * n / total, k) for k, n in sorted(seen.items(), key=lambda x: -x[1])[:40]]
    if a.timing:
        slow = sorted((f for r in rs for f in r["frames"] if f[0] >= 4), key=lambda f: -f[0])
        out += ["", "Slowest frames: CPU of the UI thread without the drawing itself. The TV is about",
                "5 times slower and has 16 ms per frame, so 4 ms here is already a skipped frame."]
        seen = {}
        for f in slow: seen.setdefault((f[2], tuple(culprit(a, f[4])[-1:])), f)
        held = sorted((f for r in rs for f in r["frames"] if f[1] > 60 and f[1] > 4 * f[0]), key=lambda f: -f[1])[:6]
        for f in list(seen.values())[:18]:
            out.append("  %6.1f ms  %-26s after %-18s %s" % (f[0], f[2], f[3], " > ".join(culprit(a, f[4]))))
        if held: out += ["", "The UI thread stood still, waiting (disk, lock, network), not computing:"] + \
                        ["  %6.0f ms  %-26s after %s" % (f[1], f[2], f[3]) for f in held]
    if a.film: out += motions(rs, a.accept)
    text = "\n".join(out); open(a.out + "/report.txt", "w").write(text + "\n"); print("\n" + text)
    sys.exit(0 if all(r["ok"] for r in rs) else 1)


if __name__ == "__main__": main()
