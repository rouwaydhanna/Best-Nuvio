#!/usr/bin/env python3
"""Offline Stremio addon for preview.sh --mock.

Serves the 40 titles whose art ships in deploy/app/art (backdrop NN.jpg,
poster/NN.jpg, logo/NN.png) as real catalog items with names, synopses,
ratings, episodes and streams, so Home, the title page and the Sources sheet
show what they show on the TV. The synopses and ratings are placeholders.

    python3 tools/preview/mock_addon.py PORT ART_DIR [FILM]

It is also a small TMDB, metahub and Trakt (preview.sh --tmdb: the app is told to
ask here instead of the real ones): the same 40 titles, six times over, as lists,
recommendations, details, services and a watch history.

With FILM (preview.sh --film) every source plays that file, after a short wait
like the one of a real source. Without it no source opens.
"""
import datetime, json, os, random, re, sys, time, zlib
from urllib.parse import parse_qs, unquote, urlsplit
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
# Fallout's first season by name, for the pages that show an episode large.
EPISODES = [l.split("|") for l in """The End|Lucy leaves the safety of Vault 33 to look for her father, and learns how little the vault taught her about the world above.
The Target|Lucy meets a scientist on the run and a bounty hunter who has been alive for two hundred years. Maximus gets his first mission.
The Head|Lucy carries what everybody is looking for across the wasteland, and something in the water wants it too.
The Ghouls|The Ghoul takes Lucy to an old supermarket to trade her for his medicine. She gets out alive, sets the others free and leaves him what he needs anyway. Back in Vault 33, Norm goes to see what happened in Vault 32 and finds that nobody there was killed by raiders.
The Past|Lucy and Maximus cross a broken bridge and decide to trust each other. Norm looks into where the overseers come from.
The Trap|Vault 4 is friendlier than it should be. Two hundred years earlier, Cooper starts to wonder what his wife does at work.
The Radio|Lucy hears a name on the radio, and Maximus has to say who he really is.
The Beginning|Everybody reaches the observatory, and Lucy hears what her father did.""".splitlines()]
# With MOCK_IN_CINEMAS, films that are not out digitally: days from today to the theaters and to
# the digital release. Not for every walk: "Hide bad sources" leaves such a film with no source.
NOT_OUT = {6: (-20, 45), 8: (-10, None)} if os.environ.get("MOCK_IN_CINEMAS") else {}
# With MOCK_PREMIERE this show came out today, two episodes at once and then one a week. TMDB
# still says the first is the next to air, and Trakt has it as watched.
PREMIERE = 0 if os.environ.get("MOCK_PREMIERE") else None
# With MOCK_AIRED three shows of the list have news today (tv/<id> and its season): a season
# out whole for somebody who watched the one before it, one for somebody who didn't, and the
# next episode for somebody up to date.
# With MOCK_LATE Trakt says nothing for that many seconds: a slow start.
LATE = time.time() + float(os.environ.get("MOCK_LATE") or 0)
AIRED = {21: (3, 1, 8), 27: (2, 1, 8), 15: (2, 2, 2)} if os.environ.get("MOCK_AIRED") else {}
CATALOGS = [("popular", "movie", "Popular"), ("popular", "series", "Popular"),
            ("new", "movie", "New releases"), ("top", "series", "Top rated")]


