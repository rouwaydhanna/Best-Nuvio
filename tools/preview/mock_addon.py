#!/usr/bin/env python3
"""Offline Stremio addon for preview.sh --mock.

Serves the 40 titles whose art ships in deploy/app/art (backdrop NN.jpg,
poster/NN.jpg, logo/NN.png) as real catalog items with names, synopses,
ratings, episodes and streams, so Home, the title page and the Sources sheet
show what they show on the TV. The synopses and ratings are placeholders.

    python3 tools/preview/mock_addon.py PORT ART_DIR [FILM]

With FILM (preview.sh --film) every source plays that file, after a short wait
like the one of a real source. Without it no source opens.
"""
import json, os, re, sys, time
from urllib.parse import unquote
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT, ART = int(sys.argv[1]), os.path.abspath(sys.argv[2])
BASE = "http://127.0.0.1:%d" % PORT
FILM = sys.argv[3] if len(sys.argv) > 3 else ""
# name, kind, year, genre: in the order of the art files.
TITLES = [l.split("|") for l in """Fallout|series|2024|Sci-Fi
Widow's Bay|series|2026|Horror
The Prestige|movie|2006|Drama
One Battle After Another|movie|2025|Action
From|series|2022|Horror
Frequency|movie|2000|Sci-Fi
Outcome|movie|2026|Comedy
The Devil Wears Prada 2|movie|2026|Comedy
The Invite|movie|2026|Comedy
Prisoners|movie|2013|Thriller
Spaceman|movie|2024|Sci-Fi
We Bury the Dead|movie|2025|Horror
The Martian|movie|2015|Sci-Fi
Project Hail Mary|movie|2026|Sci-Fi
Space/Time|movie|2026|Sci-Fi
3 Body Problem|series|2024|Sci-Fi
Mercy|movie|2026|Thriller
Extrapolations|series|2023|Drama
The Wrecking Crew|movie|2026|Action
The Mist|movie|2007|Horror
Night Train|movie|2023|Action
Lost|series|2004|Drama
She Rides Shotgun|movie|2025|Thriller
The Terminal List|series|2022|Action
Psycho Killer|movie|2026|Horror
Nancy Drew|series|2019|Mystery
Off the Grid|movie|2025|Action
Locke & Key|series|2020|Fantasy
The Marsh King's Daughter|movie|2023|Thriller
It: Welcome to Derry|series|2025|Horror
June & John|movie|2025|Romance
WandaVision|series|2021|Sci-Fi
Last Breath|movie|2025|Thriller
The Day of the Jackal|series|2024|Thriller
1992|movie|2024|Action
The Umbrella Academy|series|2019|Sci-Fi
28 Years Later|movie|2025|Horror
The Night Manager|series|2016|Thriller
Mr. K|movie|2025|Fantasy
Game of Thrones|series|2011|Fantasy""".splitlines()]
SYN = ("Placeholder synopsis for %s. A quiet life comes apart in a single night, and the only way back "
       "is through the people who wanted it to end. What follows is part chase, part confession.")
CATALOGS = [("popular", "movie", "Popular"), ("popular", "series", "Popular"),
            ("new", "movie", "New releases"), ("top", "series", "Top rated")]


def item(i, full=False):
    name, kind, year, genre = TITLES[i]
    m = {"id": "tt99%05d" % i, "type": kind, "name": name,
         "poster": "%s/art/poster/%02d.jpg" % (BASE, i),
         "background": "%s/art/%02d.jpg" % (BASE, i),
         "logo": "%s/art/logo/%02d.png" % (BASE, i),
         "releaseInfo": year, "imdbRating": "%.1f" % (6.2 + (i * 7 % 27) / 10),
         "genres": [genre], "runtime": "%d min" % (48 if kind == "series" else 97 + i),
         "description": SYN % name}
    if full:
        m["cast"] = ["First Actor", "Second Actor", "Third Actor"]
        m["director"] = ["Some Director"]
        if kind == "series":
            m["videos"] = [{"id": "%s:%d:%d" % (m["id"], s, e), "season": s, "episode": e,
                            "title": "Episode %d" % e, "overview": SYN % ("episode %d" % e),
                            "released": "%d-0%d-1%dT00:00:00.000Z" % (int(year) + s - 1, s, e),
                            "thumbnail": "%s/art/%02d.jpg" % (BASE, (i + s * 8 + e) % 40)}
                           for s in (1, 2) for e in range(1, 9)]
    return m


