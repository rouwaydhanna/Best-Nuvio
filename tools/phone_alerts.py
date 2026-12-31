#!/usr/bin/env python3
"""A push to the phone when something saved comes out: a movie's digital release,
or the next episode of a show.

Run twice a day by .github/workflows/phone-alerts.yml; the TV can be off. It
reads the public Trakt watchlist and what was watched, asks TMDB when each movie
can first be bought or rented online, and sends the news to the ntfy app.

    PHONE_ALERTS="trakt-name ntfy-topic" TMDB_API_KEY=... phone_alerts.py state.json

- Digital release = the first "digital" date in Sweden or the US; anywhere else
  only when those two have none. No date at all: the first day a service in one
  of the two has it.
- Shows: the saved ones and the ones that were started. An episode is told when
  the person was up to date until it came out: the one right before it is watched
  (for the first of a season, the last of the season before; the first of the show
  has nothing before it). Somebody behind is told nothing, now or later. What comes
  out on one day is one alert. The app has the same rule: dropState() in
  src/schedule.c. Change them together.
- state.json remembers what is out, so each one is told once. What was already out
  when it is first seen is never told.
- The repository is public, and so are its logs: nothing here prints a title,
  the Trakt name, the topic or an address. Only counts.
- A service that doesn't answer is not a failure (every failed run is an email
  to the owner): the next run tries again. After a week the phone is told.
"""
import datetime
import json
import os
import re
import sys
import time
import traceback
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from zoneinfo import ZoneInfo

TRAKT = os.environ.get("ALERTS_TRAKT", "https://api.trakt.tv")
TMDB = os.environ.get("ALERTS_TMDB", "https://api.themoviedb.org/3")
NTFY = os.environ.get("ALERTS_NTFY", "https://ntfy.sh")
PAUSE = float(os.environ.get("ALERTS_PAUSE", "5"))   # seconds before a second try
COUNTRIES = {"SE": "Sweden", "US": "the US"}         # in order of preference
DIGITAL = 4                                          # TMDB's release type
OLD_DAYS = 730      # no digital date after this long: it never gets one, it is out
SEPARATE = 3        # more news of a kind than this in one round share one alert
OLD_EPISODE_DAYS = 14   # after this long an episode is no news, even if no round saw it
SAME_DAY = datetime.timedelta(hours=20)
BROKEN_DAYS = 7


class Down(Exception):
    """A service that didn't answer, or answered something unusable."""


class Missing(Exception):
    """The service answered that there is no such thing."""


def ask(service, url, headers=None, body=None):
    """The JSON a service answers and its headers. Tries three times."""
    data = None if body is None else json.dumps(body).encode()
    request = urllib.request.Request(url, data, {
        "User-Agent": "movie-alerts/1.0", "Content-Type": "application/json", **(headers or {})})
    reason = ""
    for attempt in range(3):
        if attempt:
            time.sleep(PAUSE * attempt)
        try:
            with urllib.request.urlopen(request, timeout=30) as answer:
                if answer.status == 204:     # Trakt: there is no such episode
                    raise Missing(service)
                return json.load(answer), answer.headers
        except urllib.error.HTTPError as error:
            if error.code == 404:
                raise Missing(service) from None
            reason = f"HTTP {error.code}"
            if error.code < 500 and error.code != 429:
                break
        except ValueError:
            reason = "an answer that isn't JSON"
        except OSError as error:
            reason = type(error).__name__
    raise Down(f"{service}: {reason}")


def trakt_key():
    """The app's own public client id, from the one place that has it."""
    env = (Path(__file__).resolve().parent / "env.sh").read_text(encoding="utf-8")
    return re.search(r'^TRK="([^"]+)"', env, re.M).group(1)


def trakt(path):
    return ask("Trakt", f"{TRAKT}/{path}",
               {"trakt-api-version": "2", "trakt-api-key": trakt_key()})


def trakt_list(user, path):
    """Every entry of one of the person's lists, page by page."""
    page, pages = 1, 1
    while page <= pages:
        try:
            items, info = trakt(f"users/{urllib.parse.quote(user, safe='')}/{path}"
                                f"{'&' if '?' in path else '?'}page={page}&limit=100")
        except Missing:
            raise Down("Trakt: no such name") from None
        yield from items
        # Without the header, a full page means there may be another one.
        pages = min(int(info.get("X-Pagination-Page-Count") or page + (len(items) >= 100)), 50)
        page += 1


