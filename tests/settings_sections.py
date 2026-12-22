"""Settings screen coverage. See tests/settings_sections.sh."""
import re
import sys

source = open(sys.argv[1], encoding="utf-8").read()

body = re.search(r"typedef enum \{(.*?)\n\} OptionId;", source, re.S).group(1)
body = re.sub(r"//[^\n]*", "", body)
options = [n.strip() for n in body.split(",") if n.strip() and n.strip() != "AJ_N"]

table = re.search(r"static const Item SCREEN\[\] = \{(.*?)\n\};", source, re.S).group(1)
table = re.sub(r"//[^\n]*", "", table)
# The items in the order they appear: SEC(...), GRP(...), ROT(...), OPC(AJ_X).
items = re.findall(r'\b(SEC|GRP|ROT|OPC)\(\s*("(?:[^"\\]|\\.)*"|AJ_[A-Z_0-9]+)', table)

failures = []
if not items:
    failures.append("no item found in SCREEN[]")
elif items[0][0] != "SEC":
    failures.append("SCREEN[] doesn't start with a category (SEC)")

in_screen = [v for t, v in items if t == "OPC"]
hidden_legadas = {
    "AJ_RAIL", "AJ_RAIL_MODERN", "AJ_RAIL_BLUR",
    "AJ_COLOR_LOGO",  # automatico no tema dinamico
    "AJ_DISCOVER",  # a barra lateral deixou de existir
    "AJ_HIDE_NLANC",  # only the Library used it: chosen in its own bar
    "AJ_STALKER_PORTAL", "AJ_STALKER_MAC", "AJ_STALKER_CLEAR",
    "AJ_XTREAM_SERVER", "AJ_XTREAM_USER", "AJ_XTREAM_PASSWORD",
    "AJ_XTREAM_CLEAR",  # hidden portals of the Content screen
}
for op in options:
    n = in_screen.count(op)
    if op in hidden_legadas and n:
        failures.append("%s is legacy and must not appear in SCREEN[]" % op)
    elif n == 0 and op not in hidden_legadas:
        failures.append("%s doesn't appear in SCREEN[]: the option vanishes from the TV" % op)
    elif n > 1:
        failures.append("%s appears %d times in SCREEN[]" % (op, n))
for op in in_screen:
    if op not in options:
        failures.append("SCREEN[] mentions %s, which doesn't exist in the enum" % op)

# A category or group with no option would be a focus target that leads nowhere.
abertos = {}   # "SEC" / "GRP" -> [nome, opcoes]
for t, v in items + [("SEC", "<fim>")]:
    closes = ("SEC", "GRP") if t == "SEC" else ("GRP",) if t in ("GRP", "ROT") else ()
    for kind in closes:
        if kind in abertos:
            name, n = abertos.pop(kind)
            if n == 0:
                failures.append("%s %s empty in SCREEN[]" % (kind, name))
    if t in ("SEC", "GRP"):
        abertos[t] = [v, 0]
    elif t == "OPC":
        for kind in abertos:
            abertos[kind][1] += 1

# One help phrase per category, in the same order.
ajuda = re.search(r"static const char \*SECTION_HELP\[\] = \{(.*?)\n\};", source, re.S).group(1)
n_help = len(re.findall(r'^\s*"', ajuda, re.M))
n_sec = sum(1 for t, _ in items if t == "SEC")
if n_help != n_sec:
    failures.append("%d categorias e %d frases em SECTION_HELP" % (n_sec, n_help))

if failures:
    for f in failures:
        print("FAILED: " + f)
    sys.exit(1)

print("PASS: %d Settings options in %d categories, each exactly once."
      % (len(options) - len(hidden_legadas), n_sec))
