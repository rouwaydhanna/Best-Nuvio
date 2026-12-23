<img src="homebrew/icon.png" width="96" alt="Roroflix icon: two black eyes with an edge of warm light">

# Roroflix

A native streaming client for LG TVs (webOS), made for one LG C4 and one
person's taste. It signs in to a Nuvio account, reads its add-ons, and plays
films, series and live TV. Until 2.0.0 it was called Best Nuvio.

It started as a fork of [Better Nuvio](https://github.com/alenkpedro/Better-Nuvio)
and still stands on that work and on Nuvio itself: see [Credits](#credits). It
is free software under [GPL-3.0](LICENSE), and an unofficial project with no
affiliation with NuvioMedia, Netflix or LG.

## Install

Add this address in the Homebrew Channel on the TV (Settings, Add repository),
then install Roroflix from the list. Updates arrive the same way.

```text
https://raw.githubusercontent.com/rouwaydhanna/Best-Nuvio/main/homebrew/apps.json
```

The packages are also on the
[releases page](https://github.com/rouwaydhanna/Best-Nuvio/releases). Other ways
to install, and what the first start asks for, are in [INSTALL.md](INSTALL.md).

The repository and the app's internal id (`com.bestnuvio.app`) still carry the
old name. The id stays: with another one the TV would install a second app
without your settings and logins.

## What is in here

| Path | What |
| --- | --- |
| `src/` | The app: C, SDL2, OpenGL ES 2, FFmpeg and libass |
| `deploy/app/` | What goes into the package: version, art, fonts |
| `plugin-service/` | The Node service that runs add-on plugins and reads embedded subtitles |
| `homebrew/` | The files the Homebrew Channel reads, written by the release workflow |
| `tools/`, `tests/` | Building, previewing, translating and testing |

How to build, test, preview and release it is in
[docs/DEVELOPING.md](docs/DEVELOPING.md). The bell's messages are described in
[AVISOS.md](AVISOS.md), and the rebuilt subtitle and Continue watching engines in
[ENGINE-REBUILD.md](ENGINE-REBUILD.md) (in Portuguese).

No keys, tokens or accounts are in the repository. The interface is in English,
with Portuguese as a second language.

## Credits

Special thanks to **[iqui27](https://github.com/iqui27)**, creator of
**[Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy)**, for the
native TV client that Better Nuvio incorporates, and to
**[alenkpedro](https://github.com/alenkpedro)** for
**[Better Nuvio](https://github.com/alenkpedro/Better-Nuvio)**, which Roroflix is
built on.

Credit also to **[NuvioMedia](https://github.com/NuvioMedia)** for Nuvio and its
original ecosystem.

The full attribution is in [NOTICE.md](NOTICE.md). The libraries and fonts have
their own licenses in their directories.
