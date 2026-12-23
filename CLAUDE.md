# Roroflix

Personal app for an LG C4 (webOS), grown out of a Nuvio fork. Called Best Nuvio
until 2.0.0; the repository and the app id keep that name. Native C app (SDL2,
GLES2, FFmpeg, libass) plus a Node plugin service. Full guide:
docs/DEVELOPING.md.

- Build check (Linux): `bash tools/build-linux.sh`
- Before a release: `bash tools/check.sh` (about 10 min; `quick` about 4): words,
  build, tests, the real app walked and pressed at random, jumps in movement.
- Tests: `bash tools/test-all.sh` (or `... name1 name2`). Known failures in
  `tests/known.txt`; stand-ins for unlinked modules in
  `tests/stubs_modules.c` / `tests/stubs_ui.c`.
- Main journeys in the real app: `python3 tools/walk/walk.py [name]`, one line
  each in `tools/walk/journeys.txt`; add one for a new feature.
- Screenshots of the real app: `bash tools/preview/preview.sh "Down Right,Return"`
- UI text is written in English; add its Portuguese with
  `python3 tools/i18n-add.py file.tsv` (lines `English<TAB>Portuguese`).
- Everything is English: names, files, comments, logs (renamed in 1.6.31).
  Persisted keys and file names on the TV (settings keys, `agenda-p1.txt`,
  `.nuvio` paths, JSON fields) stay as they were: don't rename them without
  a migration.

Rules:
- Commit straight to `main`; `git pull --rebase` first; no PRs.
- A commit titled `Version x.y.z` that changes `deploy/app/appinfo.json`
  releases to the TV. Never bump the version for tests/tools/docs/CI work.
- A failed run on `main` emails the owner. Before pushing code to `main`:
  `git pull --rebase`, then `bash tools/check.sh quick` on the result, and push
  only when it says "all good". The bump itself needs `appinfo.json` only.
- TV: one media element at a time; never pass NULL rects to `SDL_webOS*`;
  focus animations use springs, never a binary flag.
