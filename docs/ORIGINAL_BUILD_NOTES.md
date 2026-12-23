# Building Better Nuvio (original notes)

Kept from Better Nuvio, which Roroflix is built on. The current guide is
[DEVELOPING.md](DEVELOPING.md). The catalog addresses below are Better Nuvio's,
not Roroflix's. What still applies: `local.properties`, the macOS build and the
Trakt proxy, which Roroflix still uses at Better Nuvio's address.

The current client code lives in `src/`; the package resources live in `deploy/app/`. See `NOTICE.md` and `LICENSE` for attribution and the GPL-3.0 terms.

## Local configuration

Create `local.properties` at the project root. Git ignores this file. Set `NUVIO_SUPABASE_URL`, `NUVIO_SUPABASE_ANON_KEY` and `TV_LOGIN_WEB_BASE_URL` for login. `SIMKL_CLIENT_ID`, `SIMKL_APP_NAME` and `TMDB_API_KEY` are optional, depending on the features used. Never put account tokens, personal keys or OAuth secrets in tracked files.

The public ID of the new Trakt application is built into the client. Token exchange and renewal go through `/api/trakt-token` on the Better Nuvio domain; the secret exists only in the server's production environment. Each user configures their own Seekr key in the app. The distributed package does not contain a shared Seekr key.

## macOS

Install SDL2, SDL2_image, SDL2_ttf and the FFmpeg development libraries. Run `bash tools/mac.sh --build` to build or `bash tools/mac.sh` to open the app.

## LG webOS

Build the build image with `docker build --platform linux/arm64 -t nuvio-webos-sdk tools/`. Produce the package with `bash tools/arm.sh --ipk --build`. The script checks the configuration, excludes personal files from the package and runs `tools/check-no-private-keys.py` on the ARM binary. Review the IPK before publishing.

The catalog and the current download are at `https://betternuvio.vercel.app/`. To install through the Homebrew Channel, use `https://betternuvio.vercel.app/apps.json`.

## Trakt proxy configuration on Vercel

Set the production variables `TRAKT_CLIENT_ID`, `TRAKT_CLIENT_SECRET`, `NUVIO_SUPABASE_URL` and `NUVIO_SUPABASE_ANON_KEY` directly in Vercel. Mark the Trakt secret as secret. The endpoint requires the authenticated account's token and only accepts a device-code exchange or a token renewal.
