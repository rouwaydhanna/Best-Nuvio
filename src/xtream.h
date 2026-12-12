// XTREAM CODES, as one more channel source for the guide.
//
// WHAT IT IS: the most common IPTV format on the market — a server, a user and
// a password. The API is plain HTTP in JSON:
//   <servidor>/player_api.php?username=U&password=P&action=get_live_categories
//   <servidor>/player_api.php?username=U&password=P&action=get_live_streams
// and the channel plays through a predictable URL, with no "create link":
//   <servidor>/live/U/P/<stream_id>.m3u8
// (the same thing an Xtream M3U brings line by line).
//
// WHY IT EXISTS: people arrived with "I've tried putting my xtream address but
// nothing happens" — they pasted the server into the "Portal IPTV" field in Settings, which
// is Stalker (portal + MAC), and nothing happened. This module is stalker.c's sibling:
// same per-profile registration shape, same delivery of channels to the
// guide (guide.c), same URL resolution at play time (app.c). What changes
// is that here there is NO token, NO link that expires and NO handshake — the URL
// is stable and carries the credential inside it.
//
// THE CREDENTIAL IS THE URL. User and password travel in the path of every channel
// URL. Therefore: (1) it lives in xtream-p<N>.txt, per profile, never in the package
// nor in git — see the exclusion list in tools/arm.sh and tizen-art.sh; (2)
// it never goes out in printf — log.c shows stdout ON THE SCREEN; (3) the Settings
// screen only shows the server and the user, the password never comes back in clear; (4)
// the channel URL only exists in the player's source list, which dies with it —
// it does not go into favorites, catalog cache nor progress (the id "xtream:<n>"
// is what is stored).
#ifndef NV_XTREAM_H
#define NV_XTREAM_H

// ---------------------------------------------------------------- cadastro
void xtream_load(void);
int  xtream_configured(void);          // servidor, usuario e senha presentes
void xtream_set_server(const char *server);
void xtream_set_user(const char *user);
void xtream_set_password(const char *password);
void xtream_forget(void);
// For the Settings screen. The server without scheme; the whole user (not
// a secret on its own); the password as "••••" with the real length. Module memory,
// valid until the next call.
const char *xtream_server_short(void);
const char *xtream_user(void);
const char *xtream_password_masked(void);

// ----------------------------------------------------------------- canais
typedef struct {
  char id[80];        // "xtream:<stream_id>"
  char name_str[140];
  char logo[480];
  char category[64];
  char epgId[64];     // epg_channel_id from the server, when there is one
} XtreamChannel;

// Downloads categories + live channels and fills `saida`. Returns how many; 0 with no
// registration or no response. BLOCKS: belongs to the guide thread.
int xtream_channels(XtreamChannel *out2, int max);
// Why the LAST xtream_channels returned 0 (issue #112): XT_OK (it responded,
// even empty, or no registration), XT_NO_REPLY, XT_REFUSED (auth 0). The guide
// says this on screen; before, the Xtream "0" got lost among the addon channels
// and only the log knew.
enum { XT_OK, XT_NO_REPLY, XT_REFUSED };
int xtream_last_crash(void);

// ------------------------------------------------------------ reproducao
int xtream_e_id(const char *id);
// Builds the channel URL into `url`. Does not go to the network: it is just the registration + the id. 0
// when the id is not this module's or there is no registration.
int xtream_url(const char *id, char *url, unsigned n);

#endif
