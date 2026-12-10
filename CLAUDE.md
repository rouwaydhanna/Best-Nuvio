# Best Nuvio

Personal fork of Nuvio for an LG C4 (webOS). Native C app (SDL2, GLES2,
FFmpeg, libass) plus a Node plugin service. Full guide: docs/DEVELOPING.md.

- Build check (Linux): `bash tools/compila-linux.sh`
- Tests: `bash tools/testa-tudo.sh` (or `... name1 name2`). Known failures in
  `tests/conhecidas.txt`; stand-ins for unlinked modules in
  `tests/stubs_modulos.c` / `tests/stubs_ui.c`.
- Screenshots of the real app: `bash tools/preview/preview.sh "Down Right,Return"`
- New UI text needs a translation: `python3 tools/i18n-adicionar.py file.tsv`.
- Names are Portuguese, comments English.

Rules:
- Commit straight to `main`; `git pull --rebase` first; no PRs.
- A commit titled `Version x.y.z` that changes `deploy/app/appinfo.json`
  releases to the TV. Never bump the version for tests/tools/docs/CI work.
- TV: one media element at a time; never pass NULL rects to `SDL_webOS*`;
  focus animations use springs, never a binary flag.
