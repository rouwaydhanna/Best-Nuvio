# Mock TMDB for tests/showcase_rel.sh. Prints its port, then serves:
#   /3/<movie|tv>/<id>/external_ids     -> imdb_id "tt<id>" (id 404 has none)
#   /3/<movie|tv>/<id>/recommendations  -> fixed lists per seed
#   /count                              -> how many external_ids were asked
import json, re, sys
from http.server import BaseHTTPRequestHandler, HTTPServer

pedidos = {"ids": 0}
RECS = {  # seed -> recommended movie ids, best first
    "1": [10, 11, 12, 2],      # 2 is itself a seed: must never come back
    "2": [11, 13, 10],
    "3": [11, 14],
}

def item(i, tipo="movie"):
    return {"id": i, "media_type": tipo, "title": f"Movie {i}", "name": f"Show {i}",
            "poster_path": f"/p{i}.jpg", "backdrop_path": f"/b{i}.jpg",
            "release_date": "2024-01-01", "vote_average": 7.5, "overview": "x"}

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        p = self.path.split("?")[0]
        m = re.match(r"^/3/(movie|tv)/(\d+)/(external_ids|recommendations)$", p)
        if p == "/count":
            corpo = {"ids": pedidos["ids"]}
        elif m and m.group(3) == "external_ids":
            pedidos["ids"] += 1
            corpo = {"imdb_id": None if m.group(2) == "404" else "tt" + m.group(2)}
        elif m:
            tipo = "tv" if m.group(1) == "tv" else "movie"
            corpo = {"results": [item(i, "movie") for i in RECS.get(m.group(2), [])]}
        else:
            self.send_response(404); self.end_headers(); return
        b = json.dumps(corpo).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)

s = HTTPServer(("127.0.0.1", 0), H)
print(s.server_address[1], flush=True)
s.serve_forever()
