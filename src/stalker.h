// STALKER (Ministra) IPTV PORTAL, as one more channel source for the guide.
//
// WHAT IT IS: Stalker/Ministra portals speak their own set-top-box protocol
// — MAC handshake, session token, channel list paginated by genre, and
// a playback link requested ONE AT A TIME, at the moment of playing. None of this
// is Stremio; it goes through neither addons.c nor any manifest.
//
// WHY IT WAS CHEAP: the guide (guide.c) already knows how to build a grid by category,
// favorites, CH+/- zap, overlay over the player and category jump. The EPG
// (epg.c) already matches the XMLTV grid by name. This module only DELIVERS channels in the
// same shape and resolves the URL when asked — the rest of the screen already existed.
//
// THE THREE THINGS THAT MAKE THIS DIFFERENT FROM AN ADDON:
//
// 1. THE LINK DIES. `create_link` returns a URL valid for minutes. It CANNOT
//    be stored anywhere that outlives playback — not catalog cache, not
//    favorites, not progress. What is stored is the `cmd`, which
//    is stable. It is the same design as Stream.infoHash + debrid_resolve: the URL
//    is born empty and only exists at the moment of playing.
//
// 2. THE TOKEN EXPIRES. Every call goes through a wrapper that, on seeing 401/403 or a
//    body without `js`, redoes the handshake ONCE and retries ONCE. The mutex is not
//    excess zeal: the guide thread (list) and the playback thread (create_link) call
//    concurrently, and two parallel handshakes invalidate each other's token.
//
// 3. THE MAC IS A CREDENTIAL. It authenticates the subscription of whoever configured it,
//    just like a password. It lives in stalker-p<N>.txt (per PROFILE, like
//    lists.c), never goes out in printf — log.c reads the app's stdout and shows it
//    ON SCREEN, in a file readable by anyone with access to the TV — and never
//    goes into the package or git. See the ARQ_DE_PESSOA note in tools/arm.sh:
//    the exclusion list has leaked a secret once before.
#ifndef NV_STALKER_H
#define NV_STALKER_H

// ---------------------------------------------------------------- cadastro

// Reads the ACTIVE profile's configuration. Cheap and idempotent: whoever already read the
// current profile returns immediately. Call before any use.
void stalker_load(void);

// 1 when a portal and MAC are configured in this profile.
int  stalker_configured(void);

// Write the active profile's configuration, one field at a time. They are separate on
// purpose: the screen edits one at a time, and a single setter would force the draw
// layer to READ the current MAC in clear text just to rewrite it when changing the
// address. `mac` in the format 00:1a:79:xx:xx:xx.
//
// Any of the three drops the in-memory session: token and channel table
// belong to the record that produced them.
void stalker_set_portal(const char *portal);
void stalker_set_mac(const char *mac);
// Optional: most portals do not check, and those that do ask for
// exactly these two fields.
void stalker_set_device(const char *deviceId, const char *serial);

// Erases this profile's configuration and the in-memory session. Called on logout and
// on profile switch, like debrid_forget().
void stalker_forget(void);

// For the Settings screen: they never return the whole value. The MAC comes out as
// "··:··:··:··:E4:2A" and the portal without scheme or path. Both point to
// module memory, valid until the next call.
const char *stalker_portal_short(void);
const char *stalker_mac_masked(void);

// ----------------------------------------------------------------- canais

typedef struct {
  char id[80];        // "stalker:<channel id on the portal>"
  char name_str[140];
  char logo[480];
  char category[64];
} StalkerChannel;

// Downloads genres + sorted list and fills `saida`. Returns how many, 0 when
// no portal is configured or when the portal did not respond. BLOCKS: it is meant to
// be called from the guide thread, never from the draw thread.
//
// Deliberate side effect: it stores internally each channel's `cmd`, which is
// what stalker_resolve() needs later. So the list has to be downloaded
// at least once before playing any channel — which the guide already does.
int stalker_channels(StalkerChannel *out2, int max);

// ------------------------------------------------------------ reproducao

// 1 when the id came from this module (prefix "stalker:").
int stalker_e_id(const char *id);

// Requests a NEW link for this channel and writes it to `url`. Returns 0 when the
// channel is unknown (list not yet downloaded this session) or when the
// portal refused. BLOCKS for ~200-600 ms on the TV: own thread, always.
//
// Call it ON EVERY playback, including when switching source after a
// stall. Storing the result is the one mistake this module does not forgive.
int stalker_resolve(const char *id, char *url, unsigned n);

// For Live TV (live_store.c), which keeps the list itself: every channel the portal has, one
// call each, and the link for the `cmd` that came with it. Both BLOCK.
int stalker_all(void (*take)(void *u, const char *name, const char *logo, const char *genre, const char *cmd,
                             const char *guideId), void *u);
int stalker_resolve_cmd(const char *cmd, char *url, unsigned n);

#endif
