# Roroflix

Roroflix (Best Nuvio until 2.0.0) is a personal fork of [Better Nuvio](https://github.com/alenkpedro/Better-Nuvio), a streaming client for LG webOS with previews for macOS and experimental work on other platforms. It is distributed under [GPL-3.0](LICENSE); attribution notices are in [NOTICE.md](NOTICE.md).

## Installing on LG webOS

Add this catalog to the Homebrew Channel:

```text
https://betternuvio.vercel.app/apps.json
```

The [updates site](https://betternuvio.vercel.app/) shows the release notes and the current IPK package. The catalog metadata lives in `lab-catalog/`. See [INSTALL.md](INSTALL.md) for other ways to install.

## Publishing an update

The IPK is not pushed to GitHub. That is why the root `vercel.json` disables automatic deployment on every push: a deployment made from the source code alone would replace the catalog and make the **Update now** button get a 404. After building the IPK and updating the metadata in `lab-catalog/`, publish **from that directory** with `vercel deploy --prod --yes`. Check on the public domain that `/releases/latest.json` and the IPK announced by the JSON respond successfully, and compare the SHA-256 of the download with the announced `digest`.

## Source code

This repository started as a clean snapshot of the Better Nuvio code. It does not contain local Git history, keys, tokens, accounts, personal settings, IPK packages or generated binaries. The OAuth secret for Trakt lives only in the server environment; Seekr uses a personal key configured on the device.

The main components are in `src/` (native client), `deploy/app/` (resources), `plugin-service/` (local runner), `tools/` (build) and `tests/`. To build on a Mac, use `bash tools/mac.sh`; for LG, `bash tools/arm.sh --ipk`. See [the build notes](docs/ORIGINAL_BUILD_NOTES.md) for dependencies and local variables. Account files are created locally and are not distributed.

Before the first build, run `npm ci --prefix tools/service-build`. The Mac build and the IPK use the same subtitle service, compiled for webOS's old Node. See [the service build](tools/service-build/README.md).

The player needs the local files `NetflixSans-Regular.otf` and `NetflixSans-Medium.otf` in `deploy/app/fonts` to keep the subtitle typography. They are not part of the repository; the build scripts refuse to produce a package without them, so the font is never silently replaced.

### Interface language

The interface defaults to English. Translations live in `src/lang_tab.h`, keyed by the original Portuguese text, and are applied in `src/lang.c` as text is drawn. Run `bash tests/i18n.sh` (or `python3 tools/i18n-scan.py`) to find on-screen text that is missing a translation. Code identifiers and file names are still in Portuguese.

## Credits

Special thanks to **[iqui27](https://github.com/iqui27)**, creator of **[Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy)**, for the work on the native TV client and the code incorporated into Better Nuvio, and to **[alenkpedro](https://github.com/alenkpedro)** for Better Nuvio, which this fork builds on.

Credit also to **[NuvioMedia](https://github.com/NuvioMedia)** for Nuvio and its original ecosystem.

Attribution notices are in [NOTICE.md](NOTICE.md). Roroflix is an unofficial project with no affiliation with NuvioMedia. See also the licenses of the libraries and fonts in their respective directories.

## Rebuilt engines

The rebuilt subtitle and Continue watching engines (merged from upstream's rebuild-engines branch) are documented in [ENGINE-REBUILD.md](ENGINE-REBUILD.md).
