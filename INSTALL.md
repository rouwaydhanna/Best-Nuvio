# Installing Roroflix

Made for and tested on an LG C4 (webOS 24) without root. The code it grew out of
also ran on older LG TVs, but nobody tests this version there.

## Homebrew Channel (recommended)

1. In the Homebrew Channel, open Settings, choose Add repository and enter:

   ```text
   https://raw.githubusercontent.com/rouwaydhanna/Best-Nuvio/main/homebrew/apps.json
   ```

2. Install Roroflix from the list.

New versions show up in the same place. An update keeps your settings and
logins. If you had Best Nuvio, Roroflix is the update to it, not a second app.

If the TV has no Homebrew Channel yet, it can be installed through LG's
Developer Mode: see [webosbrew.org](https://www.webosbrew.org/).

## From a file

Download the `.ipk` from the
[releases page](https://github.com/rouwaydhanna/Best-Nuvio/releases) and install
it with [webOS Dev Manager](https://github.com/webosbrew/dev-manager-desktop), or
with LG's command line tools once Developer Mode is on:

```bash
ares-setup-device
ares-install com.bestnuvio.app_<version>_arm.ipk -d <name>
ares-launch com.bestnuvio.app -d <name>
```

Developer Mode sessions expire and have to be renewed on the TV.

## The first start

1. **Sign in** by scanning a QR code with your phone. It uses your Nuvio account
   and stays signed in.
2. **Choose a profile**, if the account has more than one.
3. Add-ons, layout settings, the TMDB key and watch progress come from the
   account.
4. **Trakt and Simkl** are linked on the TV, under Settings > Services.

The package contains no accounts or personal keys: `tools/arm.sh` checks the
finished package and deletes it if one slipped in.

Building it yourself is described in [docs/DEVELOPING.md](docs/DEVELOPING.md).
