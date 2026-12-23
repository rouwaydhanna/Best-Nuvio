"""Settings screen coverage. See tests/settings_sections.sh."""
import re
import sys

source = open(sys.argv[1], encoding="utf-8").read()

body = re.search(r"typedef enum \{(.*?)\n\} OptionId;", source, re.S).group(1)
body = re.sub(r"//[^\n]*", "", body)
options = [n.strip() for n in body.split(",") if n.strip() and n.strip() != "AJ_N"]

table = re.search(r"static const Item SCREEN\[\] = \{(.*?)\n\};", source, re.S).group(1)
table = re.sub(r"//[^\n]*", "", table)
# The items in the order they appear: SEC(...), ROT(...), OPC(AJ_X).
items = re.findall(r'\b(SEC|ROT|OPC)\(\s*("(?:[^"\\]|\\.)*"|AJ_[A-Z_0-9]+)', table)

failures = []
if not items:
    failures.append("no item found in SCREEN[]")
elif items[0][0] != "SEC":
    failures.append("SCREEN[] doesn't start with a category (SEC)")

in_screen = [v for t, v in items if t == "OPC"]
# Saved, but with no row of their own: noRow() says so in the app, with the reasons.
no_row = set(re.findall(r"case (AJ_[A-Z_0-9]+)",
                        re.search(r"static int noRow\(int op\) \{(.*?)\n\}", source, re.S).group(1)))
for op in options:
    n = in_screen.count(op)
    if op in no_row and n:
        failures.append("%s is in noRow() and must not appear in SCREEN[]" % op)
    elif n == 0 and op not in no_row:
        failures.append("%s doesn't appear in SCREEN[]: the option vanishes from the TV" % op)
    elif n > 1:
        failures.append("%s appears %d times in SCREEN[]" % (op, n))
for op in in_screen:
    if op not in options:
        failures.append("SCREEN[] mentions %s, which doesn't exist in the enum" % op)

# OPTIONS and KEY are written by name ([AJ_X] = ...): one left out is a row with no
# label, or a choice that is never saved.
for name, what in (("static const Option OPTIONS[AJ_N] = {", "label"), ("KEY[AJ_N] = {", "key")):
    start = source.index(name)
    entries = re.findall(r"\[(AJ_[A-Z_0-9]+)\] =", re.sub(r"//[^\n]*", "", source[start:source.index("\n};", start)]))
    for op in options:
        if entries.count(op) != 1:
            failures.append("%s has %d %s entries" % (op, entries.count(op), what))

# What every row says on the right (helpOption). A row without it shows the generic line.
start = source.index("static const char *helpOption(int op) {")
helped = set(re.findall(r"case (AJ_[A-Z_0-9]+):", source[start:source.index("\n}\n", start)]))
for op in in_screen:
    if op not in helped:
        failures.append("%s has no help text in helpOption()" % op)

# A category or heading with no option leads nowhere.
last = None
for t, v in items + [("SEC", "<end>")]:
    if t != "OPC" and last and not (last[0] == "SEC" and t == "ROT"):
        if last[0] != "OPC":
            failures.append("%s %s empty in SCREEN[]" % last)
    last = (t, v)

n_sec = sum(1 for t, _ in items if t == "SEC")

if failures:
    for f in failures:
        print("FAILED: " + f)
    sys.exit(1)

print("PASS: %d Settings options in %d categories, each exactly once."
      % (len(in_screen), n_sec))
