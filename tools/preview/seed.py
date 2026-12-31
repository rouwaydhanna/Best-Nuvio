#!/usr/bin/env python3
"""Fills a data folder with a lived-in profile for preview.sh --mock.

    python3 tools/preview/seed.py DIR
    bash tools/preview/preview.sh --mock --dados DIR "Right,Return"

Half-watched titles, finished ones, a saved list and air dates around today, all
over the titles of mock_addon.py: what Tonight and Yours need to have
something to show. Written only where there is no file yet.
NV_SEED_AWAY=21: everything was watched that many days earlier (the walks' option away).
NV_SEED_EARLY=1: the last film saved is one still in cinemas, with no real source (option early).
NV_SEED_UNDATED=1: one show on the schedule is coming back and nobody knows when (option undated).
NV_SEED_COMING=few or none: a show in 3 days, a film at home in 10 and a show in 40, or nothing (option coming:few).
"""
import datetime, json, os, re, sys, time

DIR = sys.argv[1]
os.makedirs(DIR, exist_ok=True)
HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.join(os.path.dirname(os.path.dirname(HERE)), "deploy", "app", "art")
src = open(os.path.join(HERE, "mock_addon.py")).read()
TITLES = [l.split("|") for l in re.search(r'TITLES = .*?"""(.*?)"""', src, re.S).group(1).splitlines()]
INDEX = {t[0]: i for i, t in enumerate(TITLES)}
NOW = int(time.time())
TODAY = datetime.date.today()
AWAY = 24 * int(os.environ.get("NV_SEED_AWAY") or 0)


def ident(name):
    return "tt99%05d" % INDEX[name]


def write(name, text):
    p = os.path.join(DIR, name)
    if not os.path.exists(p):
        open(p, "w").write(text)


def record(name, hours, pct, s=0, e=0, ep="", dur=2880, revision=[0]):
    kind = TITLES[INDEX[name]][1]
    revision[0] += 1
    i = ident(name)
    return {"profile": 1, "contentId": i, "type": kind, "videoId": "%s:%d:%d" % (i, s, e) if e else i,
            "season": s, "episode": e, "positionMs": dur * pct * 10, "durationMs": dur * 1000,
            "updatedAt": (NOW - int((hours + AWAY) * 3600)) * 1000, "progressPercent": pct, "pending": 1, "deleted": 0,
            "revision": revision[0], "remoteAt": 0, "title": name, "episodeTitle": ep,
            "poster": "%s/poster/%02d.jpg" % (ART, INDEX[name]), "backdrop": "%s/%02d.jpg" % (ART, INDEX[name]),
            "logo": "%s/logo/%02d.png" % (ART, INDEX[name])}


write("watch-progress-v3.json", json.dumps([
    record("Fallout", 3, 38, 1, 4, "The Ghouls"),
    record("The Prestige", 26, 55, dur=7800),
    record("3 Body Problem", 30, 98, 1, 5, "Judgment Day"),
    record("One Battle After Another", 50, 97, dur=9720),
    record("WandaVision", 74, 98, 1, 7, "Breaking the Fourth Wall"),
    record("The Martian", 98, 99, dur=8640),
]))

write("salvos.txt", "# nuvio salvos v1\n" + "".join(
    "%s\t%s\t%d\t80\t%s\t%s/poster/%02d.jpg\t%s\n" % (
        ident(n), TITLES[INDEX[n]][1], NOW - 86400 * k, TITLES[INDEX[n]][2], ART, INDEX[n], n)
    for k, n in enumerate(["The Invite"] * bool(os.environ.get("NV_SEED_EARLY")) + ["Project Hail Mary", "From", "28 Years Later", "The Night Manager", "Mr. K",
                           "Prisoners", "Lost", "The Invite", "Spaceman", "Night Train"])))

# imdb title poster status season ep epname next last watched synopsis kind net duration seasons genre
# lastS lastE premiere premS premE movie launch
AIR = [("From", 3, 2, 0, "When We Go"), ("It: Welcome to Derry", 1, 8, 1, "Winter Fire"),
       ("The Terminal List", 2, 3, 2, "Ghosts"), ("The Night Manager", 2, 1, 4, "Episode 1"),
       ("The Day of the Jackal", 2, 1, 9, "Return"), ("Widow's Bay", 1, 6, 6, "The Tide")]
COMING = os.environ.get("NV_SEED_COMING")
if COMING:
    AIR = [("It: Welcome to Derry", 1, 8, 3, "Winter Fire"), ("Fallout", 3, 1, 40, "")] if COMING == "few" else []
rows, remind = "", ""
if COMING:                               # the others are over
    for n in ("Fallout", "3 Body Problem", "WandaVision", "From", "The Night Manager", "Lost"):
        if n not in [a[0] for a in AIR]:
            rows += "\t".join([ident(n), n, "", "3", "0", "0", "", "", "2020-01-01", str(NOW)] + [""] * 14) + "\n"
if COMING == "few":
    n, day = "Project Hail Mary", (TODAY + datetime.timedelta(days=10)).isoformat()
    rows += "\t".join(str(x) for x in [ident(n), n, "%s/poster/%02d.jpg" % (ART, INDEX[n]), 0, 0, 0, "", day, "", NOW,
        "", "", "", 0, 0, "", 0, 0, 0, 0, 0, 1, 2, day]) + "\n"
for n, s, e, d, name in AIR:
    day = TODAY + datetime.timedelta(days=d)
    at = int(time.mktime(day.timetuple())) + 21 * 3600
    rows += "\t".join(str(x) for x in [
        ident(n), n, "%s/poster/%02d.jpg" % (ART, INDEX[n]), 1, s, e, name, day.isoformat(), (day - datetime.timedelta(days=7 if d == 0 else 21)).isoformat(), NOW,
        "Synopsis of the next episode.", "standard", "HBO", 52, s, TITLES[INDEX[n]][3], s, max(1, e - 1),
        at, s, e, 0, 0]) + "\n"
    # Already notified: the reminder card would cover the first screenshot.
    remind += "%s\t%s\t1\n" % (ident(n), day.isoformat())
if os.environ.get("NV_SEED_UNDATED"):
    n, last = "Lost", (TODAY - datetime.timedelta(days=100)).isoformat()
    rows += "\t".join(str(x) for x in [ident(n), n, "%s/poster/%02d.jpg" % (ART, INDEX[n]), 1, 0, 0, "", "", last, NOW,
        "", "", "ABC", 44, 6, TITLES[INDEX[n]][3], 6, 17, 0, 0, 0, 0, 0]) + "\n"
    remind += "%s\t\t1\n" % ident(n)
write("agenda-p1.txt", rows)
write("lembretes-p1.txt", remind)