def saved_movies(user):
    """{TMDB id: Trakt's movie} of the whole watchlist."""
    found, others = {}, []
    for item in trakt_list(user, "watchlist/movies"):
        # Under "movie", or the entry itself when the list has one kind only.
        movie = item.get("movie") or (item if item.get("ids") and "show" not in item else {})
        if movie.get("ids", {}).get("tmdb"):
            found[str(movie["ids"]["tmdb"])] = movie
        elif "show" not in item:
            others.append(sorted(item))
    if others:   # names of fields, nothing of what is in them
        print(f"Entries that aren't a movie TMDB has: {len(others)}, like {others[0]}.")
    return found


def look_up(tmdb_id, key):
    return ask("TMDB", f"{TMDB}/movie/{tmdb_id}?api_key={key}"
                       "&append_to_response=release_dates,watch/providers")[0]


def digital_date(movie):
    """(day, country) of the first digital release, or None."""
    first = {}
    for place in movie.get("release_dates", {}).get("results", []):
        days = [r["release_date"][:10] for r in place["release_dates"]
                if r["type"] == DIGITAL and r["release_date"]]
        if days:
            first[place["iso_3166_1"]] = min(days)
    near = {c: first[c] for c in COUNTRIES if c in first} or first
    return min(((day, c) for c, day in near.items()), key=lambda f: f[0], default=None)


def services(movie, country):
    """Names of the services that have it in a country, each once."""
    place = movie.get("watch/providers", {}).get("results", {}).get(country, {})
    names = [p["provider_name"] for kind in ("flatrate", "free", "ads", "rent", "buy")
             for p in place.get(kind, [])]
    return list(dict.fromkeys(names))


def short(day, today):
    date = datetime.date.fromisoformat(day)
    return f"{date.day} {date:%b}" + (f" {date.year}" if date.year != today.year else "")


def listed(names):
    names = names[:3]
    return " and ".join([", ".join(names[:-1]), names[-1]] if len(names) > 1 else names)


def news(movie, today):
    """(is it out, the day if known, what to say)."""
    date = digital_date(movie)
    if date:
        day, country = date
        when = "today" if day == today.isoformat() else "on " + short(day, today)
        where = "in " + COUNTRIES[country] if country in COUNTRIES else f"abroad ({country})"
        text = f"Digital release {when} {where}."
        if services(movie, "SE"):
            text += f" In Sweden it's on {listed(services(movie, 'SE'))}."
        return day <= today.isoformat(), day, text
    released = movie.get("release_date") or ""
    if released and released < (today - datetime.timedelta(OLD_DAYS)).isoformat():
        return True, None, ""
    for country, name in COUNTRIES.items():
        if services(movie, country):
            return True, None, f"Now online in {name} on {listed(services(movie, country))}."
    return False, None, ""


def push(topic, title, message, **extra):
    try:
        ask("ntfy", NTFY, body={"topic": topic, "title": title, "message": message,
                                "tags": ["clapper"], **extra})
    except Missing:
        raise Down("ntfy: HTTP 404") from None


def movie_push(topic, movie, slug, text):
    extra = {}
    if slug:
        extra["click"] = f"https://trakt.tv/movies/{slug}"
    if movie.get("backdrop_path"):
        extra["attach"] = "https://image.tmdb.org/t/p/w780" + movie["backdrop_path"]
    push(topic, f"{movie['title']} is out", text, **extra)


def welcome(topic, dated, undated, today):
    text = f"Watching {len(dated) + undated} saved movies that aren't out yet."
    if dated:
        text += " Next: " + ", ".join(f"{t} ({short(d, today)})" for d, t in sorted(dated)[:4]) + "."
    if undated:
        text += f" {undated} of them have no digital date yet."
    push(topic, "Movie alerts are on", text)


def check(state, user, topic, key, today):
    """One round. What was done is in `state` even when it ends in Down."""
    saved = saved_movies(user)
    films = state["films"]
    if saved:
        for gone in set(films) - set(saved):
            del films[gone]
    out, dated, undated, trouble = [], [], 0, None
    for tmdb_id, entry in saved.items():
        if films.get(tmdb_id) == "out":
            continue
        try:
            movie = look_up(tmdb_id, key)
        except Missing:
            films[tmdb_id] = "waiting"
            undated += 1
            continue
        except Down as problem:
            trouble = problem
            break
        is_out, day, text = news(movie, today)
        if not is_out:
            films[tmdb_id] = "waiting"
            if day:
                dated.append((day, movie["title"]))
            else:
                undated += 1
        # Seen before and not out then, or saved since the last round and out since.
        elif text and (tmdb_id in films or (day and day > state["last_ok"])):
            films[tmdb_id] = "waiting"      # until the phone has it
            out.append((tmdb_id, movie, entry["ids"].get("slug"), text))
        else:
            films[tmdb_id] = "out"

    sent = 0
    try:
        if len(out) > SEPARATE:
            push(topic, f"{len(out)} saved movies are out",
                 "\n".join(movie["title"] for _, movie, _, _ in out))
            films.update({tmdb_id: "out" for tmdb_id, _, _, _ in out})
            sent = 1
        else:
            for tmdb_id, movie, slug, text in out:
                movie_push(topic, movie, slug, text)
                films[tmdb_id] = "out"
                sent += 1
        if not trouble and not state["welcomed"]:
            welcome(topic, dated, undated, today)
            state["welcomed"] = True
            sent += 1
    except Down as problem:
        trouble = problem
    print(f"Saved movies: {len(saved)}. Not out yet: {len(dated) + undated}, "
          f"{len(dated)} with a date. Alerts sent: {sent}.")
    if trouble:
        raise trouble


