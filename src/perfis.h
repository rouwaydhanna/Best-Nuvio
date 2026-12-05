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
#ifndef NV_PERFIS_H
#define NV_PERFIS_H

#define CONTA_PERFIL_MAX 8

typedef struct {
  int  indice;          // profile_index (1..n) — it's what goes in p_profile_id
  char nome[64];
  char corHex[10];      // avatar_color_hex, "#1E88E5"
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
  char fundoUrl[300];
  int  primario;        // is_primary
  int  temPin;          // veio de sync_pull_profile_locks
  // uses_primary_plugins: this profile READS profile 1's addons instead of having
  // its own. See perfis_ativo_addons().
  int  usaAddonsDoPrimario;
  int  usaPluginsDoPrimario;
} ContaPerfil;

typedef struct {
  char id[64], nome[64], categoria[32], corHex[10], url[320];
} PerfilAvatar;

// Official catalog received during the sync; returns 0 until the network responds.
int perfis_avatares(PerfilAvatar *dst, int max);
void perfis_carregar_avatares(void);  // BLOCKS; don't call outside the draw thread
// Creates on the account through the same RPC as Enhanced. BLOCKS: call from a thread.
int perfis_criar(const char *nome, const char *avatarId, const char *corHex);
// Updates an existing profile preserving the background, links and current avatar
// when avatarId/corHex are NULL. BLOCKS: call from a thread.
int perfis_editar(int indice, const char *nome, const char *avatarId, const char *corHex);
int perfis_definir_pin(int indice, const char *novo, const char *atual);
int perfis_remover_pin(int indice, const char *atual);

// Fetches the profiles and the owner. BLOCKS — call from the sync thread.
// Returns how many it found. Zero is NOT an error: a new account may have no profile
// created, and in that case the app operates with the implicit profile 1.
int perfis_puxar(void);

int           perfis_n(void);
const ContaPerfil *perfis_item(int i);
// The profile in effect, or NULL when the list hasn't arrived yet.
const ContaPerfil *perfis_item_ativo(void);
const char   *perfis_dono(void);        // uuid from get_sync_owner; "" if it didn't come

// Active ContaPerfil. Persisted to disk: re-choosing on every startup would be a
// question the app already knows how to answer.
int  perfis_ativo(void);                // profile_index; 1 quando nada escolhido
// The profile the ADDONS COME FROM: equal to perfis_ativo(), except when the
// profile inherits the primary's (uses_primary_plugins), and then it's 1.
int  perfis_ativo_addons(void);
int  perfis_ativo_plugins(void);
void perfis_definir_ativo(int indice);
// Reads from disk the active profile AND THE PROFILE LIST OF THE LAST SESSION. Call
// once at startup, before app_iniciar.
//
// THE LIST IS ALSO CACHED, and not just the active index. Without it the choice screen
// has nothing to draw before the sync responds: it could only appear
// seconds later, ON TOP OF an already visible home — which is how it
// used to behave. With the cache it opens on the FIRST frame, with the right names and colors,
// and the sync only confirms. The file is the user's, lives in the data folder
// and goes away in perfis_esquecer() along with the rest.
void perfis_carregar_ativo(void);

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
int  perfis_precisa_escolher(void);

// The SAME condition, WITHOUT the session flag: 1 when the current list
// offers no choice at all (zero profiles, or only one and it's unlocked).
//
// It exists because the screen is also opened ON PURPOSE by the menu's "trocar de perfil".
// There the session flag is already on, so asking
// perfis_precisa_escolher() would make the screen dismiss itself on the next
// frame. Two functions and not two copies of the rule: this one is the rule, and
// perfis_precisa_escolher() is it plus the flag.
int  perfis_sem_escolha(void);

// 1 when Back can dismiss the screen without an explicit choice: there is a profile
// saved from the previous session AND it isn't behind a PIN. Without this second
// condition Back would bypass the lock.
int  perfis_pode_dispensar(void);

// Confirms the profile that was already saved, without rewriting the file. It's what
// Back does: ends this session's question keeping yesterday's answer.
void perfis_manter_ativo(void);

// Which SLOT (0..n-1 of the list, not the profile_index) the screen starts focusing: that of the
// active profile, or 0 when it's no longer on the list. Opening the screen with the
// cursor on the first profile would suggest that the choice was lost.
int  perfis_indice_sugerido(void);

// What the screen should do on pressing OK over slot `i`. It exists as a separate function
// — instead of an `if (p->temPin)` inside the screen — because it's the rule
// that a test without SDL can prove.
typedef enum {
  PERFIL_ACAO_NADA = 0,   // a slot that doesn't exist
  PERFIL_ACAO_ENTRAR,     // pode entrar direto
  PERFIL_ACAO_PIN         // locked: ask for the PIN first
} PerfilAcao;
PerfilAcao perfis_acao(int i);

// Validates the PIN of a locked profile. BLOCKS.
//
// THREE answers, and the third is why this isn't a boolean:
//    1  the server accepted
//    0  the server refused — the PIN is wrong
//   -1  couldn't ask (no network, or the server responded with an error)
//
// Merging -1 with 0 makes the TV without network say "PIN incorreto" to someone who typed the
// right PIN, and sends that person to try again forever.
int  perfis_verificar_pin(int indice, const char *pin);

// Forgets the profiles, the owner and the saved choice. Called on LOGOUT: keeping the
// choice would make the next account start by syncing the previous account's `p_profile_id`
// — that is, WRITING progress to the wrong profile.
void perfis_esquecer(void);

#endif
