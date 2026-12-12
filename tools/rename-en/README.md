# rename-en

One-shot tooling that translated the codebase from Portuguese to English in 1.6.31.
It is kept as a record (and so a branch made before 1.6.31 can be ported): it is
not part of the build and should not be run on today's main.

- `rename-map.json`: every old -> new identifier (`ids`) and file path (`files`).
- `dict*.txt`, `alt.txt`, `overrides.json`: Portuguese -> English word dictionary,
  alternates for clashes, whole-name overrides.
- `tr/log-strings.json`: Portuguese -> English log messages.
- `run_all.sh`: the pipeline (apply.py renames, strings.py flips UI literals to
  English and writes src/lang_tab_pt.h, lang_patch.py, polish.sh, logtests.py,
  fixtests.py). Needs `pip install wordfreq` for words not in the dictionary.

Persisted keys and TV file names (settings keys, agenda-p1.txt, .nuvio paths, JSON
fields) were deliberately left in Portuguese.