def title(j):
    """Title j of the 240: past the first 40 they are the same ones again, as sequels."""
    name, kind, year, genre = TITLES[j % 40]
    return (name if j < 40 else "%s: Part %d" % (name, j // 40 + 1)), kind, year, genre


def item(i, full=False):
    name, kind, year, genre = title(i)
    m = {"id": "tt99%05d" % i, "type": kind, "name": name,
         "poster": "%s/art/poster/%02d.jpg" % (BASE, i % 40),
         "background": "%s/art/%02d.jpg" % (BASE, i % 40),
         "logo": "%s/art/logo/%02d.png" % (BASE, i % 40),
         "releaseInfo": year, "imdbRating": "%.1f" % (6.2 + (i * 7 % 27) / 10),
         "genres": [genre], "runtime": "%d min" % (48 if kind == "series" else 97 + i),
         "description": SYN % name}
    if full:
        # A film of this year is still the entry from when it was announced: nobody in it.
        m["cast"] = [] if (kind, year) == ("movie", "2026") else ["First Actor", "Second Actor", "Third Actor"]
        m["director"] = ["Some Director"]
        if kind == "series":
            def still(s, e):
                f = "ep/%02d_%d_%02d.jpg" % (i, s, e)
                return f if os.path.isfile(os.path.join(ART, f)) else "%02d.jpg" % ((i + s * 8 + e) % 40)
            named = lambda s, e: EPISODES[e - 1] if (i, s) == (0, 1) else ("Episode %d" % e, SYN % ("episode %d" % e))
            m["videos"] = [{"id": "%s:%d:%d" % (m["id"], s, e), "season": s, "episode": e,
                            "title": named(s, e)[0], "name": named(s, e)[0], "overview": named(s, e)[1],
                            "released": "%d-0%d-1%dT00:00:00.000Z" % (int(year) + s - 1, s, e),
                            "thumbnail": "%s/art/%s" % (BASE, still(s, e))}
                           for s in (1, 2) for e in range(1, 9)]
            if i == PREMIERE:
                m["videos"] = m["videos"][:8]
                for e, v in enumerate(m["videos"]):
                    v["released"] = "%sT00:00:00.000Z" % (datetime.date.today() + datetime.timedelta(7 * max(0, e - 1)))
    return m


# As Torrentio writes them: what is cached, the file, the people, the languages in flags.
TORRENTS = [("TB+", "2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-FLUX", 412, 18.4, "\U0001f1ec\U0001f1e7"),
            ("TB+", "2160p.UHD.BluRay.REMUX.HDR10+.TrueHD.7.1.Atmos.HEVC-FraMeSToR", 88, 54.2, "\U0001f1ec\U0001f1e7 / \U0001f1ee\U0001f1f9"),
            ("TB+", "ITA.ENG.2160p.WEBRip.HDR10.DD5.1.x265-MeM", 31, 18.4, ""),
            ("TB+", "MULTi.2160p.WEB-DL.HDR.DDP5.1.x265-R3MiX[TGx]", 9, 8.3, "Multi Audio / \U0001f1ec\U0001f1e7 / \U0001f1eb\U0001f1f7 / \U0001f1e9\U0001f1ea / \U0001f1ea\U0001f1f8"),
            ("TB download", "2160p.BluRay.DTS-HD.MA.5.1.x265-SWTYBLZ", 640, 27.9, ""),
            ("TB+", "1080p.WEB.h264", 57, 2.7, ""), ("TB+", "720p.HDTV.x264-LOL", 4, 0.9, "")]


# What is on offer the day a film opens in cinemas: files that say one thing and play two
# minutes of another. The first gives nothing away, the other two are called readme.mkv.
FAKES = [("2160p.WEB-DL.DV.HDR.DDP5.1.Atmos.HEVC-FLUX", "", 18.4, 905), ("1080p.WEB.h264-SYNCOPY", "readme.mkv", 1.86, 48),
         ("1080p.WEB.h264-KOGi", "readme.mkv", 1.56, 27)]


# What "Dune: Part Three" had two weeks after it opened (2027-01-01), none of it the film. The
# second add-on gives the torrent's name as the file's, so the bait doesn't show there.
IN_CINEMAS = [("4k", "%s (2026) Official Teaser Trailer - Ultra HD [4K] ProRes", ".mov", 3, 9.73), ("1080p", "%s (2026) (1080P)", ".mkv", 765, 4.65),
              ("1080p", "%s (2026) 1080p HC DCPRip AAC5 1 [PT-BR Dub]", ".mkv", 423, 8.26), ("1080p", "%s (2026) (1080P) - V2", ".mkv", 283, 4.91),
              ("1080p", "%s.2026.1080p.WEB.h264-KOGi", "readme.mkv", 330, 1.35), ("1080p", "%s.2026.1080p.WEB.h264-FLUX", "readme.mkv", 105, 1.39),
              ("TeleCine", "%s.2026.Pm.TELECINE.1080p", ".mkv", 217, 7.2), ("CAM", "%s (2026) 1080p CAMRip DUBLADO PT-BR", ".mkv", 204, 4.19),
              ("CAM", "%s 2026 1080p CAM x264-DKS", ".mkv", 43, 7.65)]


def in_cinemas(n):
    out = []
    for k, (kind, t, f, seeds, gb) in enumerate(IN_CINEMAS):
        t = t % n
        for addon in ("Torrentio", "Comet"):
            out.append({"name": "%s\n%s" % (addon, kind), "title": "%s\n\U0001f464 %d \U0001f4be %.2f GB" % (t, seeds, gb),
                        "behaviorHints": {"filename": t if addon == "Comet" else t + f if f[0] == "." else f},
                        "url": "%s/%040x/%s.mkv" % (BASE, k + 1, "film" if FILM else "none")})
    return out


def fakes(i, n):
    return [{"name": "Mock\n" + f.split(".")[0], "behaviorHints": {"filename": name or "%s.%s.mkv" % (n, f)},
             "title": "%s.%s.%s%s\n\U0001f464 %d \U0001f4be %.2f GB" % (n, title(i)[2], f, "\nreadme/" + name if name else "", s, gb),
             "url": "%s/fake.mkv?%d" % (BASE, k)} for k, (f, name, gb, s) in enumerate(FAKES)]


# The two that look best lead to the add-on's half a minute of text instead of the film, as
# Torrentio does when the debrid service couldn't open a torrent or is still fetching it.
# MOCK_NOTICE=plain: the link itself is the clip, so nothing in its address says so.
NOTICES = [("2160p.WEB-DL.DV.HDR.DDP5.1.Atmos.H.265-FLUX", 19.6, 1267, "failed_opening_v3"), ("2160p.WEB-DL.DV.HDR.DDP5.1.H.265-NTb", 19.2, 480, "downloading_v3")]


# MOCK_NOTICE=adding: the first request for one of them adds the torrent to the account, which
# takes a moment, and whoever else asks meanwhile is told that it failed. early: that goes for
# the first one too, for two seconds. Both play after that (Harry Potter S1E1, 2026-12-25).
ADDED = {}


def leads_to(clip):
    how, now = os.environ["MOCK_NOTICE"], time.time()
    first = ADDED.setdefault(clip, now)
    if how == "adding" and first == now: time.sleep(1.2)
    return "film.mkv" if how == "adding" and (first == now or now - first > 1.2) or how == "early" and now - first > 2 else "videos/%s.mp4" % clip


def notices(i, n):
    plain = os.environ["MOCK_NOTICE"] == "plain"
    return [{"name": "[TB+] Torrentio\n4k DV", "behaviorHints": {"filename": "%s.%s.%s.mkv" % (n, title(i)[2], f)},
             "title": "%s.%s.%s\n\U0001f464 %d \U0001f4be %.2f GB \u2699\ufe0f 1337x" % (n, title(i)[2], f, s, gb),
             "url": "%s/%s/%s" % (BASE, "plain" if plain else "resolve", c)} for f, gb, s, c in NOTICES]


def streams(kind, ident):
    i = int(re.search(r"tt99(\d{5})", ident).group(1))
    n = re.sub(r"\W+", ".", title(i)[0])
    fake = fakes(i, n) if os.environ.get("MOCK_FAKES") else notices(i, n) if os.environ.get("MOCK_NOTICE") else []
    if os.environ.get("MOCK_WRONG"):   # the best one by its name: an English flag, and only a dub inside
        fake = [{"name": "Mock\n2160p", "url": BASE + "/wrong.mkv",
                 "title": "%s.%s.2160p.WEB-DL.DV.HDR.DDP5.1.Atmos.H.265-DUBS\n\U0001f464 900 \U0001f4be 24.00 GB\n\U0001f1ec\U0001f1e7" % (n, title(i)[2])}]
    if os.environ.get("MOCK_TORRENTS"):
        return fake + [{"name": "[%s] Torrentio\n%s" % (c, "4k" if "2160" in f else f[:5]), "behaviorHints": {"filename": "%s.%s.%s.mkv" % (n, title(i)[2], f)},
                 "title": "%s.%s.%s\n\U0001f464 %d \U0001f4be %.2f GB \u2699\ufe0f 1337x%s" % (n, title(i)[2], f, s, gb, "\n" + l if l else ""),
                 "url": "%s/%s.mkv?%d" % (BASE, "film" if FILM else "none", k)} for k, (c, f, s, gb, l) in enumerate(TORRENTS)]
    tags = [["2160p WEB-DL DV HDR DDP5.1 Atmos HEVC NF-FLUX", 18.4], ["2160p BluRay REMUX HDR10 TrueHD 7.1-FraMeSToR", 54.0],
            ["1080p WEB-DL DDP5.1 H.264-NTb", 5.2], ["720p WEB H.264", 1.6]][i % 5 % 2:]
    if i % 9 == 8:
        tags = []
        if title(i)[2] == "2026":
            return fake + in_cinemas(n)
    # What "Hide bad sources" keeps out of sight: a cinema recording of every film
    # of the year (some films have nothing else) and a file nobody shares any more.
    bad = [["1080p HDCAM x264", 3.1, 900]] if title(i)[2] == "2026" else []
    if tags:
        bad.append(["2160p WEB-DL HEVC", 21.0, 1])
    tags = [[t, gb, 40 + i] for t, gb in tags] + bad
    return fake + [{"name": "Mock\n" + t.split()[0], "title": "%s.%s\n\U0001f4be %.1f GB \U0001f464 %d" % (
             n, t.replace(" ", "."), gb, seeds), "url": "%s/%s.mkv" % (BASE, "film" if FILM else "none")} for t, gb, seeds in tags]


# --- TMDB, metahub, Trakt -----------------------------------------------------
GENRES = {"Sci-Fi": (878, 10765, "Science Fiction"), "Horror": (27, 9648, "Horror"), "Drama": (18, 18, "Drama"),
          "Action": (28, 10759, "Action"), "Comedy": (35, 35, "Comedy"), "Thriller": (53, 80, "Thriller"),
          "Mystery": (9648, 9648, "Mystery"), "Fantasy": (14, 10765, "Fantasy"), "Romance": (10749, 18, "Romance")}
SERVICES = [(8, "Netflix", "b81d24"), (1899, "Max", "0a2ed8"), (337, "Disney+", "0c2a6b"), (350, "Apple TV+", "101010"),
            (9, "Prime Video", "00a8e1"), (531, "Paramount+", "0064ff")]
# Nobody's names: the pictures that go with them are art/elenco/00_0.jpg to 00_5.jpg.
CAST = ["Adam Vale", "Iris Holm", "Theo Marsh", "Bo Lindqvist", "Clara Finch", "June Okada"]
LINE = ["The end of the world was only the beginning.", "Every secret has a price.", "", "Trust no one. Not even yourself.",
        "Some doors should stay closed."]


def t_item(j):
    name, kind, year, genre = title(j)
    tv, n = kind == "series", j % 40
    return {"id": 1000 + j, "media_type": "tv" if tv else "movie", "name" if tv else "title": name, "overview": SYN % name,
            "poster_path": "/poster-%02d.jpg" % n, "backdrop_path": "/bg-%02d.jpg" % n,
            "first_air_date" if tv else "release_date": "%s-0%d-1%d" % (year, j % 9 + 1, j % 9), "genre_ids": [GENRES[genre][tv]],
            "original_language": "en", "vote_average": 6.1 + j * 7 % 30 / 10}


def people(j): return [{"id": 500 + (j + k) % 6, "name": CAST[(j + k) % 6], "character": "Someone", "profile_path": "/face-%d.jpg" % ((j + k) % 6)} for k in range(5)]
def png(rgb):    # stored, not compressed: the app takes under 512 bytes for an error page
    raw = b"".join(b"\0" + bytes.fromhex(rgb) * 32 for _ in range(32))
    def chunk(t, b): return len(b).to_bytes(4, "big") + t + b + zlib.crc32(t + b).to_bytes(4, "big")
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", bytes([0, 0, 0, 32, 0, 0, 0, 32, 8, 2, 0, 0, 0])) + \
        chunk(b"IDAT", zlib.compress(raw, 0)) + chunk(b"IEND", b"")


STILL = (480, 270)   # size of deploy/app/art/ep/*.jpg
def clock(s): return "%02d:%02d:%02d" % (s // 3600, s // 60 % 60, s % 60)


def more_like(j, tv):
    r = [i for i in range(80) if (title(i)[1] == "series") == tv and i != j]
    random.Random(j).shuffle(r)
    return {"results": [t_item(i) for i in r[:20]]}


def saga():
    """Frequency and its two sequels, in no order: the last one is years away."""
    part = [dict(t_item(5 + 40 * k), release_date=d, video=False) for k, d in ((2, "2031-05-16"), (0, "2000-04-28"), (1, "2003-06-06"))]
    return {"id": 9005, "name": "Frequency Collection", "parts": part}


def tmdb(path, q):
    """The answer to /3/<path>, or None."""
    at = path.strip("/").split("/")
    tv, page = at[1:2] == ["tv"], int(q.get("page", ["1"])[0])
    every = [j for j in range(240) if (title(j)[1] == "series") == tv]
    if at[0] in ("discover", "trending"):
        if at[1] == "all": every = list(range(40))
        want = q.get("with_genres", [""])[0]
        if want: every = [j for j in every if str(t_item(j)["genre_ids"][0]) == want]
        serv = q.get("with_watch_providers", [""])[0].split("|")
        if serv != [""]: every = [j for j in every if str(SERVICES[j % 6][0]) in serv]
        key = json.dumps({k: v for k, v in q.items() if k != "page"}, sort_keys=True)
        random.Random(zlib.crc32((at[0] + key).encode())).shuffle(every)
        every.sort(key=lambda j: j // 40)
        return {"page": page, "results": [t_item(j) for j in every[page * 20 - 20:page * 20]], "total_pages": 9}
    if at[0] == "find":
        j = int(at[1][4:]) if re.match(r"tt99\d{5}$", at[1]) else 240
        if j >= 240: return None
        return {"movie_results": [], "tv_results": [], ("tv" if title(j)[1] == "series" else "movie") + "_results": [t_item(j)]}
    if at in (["search", "movie"], ["search", "tv"]):   # a program on live TV, by its title
        some = q.get("query", [""])[0].lower(); every = [j for j in range(240) if (title(j)[1] == "series") == (at[1] == "tv") and some in title(j)[0].lower()]
        return {"page": 1, "results": [t_item(j) for j in every[:20]]}
    if at == ["search", "person"]:   # the last of them directs; two more that nobody knows
        some = q.get("query", [""])[0].lower()
        return {"page": 1, "results": [
            {"known_for": [dict(t_item((n * 5 + k * 3) % 40), vote_count=(9000 if n < 6 else 20) - k * 100) for k in range(3)], "id": 500 + n, "name": name,
             "known_for_department": "Directing" if n == 5 else "Acting", "profile_path": "/face-%d.jpg" % n if n < 5 else None, "popularity": 9 - n}
            for n, name in enumerate(CAST + ["Adam Nobody", "Theo Nobody"]) if some in name.lower()]}
    if at[0] == "person":
        n = int(at[1]) - 500
        if not 0 <= n < 6: return None
        # Fifteen of the films and shows, the best known first; the third has no poster.
        cr = [dict(t_item((n * 5 + k * 3) % 40), character="Somebody Else", vote_count=9000 - k * 100) for k in range(15)]
        cr[2]["poster_path"] = None
        for k, c in enumerate(cr):
            c.update(credit_id="%04x%020x" % (n, c["id"]), order=k)
            if c["media_type"] == "tv": c["episode_count"] = 1 if k % 2 else 12
        crew = [dict(c, job="Director", vote_count=9000 + k) for k, c in enumerate(cr[3:12:4])] if n == 5 else []
        if at[2:] == ["images"]: return {"id": 500 + n, "profiles": [{"file_path": "/%sface-%d.jpg" % (k, n)} for k in ("", "another-", "third-")]}
        if at[2:] == ["combined_credits"]: return {"id": 500 + n, "cast": cr, "crew": crew}
        return {"id": 500 + n, "name": CAST[n], "known_for_department": "Acting", "biography": "", "combined_credits": {"cast": cr}}
    if at[0] == "credit":        # a guest of S1E7, or one of the show in its first season
        j = int(at[1][4:], 16) - 1000
        return {"id": at[1], "media": {"id": 1000 + j, "episodes": [{"season_number": 1, "episode_number": 7}] if j % 2 else [],
                "seasons": [] if j % 2 else [{"season_number": 1, "episode_count": 8}]}}
    if at[0] == "watch":
        return {"results": [{"provider_id": i, "provider_name": n, "logo_path": "/logo-%s.png" % c, "display_priority": k}
                            for k, (i, n, c) in enumerate(SERVICES)]}
    if at[:2] == ["collection", "9005"]: return saga()
    if at[0] not in ("movie", "tv") or not at[1:2] or not at[1].isdigit(): return None
    tv, j = at[0] == "tv", int(at[1]) - 1000
    if not 0 <= j < 240: return None
    if at[2:] == ["external_ids"]: return {"imdb_id": "tt99%05d" % j}
    if at[2:] == ["recommendations"]: return more_like(j, tv)
    if at[2:] in (["credits"], ["aggregate_credits"]): return {"id": 1000 + j, "cast": people(j)}
    if len(at) == 7 and at[6] == "credits":          # tv/<id>/season/<s>/episode/<e>/credits
        return {"id": 1, "cast": people(j), "crew": [{"job": "Writer", "name": "Somebody Else"}, {"job": "Director", "name": CAST[(j + 2) % 6]}],
                "guest_stars": [dict(p, id=600 + k, character=("The Stranger at the Door", "Second Neighbour", "Waiter")[k])
                                for k, p in enumerate(reversed(people(j + 1)[:3]))]}
    if len(at) == 7 and at[6] == "images": return {"id": 1, "stills": [{"file_path": "/bg-%d.jpg" % (j + k)} for k in range(7)]}
    if len(at) == 4 and at[2] == "season" and tv:    # how long each episode runs; the last one's isn't known yet
        if j in AIRED and int(at[3]) == AIRED[j][0]:
            return {"season_number": int(at[3]), "episodes": [{"episode_number": e, "name": "Episode %d" % e,
                    "air_date": str(datetime.date.today() - datetime.timedelta(7 * (e < AIRED[j][1])))} for e in range(1, AIRED[j][2] + 1)]}
        return {"season_number": int(at[3]), "episodes": [{"episode_number": e, "crew": [], "guest_stars": [], "vote_average": 0,
                "runtime": None if e == 8 else (59, 47, 125, 52, 38, 61, 44)[e - 1]} for e in range(1, 9)]}
    if at[2:]: return None
    s, rate = [SERVICES[j % 6], SERVICES[(j * 5 + 2) % 6]], ["PG-13", "R", "TV-MA", "PG"][j % 4]
    d = dict(t_item(j), tagline=LINE[j % 5], genres=[{"id": 1, "name": GENRES[title(j)[3]][2]}] + [{"id": 2, "name": "Drama"}] * (title(j)[3] != "Drama"),
             credits={"cast": people(j), "crew": [{"job": "Director", "name": CAST[(j + 5) % 6]}, {"job": "Original Music Composer", "name": "Ramin Djawadi"}]},
             created_by=[{"id": 1, "name": CAST[(j + 4) % 6]}])
    if "recommendations" in q.get("append_to_response", [""])[0]: d["recommendations"] = more_like(j, tv)
    if at[0] == "movie" and title(j)[2] == "2026": d["overview"] = "What the film is about, now that it is out. " + d["overview"]
    d["watch/providers"] = {"results": {"US": {"link": "x", "flatrate": [
        {"provider_id": i, "provider_name": n, "logo_path": "/logo-%s.png" % c} for i, n, c in s]}}}
    if j in (5, 45, 85): d["belongs_to_collection"] = {"id": 9005, "name": "Frequency Collection"}
    if tv: d.update(number_of_seasons=j % 5 + 1, content_ratings={"results": [{"iso_3166_1": "US", "rating": rate}]})
    else: d.update(runtime=92 + j % 60, release_dates={"results": [{"iso_3166_1": "US", "release_dates": [{"certification": rate}]}]})
    if tv and j == PREMIERE: d.update(status="Returning Series", next_episode_to_air={"season_number": 1, "episode_number": 1, "name": "One", "air_date": str(datetime.date.today())})
    if tv and j in AIRED:
        season, _, last = AIRED[j]
        d.update(status="Returning Series", next_episode_to_air=None, number_of_seasons=season,
                 seasons=[{"season_number": n, "episode_count": 8} for n in range(1, season + 1)],
                 last_episode_to_air={"season_number": season, "episode_number": last, "name": "The last one", "air_date": str(datetime.date.today())})
    if at[0] == "movie" and j in NOT_OUT:      # in theaters, and with or without a digital day
        cinema, digital = (n and str(datetime.date.today() + datetime.timedelta(n)) for n in NOT_OUT[j])
        d.update(release_date=cinema, release_dates={"results": [{"iso_3166_1": "US", "release_dates": [
            {"certification": rate, "type": t, "release_date": day + "T00:00:00.000Z"} for t, day in ((3, cinema), (4, digital)) if day]}]})
        d["watch/providers"] = {"results": {}}
    return d


def history():
    out = []
    for j in (0, 13, 21, 2, 9):
        t = {"title": title(j)[0], "year": int(title(j)[2]), "ids": {"trakt": j, "tmdb": 1000 + j, "imdb": "tt99%05d" % j}}
        if j % 2: t.update(overview="From Trakt. " + SYN % title(j)[0], runtime=90 + j, genres=["science-fiction", "drama"])   # the others only by their id
        w = {"id": j, "watched_at": "%sT20:00:00.000Z" % (datetime.date.today() - datetime.timedelta(1 + 2 * len(out))), "action": "watch"}
        if title(j)[1] == "series": w.update(type="episode", show=t, episode={"season": 1, "number": 2, "title": "Two", "ids": {}})
        else: w.update(type="movie", movie=t)
        out.append(w)
    return out


# What Trakt says has been watched, with MOCK_SEEN: films, and episodes of shows (all 16 of
# the first two, some of the others).
SEEN_FILMS, SEEN_SHOWS = (9, 12, 2, 28, 36), {21: 16, 39: 16, 27: 5, 33: 3, 15: 9}
if PREMIERE is not None: SEEN_SHOWS[PREMIERE] = 1
# With MOCK_AGAIN the first of them, seen in full, is being watched again: its third episode an
# hour ago, everything else three months ago.
AGAIN = 21 if os.environ.get("MOCK_AGAIN") else None
# LG's Developer Mode: MOCK_DEVMODE is the hours left, "over" for no session at all, and with
# ",stuck" behind the hours it can't be extended.
DEVMODE = os.environ.get("MOCK_DEVMODE") or "1000"
def devmode(p):
    global DEVMODE
    if DEVMODE == "over": return {"result": "fail", "errorCode": "ERR_005", "errorMsg": "Check user session"}
    if "Reset" in p:
        if "stuck" in DEVMODE: return {"result": "fail", "errorCode": "ERR_001", "errorMsg": "busy"}
        DEVMODE = "999"
        return {"result": "success", "errorCode": "200", "errorMsg": "GNL"}
    return {"result": "success", "errorCode": "200", "errorMsg": "%d:59:59" % int(DEVMODE.split(",")[0])}
def ago(j, e):
    t = datetime.datetime.now(datetime.timezone.utc) - (datetime.timedelta(hours=1) if j == AGAIN and e == 3 else datetime.timedelta(days=90))
    return t.strftime("%Y-%m-%dT%H:%M:%S.000Z")
def progress(j):
    n = SEEN_SHOWS[j]
    ep = lambda s, e: {"number": e, "completed": (s - 1) * 8 + e <= n, "last_watched_at": ago(j, (s - 1) * 8 + e) if (s - 1) * 8 + e <= n else None}
    return {"aired": 16, "completed": n, "last_watched_at": ago(j, 3), "seasons": [{"number": s, "aired": 8, "completed": 8, "episodes": [ep(s, e) for e in range(1, 9)]} for s in (1, 2)],
            "next_episode": None if n == 16 else {"season": n // 8 + 1, "number": n % 8 + 1, "title": "From Trakt"}}
def seen(path):
    ids = lambda j: {"title": title(j)[0], "ids": {"trakt": j, "tmdb": 1000 + j, "imdb": "tt99%05d" % j}}
    if path == "last_activities": return {k: {"watched_at": "2026-12-01T00:00:00.000Z"} for k in ("movies", "episodes")}
    if path == "watched/movies": return [{"plays": 1, "movie": ids(j)} for j in SEEN_FILMS]
    if path == "watched/shows":
        return [{"plays": n + (j == AGAIN), "last_watched_at": ago(j, 3), "show": dict(ids(j), aired_episodes=16), "seasons": [{"number": s, "episodes": [
                {"number": e, "plays": 1, "completed": True} for e in range(1, 9) if (s - 1) * 8 + e <= n]} for s in (1, 2)]} for j, n in SEEN_SHOWS.items()]


# The Trakt watchlist, with MOCK_SAVED: a file with the numbers of its titles, which a walk
# changes while the app is open (somebody saves on the phone).
def watchlist(path):
    f = os.environ["MOCK_SAVED"]
    if path == "last_activities":
        return {"movies": {"watched_at": "2026-12-01T00:00:00.000Z"}, "episodes": {"watched_at": "2026-12-01T00:00:00.000Z"},
                "watchlist": {"updated_at": "%d" % os.stat(f).st_mtime_ns}}
    kind = {"watchlist/movies": "movie", "watchlist/shows": "series"}.get(path)
    if not kind: return None
    return [{"listed_at": "2026-12-%02dT10:00:00.000Z" % (1 + k), "type": "x", ("movie" if kind == "movie" else "show"): {
             "title": title(j)[0], "ids": {"trakt": j, "tmdb": 1000 + j, "imdb": "tt99%05d" % j}}}
            for k, j in enumerate(map(int, open(f).read().split())) if title(j)[1] == kind]


# The ratings on Trakt, with MOCK_RATED: a file with "5=8 21=9" (number of the title = what it
# is rated), which the app's own ratings change. With "down" in it Trakt takes none.
def rated():
    return {int(k): int(v) for k, v in (x.split("=") for x in open(os.environ["MOCK_RATED"]).read().split() if x != "down")}
def ratings(path):
    if path == "last_activities":
        when = "%d" % os.stat(os.environ["MOCK_RATED"]).st_mtime_ns
        d = seen(path)
        for k in ("movies", "shows"): d.setdefault(k, {})["rated_at"] = when
        return d
    kind = {"ratings/movies": "movie", "ratings/shows": "series"}.get(path)
    if not kind: return None
    what = "movie" if kind == "movie" else "show"
    return [{"rated_at": "2026-12-01T10:00:00.000Z", "rating": v, "type": what, what: {
             "title": title(j)[0], "ids": {"trakt": j, "tmdb": 1000 + j, "imdb": "tt99%05d" % j}}}
            for j, v in rated().items() if title(j)[1] == kind]
def rate(path, body):
    f = os.environ["MOCK_RATED"]
    if "down" in open(f).read(): return None
    now = rated()
    for t in body.get("movies", []) + body.get("shows", []):
        j = int(t["ids"]["imdb"][4:]) if "imdb" in t["ids"] else t["ids"]["tmdb"] - 1000
        if path.endswith("/remove"): now.pop(j, None)
        else: now[j] = t["rating"]
    open(f, "w").write(" ".join("%d=%d" % x for x in now.items()))
    return {"added": {"movies": 1}, "not_found": {"movies": [], "shows": []}}


# The shows given up on, with MOCK_DROPPED: a file with their numbers, which the app and the
# walk change. With "down" in it Trakt takes none.
def dropped(path, body=None):
    f = os.environ["MOCK_DROPPED"]
    now = open(f).read().split()
    if body is None:
        return [{"hidden_at": "2026-12-01T10:00:00.000Z", "type": "show", "show": {
                 "title": title(int(j))[0], "ids": {"trakt": int(j), "tmdb": 1000 + int(j), "imdb": "tt99%05d" % int(j)}}} for j in now if j != "down"]
    if "down" in now: return None
    for t in body["shows"]:
        j = str(int(t["ids"]["imdb"][4:]) if "imdb" in t["ids"] else t["ids"]["tmdb"] - 1000)
        now = [x for x in now if x != j] + ([] if path.endswith("/remove") else [j])
    open(f, "w").write(" ".join(now))
    return {"added": {"shows": 1}, "not_found": {"shows": []}}


# Every season of a show with its episodes' ratings, with MOCK_GRAPH: how many episodes each
# season has ("13+13+13"). The first three are Daredevil's, the rest go up and down through every
# color; the last season's last two episodes have no rating yet.
DAREDEVIL = (84,89,82,86,87,89,85,89,91,84,87,86,93), (88,86,94,94,81,84,85,90,94,90,86,88,91), (82,84,84,95,88,95,87,90,91,86,91,93,96)
def graph(show):
    sizes = [int(x) for x in os.environ["MOCK_GRAPH"].split("+")]
    def rating(s, e):
        if len(sizes) > 1 and s == len(sizes) and e > sizes[-1] - 2 and s > 3: return 0
        return (DAREDEVIL[s - 1][e - 1] if s <= 3 and e <= 13 else 42 + (s * 17 + e * 5) % 57) / 10
    return [{"number": s, "episodes": [{"number": e, "title": "Episode %d" % e, "rating": rating(s, e)} for e in range(1, n + 1)]}
            for s, n in enumerate(sizes, 1)]


LIVE = [("us", "United States", 1184), ("se", "Sweden", 96), ("no", "Norway", 73), ("dk", "Denmark", 98), ("fi", "Finland", 21), ("uk", "United Kingdom", 231),
        ("de", "Germany", 262), ("es", "Spain", 301), ("it", "Italy", 338), ("fr", "France", 204), ("pl", "Poland", 109), ("nl", "Netherlands", 88),
        ("pt", "Portugal", 64), ("br", "Brazil", 210), ("jp", "Japan", 77), ("in", "India", 412), ("is", "Iceland", 9), ("at", "Austria", 55)]

# For live/mixed.m3u: the ordinary ones are made up, the one-show ones have to be names of src/live_once_tab.h.
MIXED = [("SE| " + k, "SE: " + n) for k, ns in (
    ("ALLMÄNT", "Kanal Ett,Kanal Två,Norrsken TV,Västkusten,Skärgård"), ("NYHETER", "Nyhetskanalen,Morgonrapporten"), ("SPORT", "Arena 1,Arena 2,Vinterstudion"),
    ("FILM", "Filmklubben,Matinébion"), ("KIDS", "Lilla Kanalen,Bullerplanet"), ("MUSIK", "Spellistan"), ("SERIER", "Frasier,MacGyver,South Park,Star Trek,Storage Wars,Top Gear")) for n in ns.split(",")] + \
  [("UK| " + k, "UK: " + n) for k, ns in (("ENTERTAINMENT", "North Channel,Harbour TV,Two Rivers"), ("NEWS", "Round The Clock"), ("KIDS", "Tiny Treehouse"), ("SERIES", "Doctor Who Classic,Baywatch")) for n in ns.split(",")]


class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    # With everything through NordVPN (walk.py, nord:all) whoever comes by another way is written down.
    def parse_request(self):
        ok = super().parse_request()
        if ok and os.environ.get("MOCK_STRAIGHT") and not self.headers.get("X-From"): open(os.environ["MOCK_STRAIGHT"], "a").write(self.path + "\n")
        return ok

    # Where a film was stopped goes to Trakt; nobody outside is asked (net.c, fakeNet).
    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        if self.path.startswith("/trakt/sync/ratings") and os.environ.get("MOCK_RATED"):
            r = rate(self.path, json.loads(body))
            return self.out(json.dumps(r).encode(), "application/json") if r else self.send_error(503)
        if self.path.startswith("/trakt/users/hidden/dropped") and os.environ.get("MOCK_DROPPED"):
            r = dropped(self.path, json.loads(body))
            return self.out(json.dumps(r).encode(), "application/json") if r else self.send_error(503)
        self.out(b"{}", "application/json") if self.path.startswith("/trakt/scrobble/") else self.send_error(404)

    def channels(self, p, q):
        """Live TV: lists to add (one country, the world, one that takes its time, a page that is no list) and a login, anna / secret1."""
        what, me = p.rsplit("/", 1)[1].split(".")[0], "http://%s/live/channel.m3u8" % self.headers.get("Host", "")
        if p == "/player_api.php":
            if q.get("username") != ["anna"] or q.get("password") != ["secret1"]: return self.out(b'{"user_info":{"auth":0}}', "application/json")
            if q.get("action") == ["get_live_categories"]: r = [{"category_id": "1", "category_name": "SE| SPORT"}, {"category_id": "2", "category_name": "Music"}]
            else: r = [{"num": i, "name": "Channel %d" % i, "stream_id": i, "category_id": str(1 + i % 2)} for i in range(1, 41)]
            return self.out(json.dumps(r).encode(), "application/json")
        if what == "page": return self.out(b"<html><body>Nothing to watch here</body></html>", "text/html")
        if what == "mixed":     # kinds in the groups, and channels that run one show all day
            lines = ["#EXTM3U"]
            for i, (group, name) in enumerate(MIXED): lines += ['#EXTINF:-1 group-title="%s",%s' % (group, name), me + "?m%d" % i]
            return self.out("\n".join(lines).encode(), "audio/x-mpegurl")
        if what not in ("se", "world", "slow"): return self.send_error(404)
        lines = ["#EXTM3U"]
        for code, country, n in LIVE[1:2] if what == "se" else LIVE:
            for i in range(n):
                for quality in ("HD", "SD") if i % 4 == 0 else ("HD",):
                    lines += ['#EXTINF:-1 tvg-id="Ch%d.%s" group-title="%s",%s %d %s' % (i, code, country, country, i + 1, quality), me + "?%s%d%s" % (code, i, quality)]
        data = "\n".join(lines).encode()
        if what != "slow": return self.out(data, "audio/x-mpegurl")
        self.send_response(200); self.send_header("Content-Length", str(len(data))); self.end_headers()
        for i in range(0, len(data), len(data) // 40 + 1): self.wfile.write(data[i:i + len(data) // 40 + 1]); self.wfile.flush(); time.sleep(0.1)

    def do_GET(self):
        p = self.path.split("?")[0]
        if p.startswith("/art/") and ".." not in p:
            f = os.path.join(ART, p[5:])
            if not os.path.isfile(f): return self.send_error(404)
            data = open(f, "rb").read()
            return self.out(data, "image/png" if f.endswith("png") else "image/jpeg")
        if p.startswith("/3/"):
            r = tmdb(p[3:], parse_qs(urlsplit(self.path).query))
            return self.out(json.dumps(r).encode(), "application/json") if r else self.send_error(404)
        if p.startswith("/live/") or p == "/player_api.php": return self.channels(p, parse_qs(urlsplit(self.path).query))
        while p.startswith("/trakt/") and time.time() < LATE: time.sleep(0.1)
        if p.startswith("/devmode/"): return self.out(json.dumps(devmode(p)).encode(), "application/json")
        if p == "/trakt/users/hidden/dropped" and os.environ.get("MOCK_DROPPED"): return self.out(json.dumps(dropped(p)).encode(), "application/json")
        if p.startswith("/trakt/sync/") and os.environ.get("MOCK_RATED") and ratings(p[12:]) is not None:
            return self.out(json.dumps(ratings(p[12:])).encode(), "application/json")
        if p.startswith("/trakt/sync/") and os.environ.get("MOCK_SEEN") and seen(p[12:]) is not None:
            r = seen(p[12:])
            if p.endswith("/last_activities") and os.environ.get("MOCK_DROPPED"):
                r["shows"] = {"dropped_at": "%d" % os.stat(os.environ["MOCK_DROPPED"]).st_mtime_ns}
            return self.out(json.dumps(r).encode(), "application/json")
        if p.startswith("/trakt/sync/") and os.environ.get("MOCK_SAVED") and watchlist(p[12:]) is not None:
            return self.out(json.dumps(watchlist(p[12:])).encode(), "application/json")
        m = re.match(r"/trakt/shows/(tt\d+)/seasons$", p)
        if m and os.environ.get("MOCK_GRAPH"): return self.out(json.dumps(graph(m[1])).encode(), "application/json")
        m = re.match(r"/trakt/shows/(\d+)/progress/watched$", p)
        if m and (AGAIN or AIRED) and int(m[1]) in SEEN_SHOWS: return self.out(json.dumps(progress(int(m[1]))).encode(), "application/json")
        if p.startswith("/trakt/"): return self.out(json.dumps(history() if p == "/trakt/sync/history" else []).encode(), "application/json")
        if p.startswith("/seekr/") or p.startswith("/introdb/"): return self.scenes(p, parse_qs(urlsplit(self.path).query))
        m = re.match(r"/t/p/\w+/(?:\w+-)?face-(\d)\.jpg$", p)
        if m: return self.out(open(ART + "/elenco/00_%s.jpg" % m[1], "rb").read(), "image/jpeg")
        m = re.match(r"/t/p/\w+/(poster|bg|logo)-(\w+)\.\w+$|/metahub/(poster|background|logo)/\w+/tt99(\d{5})/img$", p)
        if m and m[1] == "logo": return self.out(png(m[2]), "image/png")
        if m:
            what, n = m[1] or m[3], int(m[2] or m[4]) % 40
            f = {"poster": "/poster/%02d.jpg", "logo": "/logo/%02d.png"}.get(what, "/%02d.jpg") % n
            return self.out(open(ART + f, "rb").read(), "image/png" if what == "logo" else "image/jpeg")
        parts = p.strip("/").removesuffix(".json").split("/")
        n = range(len(TITLES))
        if parts[0] == "manifest":
            r = {"id": "mock.preview", "version": "1.0.0", "name": "Mock", "types": ["movie", "series"],
                 "resources": ["catalog", "meta", "stream"], "idPrefixes": ["tt"],
                 "catalogs": [{"id": c, "type": t, "name": l} for c, t, l in CATALOGS] +
                             [{"id": "find", "type": t, "name": "Search",
                               "extra": [{"name": "search", "isRequired": True}]} for t in ("movie", "series")]}
        elif parts[0] == "film.mkv" and FILM: return self.film(FILM)
        elif parts[0] == "fake.mkv" and FILM: return self.film(os.environ["MOCK_FAKES"])
        elif parts[0] == "resolve":
            to = leads_to(parts[1])
            self.send_response(302)
            self.send_header("Location", "%s/%s" % (BASE, to))
            self.send_header("Content-Length", "0")
            return self.end_headers()
        elif parts[0] in ("videos", "plain") and FILM: return self.film(os.environ["MOCK_CLIP"])
        elif parts[0] == "wrong.mkv" and FILM: return self.film(os.environ["MOCK_WRONG"])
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

    def scenes(self, p, q):
        """Seekr's thumbnails, cut out of the bundled episode stills, and one intro and credits.
        From 17:00 to 28:00 they show two of the cast, one until 22:30 and then
        the other somewhere else, for src/scene_cast.c."""
        n = int(q.get("episode", ["1"])[0])
        if p.startswith("/introdb/"):
            r = {"intro": [{"start_ms": 150000, "end_ms": 210000}], "credits": [{"start_ms": 2760000, "end_ms": None}]}
        elif p == "/seekr/sprites": r = {"vtt_url": "https://sprites.seekr.tv/%d.vtt" % n, "scale": 1.0}
        elif p.endswith(".vtt"):
            import random
            some, vtt, t = random.Random(int(p.split("/")[-1][:-4])), "WEBVTT\n\n", 0
            while t < 2880:
                still, z = some.randint(1, 8), some.choice((1.0, 1.4, 1.9))
                for _ in range(some.randint(3, 8)):
                    w, h = int(STILL[0] / z / 1.4), int(STILL[1] / z / 1.4)
                    if 1020 <= t < 1680:
                        vtt += "%s.000 --> %s.000\nhttps://sprites.seekr.tv/face-%d.jpg#xywh=%d,20,200,200\n\n" % (clock(t), clock(t + 10), 1 if t < 1350 else 2, t // 10 % 3 * 6)
                        t += 10
                        continue
                    vtt += "%s.000 --> %s.000\nhttps://sprites.seekr.tv/%d.jpg#xywh=%d,%d,%d,%d\n\n" % (
                        clock(t), clock(t + 10), still, some.randint(0, STILL[0] - w), some.randint(0, STILL[1] - h), w, h)
                    t += 10
            return self.out(vtt.encode(), "text/vtt")
        elif "face-" in p: return self.out(open(ART + "/elenco/00_%s.jpg" % p[-5], "rb").read(), "image/jpeg")
        else: return self.out(open(ART + "/ep/00_1_%02d.jpg" % int(p.split("/")[-1][:-4]), "rb").read(), "image/jpeg")
        self.out(json.dumps(r).encode(), "application/json")

    def film(self, path):
        size, m = os.path.getsize(path), re.match(r"bytes=(\d+)-(\d*)", self.headers.get("Range", ""))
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
            with open(path, "rb") as f:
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