def streams(kind, ident):
    i = int(re.search(r"tt99(\d{5})", ident).group(1))
    n = re.sub(r"\W+", ".", TITLES[i][0])
    tags = [["2160p WEB-DL DV HDR Atmos HEVC NF", 18.4], ["2160p BluRay REMUX HDR10 TrueHD", 54.0],
            ["1080p WEB-DL H.264 AAC", 5.2], ["720p WEB H.264", 1.6]][i % 5 % 3:]
    if i % 9 == 8:
        return []
    return [{"name": "Mock\n" + t.split()[0], "title": "%s.%s\n\U0001f4be %.1f GB \U0001f464 %d" % (
             n, t.replace(" ", "."), gb, 40 + i), "url": "%s/%s.mkv" % (BASE, "film" if FILM else "none")} for t, gb in tags]


class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def do_GET(self):
        p = self.path.split("?")[0]
        if p.startswith("/art/") and ".." not in p:
            f = os.path.join(ART, p[5:])
            if not os.path.isfile(f): return self.send_error(404)
            data = open(f, "rb").read()
            return self.out(data, "image/png" if f.endswith("png") else "image/jpeg")
        parts = p.strip("/").removesuffix(".json").split("/")
        n = range(len(TITLES))
        if parts[0] == "manifest":
            r = {"id": "mock.preview", "version": "1.0.0", "name": "Mock", "types": ["movie", "series"],
                 "resources": ["catalog", "meta", "stream"], "idPrefixes": ["tt"],
                 "catalogs": [{"id": c, "type": t, "name": l} for c, t, l in CATALOGS] +
                             [{"id": "find", "type": t, "name": "Search",
                               "extra": [{"name": "search", "isRequired": True}]} for t in ("movie", "series")]}
        elif parts[0] == "film.mkv" and FILM: return self.film()
        elif parts[0] == "catalog" and len(parts) == 4 and parts[3].startswith("search="):
            q = unquote(parts[3][7:]).lower()
            r = {"metas": [item(i) for i in n if TITLES[i][1] == parts[1] and q in TITLES[i][0].lower()]}
        elif parts[0] == "catalog":
            ids = [i for i in n if TITLES[i][1] == parts[1]]
            if parts[2] in ("new", "top"): ids.reverse()
            r = {"metas": [item(i) for i in ids] if len(parts) == 3 else []}
        elif parts[0] == "meta": r = {"meta": item(int(parts[2][4:9]), True)}
        elif parts[0] == "stream": r = {"streams": streams(parts[1], parts[2])}
        else: return self.send_error(404)
        self.out(json.dumps(r).encode(), "application/json")

    def film(self):
        size, m = os.path.getsize(FILM), re.match(r"bytes=(\d+)-(\d*)", self.headers.get("Range", ""))
        a = int(m.group(1)) if m else 0
        b = min(int(m.group(2)) if m and m.group(2) else size - 1, size - 1)
        if a == 0: time.sleep(1.5)
        self.send_response(206 if m else 200)
        self.send_header("Content-Type", "video/x-matroska")
        self.send_header("Accept-Ranges", "bytes")
        if m: self.send_header("Content-Range", "bytes %d-%d/%d" % (a, b, size))
        self.send_header("Content-Length", str(b - a + 1))
        self.end_headers()
        try:
            with open(FILM, "rb") as f:
                f.seek(a)
                left = b - a + 1
                while left > 0:
                    d = f.read(min(1 << 16, left))
                    if not d: break
                    self.wfile.write(d); left -= len(d)
        except (BrokenPipeError, ConnectionResetError): pass

    def out(self, data, kind):
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
