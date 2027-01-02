#!/usr/bin/env python3
"""Makes src/live_once_tab.h: the channels that run one show all day ("Lyxfällan", "Baywatch").

    python3 tools/live-once.py [folder to keep the downloads in]

Free services (Pluto TV, Samsung TV Plus, Plex, Roku) have hundreds of them, and every public
list is full of them. Their own guides tell which: the same show fills most of the time. What
is written down is the name, because the same channel is in many lists under other addresses.
A theme ("Pluto TV Crime"), news, sports and music do not count, even when the guide is lazy
and repeats one title. Names change little: run it again once or twice a year and read the diff.
"""
import collections, datetime, gzip, os, re, sys, unicodedata, urllib.request
import xml.etree.ElementTree as ET

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
GUIDES = ["PlutoTV", "SamsungTVPlus", "Plex", "Roku"]
LIST = "https://iptv-org.github.io/iptv/index.m3u"       # the same Pluto channels under the names lists use
NO_TITLE = {"", "tobeannounced", "episode1", "tba", "noinformation", "paidprogramming", "offair", "live"}
NO_KIND = re.compile(r"news|weather|sport|music|hip|rock|pop\b|football|soccer|nachricht|noticias|deportes|musik|radio|jazz|blues|actualit|nieuws", re.I)
THEME = re.compile(r"^(plutotv|iheart|stingray|cine)|byplutotv$|news|^rtl|^msg|fromfox$")
# One show by the guide of that day, and yet a channel with more on it. Or a name too common to trust.
NOT = set("""actualidad360 allrealitywetv allweddingswetv amcenespanol amp automotorsport betxtylerperrycomedy
betxtylerperrydrama chipjofeelslikehomebymagnolianetwork classiccarauctionsbyhistory corazon cut deaplanetakids dollars
dpafast electricnow extremeexpeditions filmrisewestern formula1channel getfactual hboboxing herzfrequenz
homecookingbyfoodnetwork howto investiga joelosteennetwork livingwithevil logoplutotv mhzmysteries misteriosmedicos
moretvdrama mtvclassics mtvdating mtvenespanol mysteriousworlds nbc26greenbay nbclxhome nickelodeonenespanol nicktoons
nordiskkrimfraviaplay noseydaytimetalk pbskids perform revive shoplc soapturco sonyonedramon sonyoneemocoes
telemundotelenovelasclasicas telenovela tiljulefrokosthosr8dio tonyrobbinsnetwork torquebyhistory totallyturtles
unbeatensportschannel universalcrime urbantvmovies uthepast utransport xtremeoutdoor 5minutecrafts 90skidstv2
afterworktv""".split())
# Guides that only repeat the channel's name say nothing. These are one show all the same.
ALSO = set("""25wordsorless batman beavisandbutthead bobesponja bobesponjacalcaquadrada bobesponjapantalonescuadrados bobleponge
bromasgagsjustforlaughs carchase catfishtv celebreality chateaumeiland cracklingfireplace debondgenoten dennisandgnasher exonthebeach
escapetothecountry festivefireplace freshofftheboat garfield generalhospital justepourriregags justforlaughsstandup
leaveittobeaver loljustforlaughs mtvcatfish mtvcatfishtvshow mtvinkmaster mtvjovensemaes mtvteenmom mtvverguenzaajena
pegadinhasjustforlaughs plutotvcracklingfireplace plutotveldstad plutotvfestivefireplace plutotvfireplace topgear plutotvpeis
plutotvpejs sonyonesharktankbrasil spongebob spongebobschwammkopf spongebobsquarepants svampbobfyrkant svampebobfirkant
zdfguardiacostiera zdfsquadraspecialelipsia""".split())


