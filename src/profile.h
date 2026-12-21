// Trakt profile and statistics screen.
//
// The module is deliberately "dumb" about the network: it receives a ready snapshot of
// data, keeps a copy and draws. This lets the app fetch Trakt in
// a worker without ever blocking the TV's SDL/GLES frame.
#ifndef NV_PROFILE_H
#define NV_PROFILE_H

#include <SDL2/SDL.h>
#include <stdint.h>

// FOUR, and not eight and six. The screen no longer scrolls: four highlight
// cards and four genre pills fit, and fetching more than is drawn only
// produces dead fields in the snapshot.
#define PROFILE_MAX_GENRES    4
#define PROFILE_MAX_HIGHLIGHTS  4
#define PROFILE_MAX_DAYS       42

typedef struct {
  char name_str[40];
  int  amount;
  uint32_t color;              // 0xRRGGBB; zero uses the screen's palette
} ProfileGenre;

typedef struct {
  char id[64];               // imdb/trakt/slug, returned without interpretation
  char title_text[128];
  char detail[96];          // ex.: "T2E3 · Solo" ou "Filme"
  char poster[768];
  char backdrop[768];
  int  plays;
  int  minutes;
} ProfileHighlight;

typedef struct {
  char name_str[96];
  char user[64];
  char avatar[768];
  char period[48];          // ex.: "SETEMBRO 2026"

  int minutes;
  int plays;
  int movies;
  int episodes;

  int streakCurrent;
  // streakAnterior WAS REMOVED: it was declared, zeroed by memset and never read
  // or written by anyone — neither the producer (trakt.c) nor the screen.
  int daysActiveMonth;
  int daysActiveYear;
  int firstDayWeek;     // 0=domingo..6=sabado
  int nDays;
  unsigned short activity[PROFILE_MAX_DAYS];

  int nGenres;
  ProfileGenre genres[PROFILE_MAX_GENRES];
  int nHighlights;
  ProfileHighlight highlights[PROFILE_MAX_HIGHLIGHTS];
  // Zero is the safe default for old producers. The monthly snapshot doesn't
  // prove yearly coverage or a streak that crosses the month boundary.
  int partial;
  int yearComplete;
  int streakComplete;
  char notice[160];
} ProfileData;

typedef enum {
  PROFILE_STATE_LOADING = 0,
  PROFILE_STATE_UPDATING,
  PROFILE_STATE_READY,
  PROFILE_STATE_STALE,
  PROFILE_STATE_ERROR,
  PROFILE_STATE_NO_ACTIVITY,
  PROFILE_STATE_PRIVATE,
  PROFILE_STATE_DISCONNECTED,
  PROFILE_STATE_UNAVAILABLE
} ProfileState;

// Opaque identifier of a selected work. The router resolves the item in the
// current catalog before opening the detail, without inventing metadata.
typedef struct {
  char id[64];
  char title_text[128];
} ProfileItemSelected;

int  profile_start(void);
void profile_end(void);

void profile_open(void);
// perfil_abrir_lateral / perfil_lateral / perfil_pediu_completo WERE REMOVED.
//
// They were the "Sua atividade" panel: a 776px card on the right, with "Fechar",
// "Atualizar" and "Ver perfil completo", opened by the BLUE key and by the
// "Perfil e Stats" menu item. Both paths now go straight to what they
// promised — BLUE opens the Salvos panel (saved_panel.h) and the menu item
// opens this full screen. With no caller, the side mode was dead code
// drawing a third state nobody reached anymore.
void profile_close(void);
int  profile_is_open(void);
int  profile_wants_quit(void);       // consumes the back request

// While loading, the screen preserves the structure with skeletons. A
// NULL snapshot/no activity produces the empty state, never invented numbers.
void profile_set_loading(int loading);
void profile_set_data(const ProfileData *data);
// Preserves the last snapshot when an update fails. Without a snapshot, OK
// asks for a retry. The caller does the network and consumes the flag below.
void profile_set_error(const char *message);
void profile_set_state(ProfileState state, const char *message);
ProfileState profile_state(void);
int  profile_asked_update(void);

void profile_event(const SDL_Event *e);
void profile_update(float dt, Uint32 now);
void profile_draw(Uint32 now);

// Returns 1 once after OK on a highlight. `saida`, if not NULL, receives a stable
// copy of the item so the app can open details without depending on internal storage.
int profile_item_selected(ProfileHighlight *out2);

#endif
