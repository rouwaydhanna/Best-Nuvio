"""Runs tools/phone_alerts.py day after day against a pretend Trakt, TMDB and ntfy."""
import json
import os
import subprocess
import sys
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

ROOT = Path(__file__).resolve().parent.parent
USER, TOPIC, KEY = "some_body", "topic-abc123", "tmdbkey"
saved, movies, pushes, down = [], {}, [], {}   # what the pretend services know
shows, wanted, seen = {}, [], {}   # {id: [(season, episode, moment)]}, saved ids, {id: {(s, e)}}
clock = ""                         # the day of this run: episodes come out at noon


def entry(number):
    """One entry of the watchlist. Odd ones come without the "movie" around them."""
    if number < 0:
        return {"type": "show", "show": {"title": "A show", "ids": {"tmdb": 3}}}
    film = {"title": f"Movie {number}", "ids": {"tmdb": number, "slug": f"movie-{number}"}}
    return film if number % 2 else {"type": "movie", "movie": film}


def show(number):
    return {"title": f"Show {number}", "ids": {"trakt": number, "tmdb": number, "slug": f"show-{number}"}}


def episode(season, number, when):
    last = season == 9
    return {"season": season, "number": number, "title": f"Part {number}", "first_aired": when,
            "episode_type": "series_finale" if last else "standard"}


def weekly(season, *days):
    return [(season, n + 1, day + "T10:00:00.000Z") for n, day in enumerate(days)]