def key(s):           # as live_name_key() in live_names.c: letters and digits, small, without accents
    for a, b in ("ø", "o"), ("Ø", "O"), ("æ", "a"), ("Æ", "a"), ("ß", "ss"), ("ł", "l"), ("đ", "d"): s = s.replace(a, b)
    return "".join(c for c in unicodedata.normalize("NFKD", s).lower() if c.isalnum())


def listName(n):
    n = re.sub(r"\[[^\]]*\]|\(\d{3,4}[pi]\)|\((Sweden|Norway|Denmark|Finland|Germany|France|Italy|Spain|UK|US|Brazil|Canada|Netherlands|Poland)[^)]*\)", " ", n)
    return re.sub(r"\b(FHD|UHD|HD|SD|4K)\s*$", "", n.strip()).strip()


def fetch(url, folder):
    f = os.path.join(folder, re.sub(r"\W+", "_", url)) if folder else None
    if f and os.path.exists(f): return open(f, "rb").read()
    d = urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"}), timeout=120).read()
    if f: open(f, "wb").write(d)
    return d


def seconds(s):
    d = datetime.datetime.strptime(s[:14], "%Y%m%d%H%M%S")
    return d.timestamp()


def read(data, votes, byId):
    names, progs = {}, collections.defaultdict(list)
    import io
    for _, e in ET.iterparse(gzip.open(io.BytesIO(data))):
        if e.tag == "channel": names[e.get("id")] = (e.findtext("display-name") or "").strip()
        elif e.tag == "programme":
            progs[e.get("channel")].append((seconds(e.get("stop")) - seconds(e.get("start")), e.findtext("title") or "",
                                            e.findtext("sub-title") or "", [c.text or "" for c in e.findall("category")]))
            e.clear()
    for c, l in progs.items():
        total = sum(p[0] for p in l)
        if total < 6 * 3600 or not names.get(c): continue
        shows, kinds = collections.Counter(), collections.Counter()
        for long_, title, _, cats in l:
            shows[key(re.split(r": | - | – |, säsong|\bS\d+ ?E\d+", title)[0])] += long_
            kinds.update(cats)
        top, most = shows.most_common(1)[0]
        if top in NO_TITLE or any(NO_KIND.search(k) for k, _ in kinds.most_common(3)): continue
        varied = len({p[1] + p[2] for p in l}) > 1 or len({round(p[0]) for p in l}) > 3
        one = most / total >= 0.8
        votes[key(names[c])][0 if one and varied else 2 if not one else 1] += 1
        if one and varied: byId[c.split("-")[-1]] = 1


def good(k):
    return k.isascii() and k not in NOT and not THEME.search(k) and (len(k) > 4 or k in ("jag", "csi", "ncis", "cops", "bull", "mash", "taxi"))


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else None
    votes, byId = collections.defaultdict(lambda: [0, 0, 0]), {}
    for g in GUIDES: read(fetch("https://i.mjh.nz/%s/all.xml.gz" % g, folder), votes, byId)
    out = {k for k, v in votes.items() if v[0] > v[2] and good(k)} | ALSO
    name = None
    for l in fetch(LIST, folder).decode("utf-8", "replace").splitlines():
        if l.startswith("#EXTINF"): name = re.sub(r'"[^"]*"', "", l).split(",", 1)[-1]
        elif name and l and l[0] != "#":
            m = re.search(r"/plu-(\w+)\.", l)
            k = key(listName(name))
            if m and m[1] in byId and good(k): out.add(k)
            name = None
    rows, line = [], ""
    for k in sorted(out):
        if len(line) + len(k) + 6 > 130: rows.append(line); line = ""
        line += ' "%s",' % k
    rows.append(line)
    with open(os.path.join(ROOT, "src/live_once_tab.h"), "w") as f:
        f.write("// Made by tools/live-once.py: channels that run one show all day. %d names, sorted.\n" % len(out))
        f.write("static const char *const ONCE[] = {\n" + "\n".join(" " + r for r in rows) + "\n};\n")
    print(len(out), "names")


if __name__ == "__main__": main()
