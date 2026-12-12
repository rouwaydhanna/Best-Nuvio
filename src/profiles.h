// Account profiles.
//
// Everything the sync asks for carries `p_profile_id`. Without choosing a profile the app
// would always sync profile 1 — and in a family account that means
// showing someone else's list and, worse, WRITING their progress. That's why
// profiles come before any other surface.
//
// THE ACCOUNT OWNER is not necessarily who logged in: `get_sync_owner` returns the
// id of who actually owns the data (shared account). MEASURED: the RPC
// exists and responds with a raw JSON string with the uuid. Reading the addons table
// filters by THAT id, not by the token's `sub`.
#ifndef NV_PROFILES_H
#define NV_PROFILES_H

#define ACCOUNT_PROFILE_MAX 8

typedef struct {
  int  idx_;          // profile_index (1..n) — it's what goes in p_profile_id
  char name_str[64];
  char colorHex[10];      // avatar_color_hex, "#1E88E5"
  // MEASURED on this account: `avatar_url` comes NULL and the `avatar_id` ("avatar_lalo")
  // only becomes an image through the `avatars` table, which does NOT exist on this server
  // (PGRST205). That is: when there is no url, there is no photo to fetch — the
  // circle with the initial is the representation, not a patch.
  char avatarUrl[300];
  char avatarId[64];
  // profile_background_url: this profile's BACKGROUND art, from the same
  // `mapProfileRow` (section 1.5 of PLANO-CONTA-SYNC). It's what gives each profile
  // its own screen instead of a grid of colored circles. Like the avatar,
  // it's a URL downloaded by tex_cache — no person's art enters the package,
  // which is what the tools/arm.sh check exists to prevent.
  char bgUrl[300];
  int  primary;        // is_primary
  int  hasPin;          // veio de sync_pull_profile_locks
  // uses_primary_plugins: this profile READS profile 1's addons instead of having
  // its own. See profiles_active_addons().
  int  usesAddonsOfPrimary;
  int  usesPluginsOfPrimary;
} AccountProfile;

typedef struct {
  char id[64], name_str[64], category[32], colorHex[10], url[320];
} ProfileAvatar;

// Official catalog received during the sync; returns 0 until the network responds.
int profiles_avatars(ProfileAvatar *dst, int max);
void profiles_load_avatars(void);  // BLOCKS; don't call outside the draw thread
// Creates on the account through the same RPC as Enhanced. BLOCKS: call from a thread.
int profiles_create(const char *name_str, const char *avatarId, const char *colorHex);
// Updates an existing profile preserving the background, links and current avatar
// when avatarId/colorHex are NULL. BLOCKS: call from a thread.
int profiles_edit(int idx_, const char *name_str, const char *avatarId, const char *colorHex);
int profiles_set_pin(int idx_, const char *new_one, const char *current);
int profiles_remove_pin(int idx_, const char *current);

// Fetches the profiles and the owner. BLOCKS — call from the sync thread.
// Returns how many it found. Zero is NOT an error: a new account may have no profile
// created, and in that case the app operates with the implicit profile 1.
int profiles_pull(void);

int           profiles_n(void);
const AccountProfile *profiles_item(int i);
// The profile in effect, or NULL when the list hasn't arrived yet.
const AccountProfile *profiles_item_active(void);
const char   *profiles_owner(void);        // uuid from get_sync_owner; "" if it didn't come

// Active AccountProfile. Persisted to disk: re-choosing on every startup would be a
// question the app already knows how to answer.
int  profiles_active(void);                // profile_index; 1 quando nada escolhido
// The profile the ADDONS COME FROM: equal to profiles_active(), except when the
// profile inherits the primary's (uses_primary_plugins), and then it's 1.
int  profiles_active_addons(void);
int  profiles_active_plugins(void);
void profiles_set_active(int idx_);
// Reads from disk the active profile AND THE PROFILE LIST OF THE LAST SESSION. Call
// once at startup, before app_start.
//
// THE LIST IS ALSO CACHED, and not just the active index. Without it the choice screen
// has nothing to draw before the sync responds: it could only appear
// seconds later, ON TOP OF an already visible home — which is how it
// used to behave. With the cache it opens on the FIRST frame, with the right names and colors,
// and the sync only confirms. The file is the user's, lives in the data folder
// and goes away in profiles_forget() along with the rest.
void profiles_load_active(void);

// 1 when the choice screen has a REAL question to ask in this session.
//
// The rule, and the why of each line:
//   - no profile          -> 0. A new account operates with the implicit profile 1;
//                           asking would be a screen with no possible answer.
//                           Also holds for someone with NO account: without a session
//                           there is no list, so nothing appears.
//   - one profile, no PIN -> 0. A question with only one answer is not a question,
//                           and on a TV it costs a click on every launch.
//   - one profile WITH PIN -> 1. The lock exists precisely so the device
//                           doesn't open the profile by itself; skipping here would be turning it off.
//   - two or more         -> 1, ONCE PER SESSION. On a living-room TV whoever turns on the
//                           device today is not necessarily whoever turned it off
//                           yesterday, and silently inheriting yesterday's choice is
//                           exactly what makes the app record progress on the
//                           wrong profile.
//
// "Once per session" is what separates this from an obstacle: after choosing
// — or dismissing with Back — it returns 0 for the rest of the run, so
// going back to the home never reopens the question.
int  profiles_needs_choose(void);

// The SAME condition, WITHOUT the session flag: 1 when the current list
// offers no choice at all (zero profiles, or only one and it's unlocked).
//
// It exists because the screen is also opened ON PURPOSE by the menu's "trocar de perfil".
// There the session flag is already on, so asking
// profiles_needs_choose() would make the screen dismiss itself on the next
// frame. Two functions and not two copies of the rule: this one is the rule, and
// profiles_needs_choose() is it plus the flag.
int  profiles_no_choice(void);

// 1 when Back can dismiss the screen without an explicit choice: there is a profile
// saved from the previous session AND it isn't behind a PIN. Without this second
// condition Back would bypass the lock.
int  profiles_can_dismiss(void);

// Confirms the profile that was already saved, without rewriting the file. It's what
// Back does: ends this session's question keeping yesterday's answer.
void profiles_keep_active(void);

// Which SLOT (0..n-1 of the list, not the profile_index) the screen starts focusing: that of the
// active profile, or 0 when it's no longer on the list. Opening the screen with the
// cursor on the first profile would suggest that the choice was lost.
int  profiles_index_suggested(void);

// What the screen should do on pressing OK over slot `i`. It exists as a separate function
// — instead of an `if (p->hasPin)` inside the screen — because it's the rule
// that a test without SDL can prove.
typedef enum {
  PROFILE_ACTION_NOTHING = 0,   // a slot that doesn't exist
  PROFILE_ACTION_ENTER,     // pode entrar direto
  PROFILE_ACTION_PIN         // locked: ask for the PIN first
} ProfileAction;
ProfileAction profiles_action(int i);

// Validates the PIN of a locked profile. BLOCKS.
//
// THREE answers, and the third is why this isn't a boolean:
//    1  the server accepted
//    0  the server refused — the PIN is wrong
//   -1  couldn't ask (no network, or the server responded with an error)
//
// Merging -1 with 0 makes the TV without network say "PIN incorreto" to someone who typed the
// right PIN, and sends that person to try again forever.
int  profiles_verify_pin(int idx_, const char *pin);

// Forgets the profiles, the owner and the saved choice. Called on LOGOUT: keeping the
// choice would make the next account start by syncing the previous account's `p_profile_id`
// — that is, WRITING progress to the wrong profile.
void profiles_forget(void);

#endif