class Services(BaseHTTPRequestHandler):
    def reply(self, code, body, **headers):
        data = json.dumps(body).encode()
        self.send_response(code)
        for name, value in headers.items():
            self.send_header(name.replace("_", "-"), value)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        url = urlsplit(self.path)
        query = parse_qs(url.query)
        if url.path == f"/trakt/users/{USER}/watchlist/movies":
            if "trakt" in down:
                return self.reply(down["trakt"], {})
            assert self.headers["trakt-api-key"] and self.headers["User-Agent"]
            page = int(query["page"][0])
            size = 2   # small pages, so that every round reads several
            ids = saved[(page - 1) * size:page * size]
            return self.reply(200, [entry(i) for i in ids],
                X_Pagination_Page_Count=str(-(-len(saved) // size)))
        if url.path.startswith("/trakt/") and "shows" in down:
            return self.reply(down["shows"], {})
        if url.path == f"/trakt/users/{USER}/watchlist/shows":
            # The movies of the watchlist come along here.
            return self.reply(200, [entry(1), entry(2)] + [{"type": "show", "show": show(i)} for i in wanted])
        if url.path == f"/trakt/users/{USER}/watched/shows":
            assert query["extended"] == ["progress"]
            return self.reply(200, [{"show": show(i), "seasons": [
                {"number": s, "episodes": [{"number": e} for t, e in sorted(pairs) if t == s]
                    + [{"number": 99, "completed": False}]} for s in {s for s, _ in pairs}]}
                for i, pairs in seen.items()])
        if url.path.startswith("/trakt/shows/"):
            number, what, *rest = url.path.split("/")[3:]
            if number in down:
                return self.reply(down[number], {})
            episodes = shows.get(int(number), [])
            if what == "last_episode":
                out = [e for e in episodes if e[2][:10] <= clock]
                if not out:
                    self.send_response(204)
                    return self.end_headers()
                return self.reply(200, episode(*max(out)))
            found = [episode(*e) for e in episodes if e[0] == int(rest[0])]
            return self.reply(200, found) if found else self.reply(404, {})
        if url.path.startswith("/tmdb/tv/"):
            return self.reply(200, {"backdrop_path": "/show.jpg"})
        if url.path.startswith("/tmdb/movie/"):
            assert query["api_key"] == [KEY]
            movie = int(url.path.split("/")[-1])
            if movie in down:
                return self.reply(down[movie], {})
            return self.reply(200, movies[movie]) if movie in movies else self.reply(404, {})
        return self.reply(404, {})

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if "ntfy" in down:
            return self.reply(down["ntfy"], {})
        assert body["topic"] == TOPIC
        pushes.append(body)
        return self.reply(200, {})

    def log_message(self, *_):
        pass


def movie(number, digital=None, released="2026-11-01", on=None):
    """digital: {country: day}; on: {country: {kind: [service]}}"""
    movies[number] = {
        "title": f"Movie {number}", "release_date": released, "backdrop_path": f"/{number}.jpg",
        "release_dates": {"results": [
            {"iso_3166_1": country, "release_dates": [
                {"type": 3, "release_date": "2026-01-01T00:00:00.000Z"},
                {"type": 4, "release_date": day + "T00:00:00.000Z"}]}
            for country, day in (digital or {}).items()]},
        "watch/providers": {"results": {
            country: {kind: [{"provider_name": n} for n in names] for kind, names in kinds.items()}
            for country, kinds in (on or {}).items()}}}


server = ThreadingHTTPServer(("127.0.0.1", 0), Services)
threading.Thread(target=server.serve_forever, daemon=True).start()
base = f"http://127.0.0.1:{server.server_port}"
state = Path(tempfile.mkdtemp()) / "state.json"


def day(date, code=0, secret=f"{USER} {TOPIC}"):
    """One run on that day: the pushes it sent, as (title, message)."""
    global clock
    clock = date
    pushes.clear()
    run = subprocess.run(
        [sys.executable, str(ROOT / "tools/phone_alerts.py"), str(state)],
        capture_output=True, text=True, env={
            **os.environ, "PHONE_ALERTS": secret, "TMDB_API_KEY": KEY, "ALERTS_TODAY": date,
            "ALERTS_TRAKT": base + "/trakt", "ALERTS_TMDB": base + "/tmdb",
            "ALERTS_NTFY": base, "ALERTS_PAUSE": "0", "GITHUB_ACTIONS": ""})
    log = run.stdout + run.stderr
    assert run.returncode == code, log
    # The log is public.
    for private in (USER, TOPIC, KEY, "Movie ", "Show ", "Part ", "127.0.0.1"):
        assert private not in log, log
    return [(p["title"], p["message"]) for p in pushes]


def same(got, wanted):
    assert got == wanted, f"\n got    {got}\n wanted {wanted}"


# Nothing is set up: no alert, no failure. A secret of another shape: a failure.
same(day("2026-12-24", secret=""), [])
same(day("2026-12-24", code=1, secret=TOPIC), [])
assert not state.exists()

# First run: what is already out stays quiet, what comes out today is told.
movie(1, {"US": "2026-12-01"})
movie(2, {"US": "2027-01-22", "SE": "2027-02-05"})
movie(3, {"SE": "2026-12-24", "US": "2026-12-30"}, on={"SE": {"rent": ["Viaplay", "SF Anytime"]}})
movie(4)
movie(5, released="1994-05-01")
saved += [1, 2, 3, -1, 4, 5]
same(day("2026-12-24"), [
    ("Movie 3 is out", "Digital release today in Sweden. In Sweden it's on Viaplay and SF Anytime."),
    ("Movie alerts are on", "Watching 2 saved movies that aren't out yet. Next: Movie 2 (22 Jan 2027)."
                            " 1 of them have no digital date yet."),
    ("Show reminders are on", "Watching 0 shows, saved or started. You hear about a new season or episode "
                              "when you're up to date with the show.")])
same(day("2026-12-24"), [])

# Saved between two runs: told when it came out after the last one, quiet when before.
movie(6, {"US": "2026-12-25"})
movie(7, {"US": "2026-12-20"})
saved += [6, 7]
same(day("2026-12-25"), [("Movie 6 is out", "Digital release today in the US.")])
assert pushes[0]["click"] == "https://trakt.tv/movies/movie-6"
assert pushes[0]["attach"].endswith("/w780/6.jpg")

# No date, but a service has it now. A date that TMDB only learns afterwards.
movie(4, on={"US": {"flatrate": ["Netflix"], "ads": ["Netflix"]}})
same(day("2026-12-26"), [("Movie 4 is out", "Now online in the US on Netflix.")])
movie(8)
saved.append(8)
same(day("2026-12-27"), [])
movie(8, {"US": "2026-12-27"})
same(day("2026-12-29"), [("Movie 8 is out", "Digital release on 27 Dec in the US.")])

# Another country counts only without a date in Sweden or the US.
movie(9, {"KR": "2026-12-30", "US": "2027-03-01"})
movie(10, {"KR": "2026-12-30"})
saved += [9, 10]
same(day("2026-12-30"), [("Movie 10 is out", "Digital release today abroad (KR).")])

# The phone can't be reached: the alert comes with the next run, once.
same(day("2027-01-21"), [])
down["ntfy"] = 429
same(day("2027-01-22"), [])
down.clear()
same(day("2027-01-23"), [("Movie 2 is out", "Digital release on 22 Jan in the US.")])
same(day("2027-01-23"), [])

# TMDB fails for one movie: the others are told, and one saved that day is not lost.
movie(11, {"US": "2027-01-24"})
movie(12, {"US": "2027-01-24"})
saved += [11, 12]
down[12] = 500
same(day("2027-01-24"), [("Movie 11 is out", "Digital release today in the US.")])
down.clear()
same(day("2027-01-25"), [("Movie 12 is out", "Digital release on 24 Jan in the US.")])

# A movie that TMDB doesn't have, and one taken off the list and saved again.
saved.append(99)
saved.remove(1)
same(day("2027-01-26"), [])
saved.append(1)
same(day("2027-01-27"), [])

# Many on one day share one alert.
for n in range(20, 24):
    movie(n, {"US": "2027-01-28"})
    saved.append(n)
same(day("2027-01-28"), [("4 saved movies are out", "Movie 20\nMovie 21\nMovie 22\nMovie 23")])

# Trakt refuses for a week: told once, and again only after it has worked.
down.update(trakt=403, shows=403)
same(day("2027-01-29"), [])
same(day("2027-02-03"), [])
stopped = ("Phone alerts have stopped working", "The last check that worked was on 28 Jan. "
                                                "Ask Claude to look at the phone alerts.")
same(day("2027-02-04"), [stopped])
same(day("2027-02-05"), [])
down.clear()
same(day("2027-02-06"), [])
down.update(trakt=403, shows=403)
same(day("2027-02-13"), [(stopped[0], stopped[1].replace("28 Jan", "6 Feb"))])
down.clear()

# Neither works, nor the phone: one failed run, one email.
same(day("2027-02-14"), [])
down.update(trakt=500, shows=500, ntfy=500)
same(day("2027-02-21", code=1), [])
same(day("2027-02-22"), [])

# A state that can't be read is a new start.
down.clear()
state.write_bytes(b"\xff\x00not json")
same([title for title, _ in day("2027-02-23")], ["Movie alerts are on", "Show reminders are on"])

# --- Shows ---------------------------------------------------------------------
# One: saved, season 1 watched. Two: the same, but its finale wasn't watched. Three: saved, and
# it only begins. Four: a whole season on one day, after one watched whole. Nothing that is
# out already is told.
saved.clear()
s1 = weekly(1, "2026-01-01", "2026-01-08", "2026-01-15")
shows[1] = s1 + weekly(2, "2027-03-05", "2027-03-12", "2027-03-19", "2027-03-26")
shows[2] = list(shows[1])
shows[3] = weekly(1, "2027-03-05", "2027-03-12")
shows[4] = s1 + weekly(2, *["2027-03-05"] * 8)
wanted += [1, 3]
seen.update({1: {(1, 1), (1, 2), (1, 3)}, 2: {(1, 1), (1, 2)}, 4: {(1, 1), (1, 2), (1, 3)}})
same(day("2027-03-01"), [])
same(day("2027-03-04"), [])
same(sorted(day("2027-03-05")), [
    ("Show 1: season 2 is out", "The first episode is here."),
    ("Show 3: season 1 is out", "The first episode is here."),
    ("Show 4: season 2 is out", "8 episodes are out.")])
first = next(p for p in pushes if p["title"].startswith("Show 1"))
assert first["click"] == "https://trakt.tv/shows/show-1/seasons/2/episodes/1", first
assert first["attach"].endswith("/w780/show.jpg")
same(day("2027-03-05"), [])
# A week later: the first episode wasn't watched, so not a word, and none when it is afterwards.
same(day("2027-03-12"), [])
seen[1].add((2, 1))
same(day("2027-03-13"), [])
# Up to date again: the next one is told. Two on one day are one alert.
seen[1].add((2, 2))
same(day("2027-03-19"), [("Show 1: new episode", "Season 2, episode 3: Part 3.")])
seen[1].add((2, 3))
same(day("2027-03-25"), [])
shows[1].append((2, 5, "2027-03-26T10:00:00.000Z"))
down["ntfy"] = 429                       # and the phone gets it with the next run
same(day("2027-03-26"), [])
del down["ntfy"]
same(day("2027-03-27"), [("Show 1: 2 new episodes", "Season 2, episodes 4 to 5.")])
# Watched before the round came by: nothing to say.
shows[1].append((2, 6, "2027-04-02T10:00:00.000Z"))
seen[1] |= {(2, 4), (2, 5), (2, 6)}
same(day("2027-04-02"), [])
# The finale, and Trakt down for shows only: the movies don't wait for it.
shows[5] = weekly(9, "2027-03-28", "2027-04-04")
seen[5] = {(9, 1)}
down["shows"] = 500
movie(30, {"US": "2027-04-04"})
saved.append(30)
same(day("2027-04-04"), [("Movie 30 is out", "Digital release today in the US.")])
del down["shows"]
same(day("2027-04-05"), [("Show 5: new episode", "Season 9, episode 2: Part 2. It's the finale.")])
# Many on one day share one alert.
for n in range(10, 15):
    shows[n] = weekly(1, "2027-04-10")
    wanted.append(n)
same(day("2027-04-09"), [])
same(day("2027-04-10"), [("New episodes of 5 shows", "\n".join(f"Show {n}" for n in range(10, 15)))])
same(day("2027-04-11"), [])
print("phone alerts: ok")
