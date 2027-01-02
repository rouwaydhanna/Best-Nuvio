#!/usr/bin/env python3
"""Puts src/live_pick.html and src/live_pick.js into src/live_pick_page.h, which the app serves
to the phone. Run it after changing either; tests/live_pick.sh checks that it was run.

  python3 tools/live-pick-page.py [--check]"""
import os, sys
SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src")

def text(name, file):
    lines = open(os.path.join(SRC, file), encoding="utf-8").read().splitlines()
    c = ['  "%s\\n"' % l.replace("\\", "\\\\").replace('"', '\\"').replace("??", "?\\?") for l in lines]
    return "static const char %s[] =\n%s;\n" % (name, "\n".join(c))

page = ("// Made by tools/live-pick-page.py from live_pick.html and live_pick.js. Change those.\n"
        + text("LIVE_PICK_HTML", "live_pick.html") + text("LIVE_PICK_JS", "live_pick.js"))
out = os.path.join(SRC, "live_pick_page.h")
if "--check" in sys.argv:
    if open(out, encoding="utf-8").read() != page: sys.exit("src/live_pick_page.h is old: run tools/live-pick-page.py")
else:
    open(out, "w", encoding="utf-8").write(page)
