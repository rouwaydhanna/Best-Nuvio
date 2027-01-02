"""A pretend source of live channels for the walks (option live:N in journeys.txt): a list of
N channels in several countries, some of them twice in another quality, and a guide around now.

  live.py PORT N FILM     /list.m3u, /guide.xml, and every channel plays FILM
                          (the ones called "Silent" never answer)"""
import atexit, http.server, os, random, shutil, subprocess, sys, tempfile, time
port, n, film = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
SHUT = os.environ.get("NV_SHUT")            # the walks "liveabroad", "liveshut": closed to whoever does not come through tests/nord.py
LISTS = SHUT or os.environ.get("NV_TV_TAKES")
if LISTS:                                   # also "livestubborn": playlists, and a piece of one is a .ts
    ts = tempfile.mkdtemp() + "/piece.ts"; atexit.register(shutil.rmtree, os.path.dirname(ts), True)
    subprocess.run(["ffmpeg", "-v", "error", "-i", film, "-map", "0:v:0", "-map", "0:a:0", "-c:v", "copy", "-c:a", "aac", "-t", "120", ts]); film = ts
BASE = "http://127.0.0.1:%d" % port
FIRST = [("Kanal Ett", "Sweden", "general"), ("Kanal Tva", "Sweden", "general"), ("Nyhetskanalen", "Sweden", "news"), ("Barnens", "Sweden", "kids"),
         ("Sport Nord", "Sweden", "sports"), ("Filmklubben", "Sweden", "movies"), ("Silent", "Sweden", "general"), ("Stockholm Live", "Sweden", "general"),
         ("En Kanal Med Ett Ganska Langt Namn", "Sweden", "general"), ("Norge En", "Norway", "general"), ("Kino Nord", "Norway", "movies"), ("Dansk TV", "Denmark", "general"),
         ("World News", "United Kingdom", "news"), ("Classic Cinema", "United Kingdom", "movies"), ("Racing", "United Kingdom", "sports"), ("Garden Life", "United Kingdom", "general")]
LANDS = ["Sweden", "Norway", "Denmark", "Finland", "United Kingdom", "United States", "Germany", "France", "Spain", "Italy"]
KINDS = ["general", "movies", "series", "sports", "news", "kids", "music", "documentary"]
r = random.Random(4)
WORDS = "North South River Mountain City Night Morning Star Silver Blue Garden Ocean Harbour Forest Island Planet".split()
chans = list(FIRST)
while len(chans) < n:
    k = r.choice(KINDS); chans.append(("%s %s %d" % (r.choice(WORDS), r.choice(WORDS), len(chans)), r.choice(LANDS), k))
chans = chans[:n]
TITLES = {"movies": [("The Long Way Home", 1998), ("A House by the Sea", 2011), ("Midnight in the North", 2019), ("The Last Train", 1987), ("Two Brothers", 2004)],
          "sports": ["Football: Goteborg - Malmo", "Ice hockey: the final", "Racing: qualifying", "Studio sport"], "news": ["The news", "The news at length", "Weather and roads"],
          "kids": ["The little train", "Pelle and the moon", "Drawing with Ida"], "": ["Homes by the coast", "The quiz", "Cooking for friends", "A walk in the woods", "The evening show", "Antiques at home"]}


def playlist():
    out = ['#EXTM3U x-tvg-url="%s/guide.xml"' % BASE]
    for i, (name, land, kind) in enumerate(chans):
        for q in (["HD", "SD"] if i % 5 == 0 else [""]):
            out.append('#EXTINF:-1 tvg-id="ch%d" group-title="%s;%s",%s%s' % (i, land, kind.capitalize(), name, " " + q if q else ""))
            out.append("%s/%s/%d%s%s" % (BASE, "silent" if name == "Silent" else "live", i, q, ".m3u8" if LISTS else ""))
    return "\n".join(out) + "\n"


def guide():
    now = int(time.time()) // 300 * 300; x = ['<?xml version="1.0" encoding="UTF-8"?><tv>']
    d = lambda t: time.strftime("%Y%m%d%H%M%S +0000", time.gmtime(t))
    for i, (name, _, _) in enumerate(chans): x.append('<channel id="ch%d"><display-name>%s</display-name></channel>' % (i, name))
    for i, (name, _, kind) in enumerate(chans):
        if i % 11 == 7: continue              # nobody says what is on
        q = random.Random(i); t = now - q.randrange(2, 9) * 600
        if name == "Filmklubben": t = now - 1800; TITLES["movies"].insert(0, ("The Martian", 2015))
        while t < now + 30 * 3600:
            m = 90 + q.randrange(5) * 10 if kind == "movies" else q.choice([10, 15, 30, 30, 45, 60]); p = q.choice(TITLES.get(kind) or TITLES[""])
            if name == "Filmklubben" and t < now: p = TITLES["movies"].pop(0)   # a film the pretend TMDB knows
            year = p[1] if isinstance(p, tuple) else 0; p = p[0] if year else p
            x.append('<programme start="%s" stop="%s" channel="ch%d"><title>%s</title><desc>%s</desc>%s</programme>' % (d(t), d(t + m * 60), i, p,
                     "Two people who once knew each other well meet again in the town where everything began. Neither of them is there by chance, and the winter is only getting started.",
                     "<date>%d</date><category>Movie</category>" % year if year else "<category>%s</category>" % {"sports": "Sports", "news": "News", "kids": "Children"}.get(kind, "Show")))
            t += m * 60
    return "".join(x) + "</tv>"


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def do_HEAD(self): self.do_GET()
    def do_GET(self):
        p = self.path
        if p.startswith("/silent"): time.sleep(25); return self.send_error(404)
        if SHUT and p.startswith("/live/") and not self.headers.get("X-From"): return self.send_error(403)
        if p.startswith("/live/") and p.endswith(".m3u8"):      # the walk "livestubborn": a playlist with the film as its one piece
            p = "#EXTM3U\n#EXT-X-TARGETDURATION:600\n#EXTINF:600,\n%s/live/x.ts\n#EXT-X-ENDLIST\n" % BASE
            self.send_response(200); self.send_header("Content-Length", str(len(p))); self.end_headers()
            if self.command != "HEAD": self.wfile.write(p.encode())
            return
        if p.startswith("/live/"):
            size = os.path.getsize(film); a = self.headers.get("Range", ""); at = int(a[6:].split("-")[0]) if a.startswith("bytes=") else 0
            self.send_response(206 if a else 200); self.send_header("Content-Length", str(size - at)); self.send_header("Accept-Ranges", "bytes")
            if a: self.send_header("Content-Range", "bytes %d-%d/%d" % (at, size - 1, size))
            self.end_headers()
            if self.command == "HEAD": return
            try:
                with open(film, "rb") as f:
                    f.seek(at)
                    while True:
                        b = f.read(1 << 17)
                        if not b: break
                        self.wfile.write(b)
            except OSError: pass
            return
        b = (playlist() if p == "/list.m3u" else guide() if p == "/guide.xml" else "").encode()
        self.send_response(200 if b else 404); self.send_header("Content-Length", str(len(b))); self.end_headers()
        if self.command != "HEAD": self.wfile.write(b)


http.server.ThreadingHTTPServer(("127.0.0.1", port), H).serve_forever()