def followed_shows(user):
    """{Trakt id: (Trakt's show, the (season, episode) pairs watched)}, saved or started."""
    found = {}
    for item in trakt_list(user, "watched/shows?extended=progress"):
        seen = {(season["number"], episode["number"])
                for season in item.get("seasons") or [] for episode in season.get("episodes") or []
                if episode.get("completed") is not False}
        found[str(item["show"]["ids"]["trakt"])] = (item["show"], seen)
    for item in trakt_list(user, "watchlist/shows"):
        show = item.get("show") or (item if item.get("ids") and "movie" not in item else {})
        if show.get("ids", {}).get("trakt"):
            found.setdefault(str(show["ids"]["trakt"]), (show, set()))
    return found


def moment(text):
    return datetime.datetime.fromisoformat(text.replace("Z", "+00:00"))


def season_out(show_id, number, now):
    """The episodes of a season that are out, in order."""
    try:
        season = trakt(f"shows/{show_id}/seasons/{number}?extended=full")[0]
    except Missing:
        return []
    return sorted((e for e in season if e.get("first_aired") and moment(e["first_aired"]) <= now),
                  key=lambda e: e["number"])


def last_day(show_id, last, now):
    """(what came out together with the last episode, the (season, episode) before that)."""
    season = season_out(show_id, last["season"], now)
    fresh = [e for e in season if moment(last["first_aired"]) - moment(e["first_aired"]) < SAME_DAY
             and e["number"] <= last["number"]] or [last]
    earlier = [e for e in season if e["number"] < fresh[0]["number"]]
    if earlier:
        return fresh, (last["season"], earlier[-1]["number"])
    if last["season"] <= 1:
        return fresh, None
    before = season_out(show_id, last["season"] - 1, now)
    # A season Trakt doesn't have can't have been watched there.
    return fresh, (last["season"] - 1, before[-1]["number"] if before else 0)


def episode_words(show, fresh, opens):
    """Title and message of what came out."""
    first, last = fresh[0], fresh[-1]
    title, number = show["title"], first["season"]
    if opens and len(fresh) > 1:
        return f"{title}: season {number} is out", f"{len(fresh)} episodes are out."
    if opens:
        return f"{title}: season {number} is out", "The first episode is here."
    if len(fresh) > 1:
        return f"{title}: {len(fresh)} new episodes", \
            f"Season {number}, episodes {first['number']} to {last['number']}."
    name = f": {last['title']}" if last.get("title") else ""
    text = f"Season {number}, episode {last['number']}{name}."
    if "finale" in (last.get("episode_type") or "") and "mid" not in last["episode_type"]:
        text += " It's the finale."
    return f"{title}: new episode", text


def show_news(show_id, show, seen, since, now):
    """(when its last episode came out, None or what to say about it)."""
    try:
        last = trakt(f"shows/{show_id}/last_episode?extended=full")[0]
    except Missing:
        return since, None
    if not last.get("first_aired") or last["first_aired"] <= since or last["season"] < 1:
        return since, None
    aired = moment(last["first_aired"])
    if aired > now or (now - aired).days >= OLD_EPISODE_DAYS:
        return since, None
    fresh, before = last_day(show_id, last, now)
    news_ = {(e["season"], e["number"]) for e in fresh}
    if news_ & seen or (before and before not in seen):
        return last["first_aired"], None
    return last["first_aired"], (*episode_words(show, fresh, not before or before[0] < last["season"]),
                                 last)


def backdrop(show, key):
    """A picture without spoilers, or nothing: the alert goes without it."""
    try:
        path = ask("TMDB", f"{TMDB}/tv/{show['ids']['tmdb']}?api_key={key}")[0].get("backdrop_path")
    except (Down, Missing, KeyError):
        return {}
    return {"attach": "https://image.tmdb.org/t/p/w780" + path} if path else {}


def check_shows(state, user, topic, key, now):
    """The same for shows: state["shows"] has when the last episode dealt with came out."""
    shows = followed_shows(user)
    stamp = now.strftime("%Y-%m-%dT%H:%M:%S.000Z")
    told = state.setdefault("shows", {})
    since = state.get("shows_ok") or stamp       # one saved since the last round
    if shows:
        for gone in set(told) - set(shows):
            del told[gone]
    out, trouble = [], None
    for show_id, (show, seen) in shows.items():
        try:
            when, what = show_news(show_id, show, seen, told.get(show_id, since), now)
        except Down as problem:
            trouble = problem
            break
        if what:
            out.append((show_id, show, when, what))
        else:
            told[show_id] = when
    sent = 0
    try:
        if len(out) > SEPARATE:
            push(topic, f"New episodes of {len(out)} shows",
                 "\n".join(show["title"] for _, show, _, _ in out), tags=["tv"])
            told.update({show_id: when for show_id, _, when, _ in out})
            sent = 1
        else:
            for show_id, show, when, (title, text, last) in out:
                extra = backdrop(show, key)
                if show["ids"].get("slug"):
                    extra["click"] = (f"https://trakt.tv/shows/{show['ids']['slug']}"
                                      f"/seasons/{last['season']}/episodes/{last['number']}")
                push(topic, title, text, tags=["tv"], **extra)
                told[show_id] = when
                sent += 1
        if not trouble and not state.get("shows_welcomed"):
            push(topic, "Show reminders are on",
                 f"Watching {len(shows)} shows, saved or started. You hear about a new season or "
                 "episode when you're up to date with the show.", tags=["tv"])
            state["shows_welcomed"] = True
            sent += 1
    except Down as problem:
        trouble = problem
    print(f"Shows: {len(shows)}. Alerts sent: {sent}.")
    if trouble:
        raise trouble
    state["shows_ok"] = stamp


def broken(state, topic, today):
    """Nothing has worked for a week: says so once. 0 when the phone knows."""
    since = datetime.date.fromisoformat(state["last_ok"])
    if state.get("told") or (today - since).days < BROKEN_DAYS:
        return 0
    state["told"] = True
    try:
        push(topic, "Phone alerts have stopped working",
             f"The last check that worked was on {short(state['last_ok'], today)}. "
             "Ask Claude to look at the phone alerts.")
        return 0
    except Down:
        print("Nothing has worked for a week, and the phone can't be told either.")
        return 1


def main(path):
    setup = os.environ.get("PHONE_ALERTS", "").split()
    key = os.environ.get("TMDB_API_KEY", "").strip()
    if not setup:
        print("Not set up yet: there is no secret PHONE_ALERTS.")
        return 0
    if len(setup) != 2 or not re.fullmatch(r"[-\w]{1,64}", setup[1], re.A):
        print("The secret PHONE_ALERTS must be the Trakt name, a space and the ntfy topic.")
        return 1
    if not key:
        print("The secret TMDB_API_KEY is empty.")
        return 1
    user, topic = setup
    if os.environ.get("GITHUB_ACTIONS"):
        print(f"::add-mask::{user}\n::add-mask::{topic}")
    now = datetime.datetime.now(datetime.timezone.utc)
    if os.environ.get("ALERTS_TODAY"):
        now = datetime.datetime.fromisoformat(os.environ["ALERTS_TODAY"] + "T12:00:00+00:00")
    today = now.astimezone(ZoneInfo("Europe/Stockholm")).date()

    yesterday = today - datetime.timedelta(1)
    state = {"last_ok": yesterday.isoformat(), "welcomed": False, "films": {}}
    try:
        state = json.loads(path.read_text(encoding="utf-8"))
    except (FileNotFoundError, ValueError):   # the first run, or another secret since
        pass
    result, fine = 0, True
    for part, when in (check, today), (check_shows, now):   # one doesn't wait for the other
        try:
            part(state, user, topic, key, when)
        except Exception as problem:   # whatever it is, the next round tries again
            fine = False
            if isinstance(problem, Down):
                print(f"Not finished ({problem}). The next run tries again.")
            else:   # its message could hold a title or an address: only where it was
                where = traceback.extract_tb(problem.__traceback__)[-1]
                print(f"Not finished ({type(problem).__name__} in {where.name}, line {where.lineno}).")
    if fine:
        state["last_ok"], state["told"] = today.isoformat(), False
    else:
        result = broken(state, topic, today)
    path.write_text(json.dumps(state))
    return result


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1])))
