#include "profile_picker.h"
#include "lang.h"
#include "profiles.h"
#include "sync.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "live_color.h"
#include "gif.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "session.h"
#include "extras.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdatomic.h>

// --- MEASURES ----------------------------------------------------------------
//
// ONE ROW, never a grid. The 4x4 grid that was here forced the D-pad to
// have four directions on a screen whose question is linear ("which of these?"), and with
// 5 profiles left an orphan alone on the second row. In a row UP and
// DOWN stay free — and that's why the PIN keypad can be born below
// without competing for a key with anything.
//
// The row includes the "Adicionar" card when there is room. The limit of six
// follows the Enhanced app; creation uses the same sync RPC.
#define PS_MAX_PROFILES      6
#define PS_AV_MAX      228.0f
#define PS_AV_MIN      152.0f
#define PS_WILL_MAX     128.0f
#define PS_WILL_MIN      56.0f
#define PS_TITLE_Y     278.0f
#define PS_SUB_Y        392.0f
#define PS_QUEUE_Y       500.0f
#define PS_NAME_GAP      28.0f
#define PS_HINT_Y       970.0f
#define PS_BRAND_W      430.0f
#define PS_BRAND_H      (PS_BRAND_W * 344.0f / 1085.0f)
#define PS_BRAND_X      ((NV_SCREEN_W - PS_BRAND_W) * 0.5f)
#define PS_BRAND_Y      102.0f

// --- PIN ---------------------------------------------------------------------
//
// 3x4 keypad, in phone order. What was here was 5 columns with 12
// keys: the last two (delete and OK) were left alone on a third row
// pushed to the left, and the eye looked for the OK in the wrong corner every time.
#define PS_PIN_MAX       8
#define PS_KEY        96.0f
#define PS_KEY_GAP    18.0f
#define PS_KEY_COLS       3
#define PS_KEY_LINES       4
#define PS_PIN_ERASE       9
#define PS_PIN_ZERO        10
#define PS_PIN_OK          11
#define PS_POINT        22.0f    // diameter of the dot that masks a digit
#define PS_POINT_STEP  40.0f

static int focus;
static int done2, quit, repeat;
static int infoAdd;
static int editorIndex;
static int optionsProfile, optionsFocus;
static char editorName[64];
static ProfileAvatar editorAvatars[64];
static int editorN, editorCategory, editorFiltered[64], editorRowN;
static int editorFocusAvatar, editorSelected = -1, editorSection, editorKey;
static int creating, errorCreate;
static _Atomic int resultCreate;
static pthread_t threadCreate;
static pthread_t threadAvatars;
static _Atomic int avatarsLoaded;
static const char *const editorCats[] =
  { "All", "Animals", "Linear", "Originals", "Portraits", "Sketches" };
static const char *const editorCatIds[] =
  { "", "animals", "linear", "originals", "portraits", "sketches" };
static const char *const editorKeys = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static int modeManage;
static int modeSwapManual;
static int awaitsSilenceOk;
static Uint32 lastOkOfMenu;
#define PS_OK_REST_MS 250u
static float animFocus[ACCOUNT_PROFILE_MAX + 1];
static float animEntry;        // 0..1: the screen rises and appears just once
static float animPin;            // 0..1: the veil and the PIN keypad
static float bgR = .80f, bgG = .12f, bgB = .09f;

// Estado do PIN: -1 = nenhum perfil pedindo PIN.
static int pinOf = -1;
// 0 desbloquear, 1 criar, 2 trocar, 3 remover.
static int pinOp, pinConfirming;
static char pinNew[5], pinPrev[5];
static char pin[PS_PIN_MAX + 1];
static int pinFocus;              // indice na grade 3x4; ver PS_PIN_*
static int pinWrong, pinNet;
static pthread_t threadPin;
static int verifying;
static _Atomic int resultPin; // 0 pendente, 1 ok, -1 PIN incorreto, -2 rede
static _Atomic unsigned pinGen;
typedef struct { unsigned gen; int slot, idx_; char value[PS_PIN_MAX + 1]; } PinTask;

static int colorOf(const char *hex, float *r, float *g, float *b) {
  unsigned v = 0;
  if (!hex || hex[0] != '#' || strlen(hex) < 7) return 0;
  if (sscanf(hex + 1, "%6x", &v) != 1) return 0;
  *r = ((v >> 16) & 255) / 255.0f;
  *g = ((v >> 8) & 255) / 255.0f;
  *b = (v & 255) / 255.0f;
  return 1;
}

// The account color may come too dark to be seen against the #0D0D0D of the
// background (MEASURED: there are profiles with #1A1A1A on the server). Without a
// luminance floor, the avatar of those profiles vanishes and the screen shows a hole in place
// of the person. Lightens proportionally, preserving the hue.
static void colorReadable(float *r, float *g, float *b) {
  float lum = 0.2126f * *r + 0.7152f * *g + 0.0722f * *b;
  if (lum >= 0.16f) return;
  { float k = lum > 0.001f ? 0.16f / lum : 0.0f;
    if (k > 6.0f) k = 6.0f;
    *r = anim_clamp(*r * k + 0.10f, 0.0f, 1.0f);
    *g = anim_clamp(*g * k + 0.10f, 0.0f, 1.0f);
    *b = anim_clamp(*b * k + 0.10f, 0.0f, 1.0f); }
}

// First CHARACTER, not first byte: "Álvaro" has two bytes in the first
// letter and cutting at the byte produces an invalid glyph.
static void initialOf(const char *name_str, char *dst, size_t size) {
  size_t z = 1;
  if (size < 5) { if (size) dst[0] = 0; return; }
  if (!name_str || !name_str[0]) { dst[0] = '?'; dst[1] = 0; return; }
  while (z < 4 && (name_str[z] & 0xc0) == 0x80) z++;
  memcpy(dst, name_str, z);
  dst[z] = 0;
}

static float diameter(int m) {
  float util = NV_SCREEN_W - 2.0f * NV_MARGIN_X;
  float d, will;
  if (m <= 0) return PS_AV_MAX;
  will = m <= 4 ? PS_WILL_MAX : PS_WILL_MIN;
  d = (util - (float)(m - 1) * will) / (float)m;
  return anim_clamp(d, PS_AV_MIN, PS_AV_MAX);
}

static float willOf(int m, float d) {
  (void)d;
  return m <= 4 ? PS_WILL_MAX : PS_WILL_MIN;
}

static int hasAdd(int m) { return m > 0 && m < PS_MAX_PROFILES; }

static void editorFilter(void) {
  editorRowN = 0;
  for (int i = 0; i < editorN; i++) {
    if (!editorCategory || !strcmp(editorAvatars[i].category,editorCatIds[editorCategory]))
      editorFiltered[editorRowN++] = i;
  }
  if (editorFocusAvatar >= editorRowN) editorFocusAvatar = editorRowN ? editorRowN-1 : 0;
}

static void *threadLoadAvatars(void *u) {
  (void)u;
  profiles_load_avatars();
  atomic_store(&avatarsLoaded,1);
  return NULL;
}

static void editorOpen(int idx_) {
  const AccountProfile *p = NULL;
  infoAdd = 1;
  editorIndex = idx_;
  editorName[0] = 0;
  for (int i = 0; i < profiles_n(); i++)
    if (profiles_item(i)->idx_ == idx_) p = profiles_item(i);
  if (p) snprintf(editorName, sizeof editorName, "%s", p->name_str);
  editorN = profiles_avatars(editorAvatars,64);
  editorCategory = editorFocusAvatar = editorKey = editorSection = 0;
  editorSelected = -1;
  creating = errorCreate = 0;
  atomic_store(&avatarsLoaded,editorN > 0);
  atomic_store(&resultCreate,0);
  editorFilter();
  if (!editorN && pthread_create(&threadAvatars,NULL,threadLoadAvatars,NULL) == 0)
    pthread_detach(threadAvatars);
  SDL_StartTextInput();
}

typedef struct { char name_str[64], avatarId[64], colorHex[10]; int idx_; } CreateTask;
static void *threadCreateProfile(void *u) {
  CreateTask *t = u;
  int idx_ = t->idx_
    ? profiles_edit(t->idx_,t->name_str,t->avatarId[0]?t->avatarId:NULL,
                   t->colorHex[0]?t->colorHex:NULL)
    : profiles_create(t->name_str,t->avatarId,t->colorHex);
  free(t);
  atomic_store(&resultCreate,idx_ > 0 ? idx_ : -1);
  return NULL;
}

static void editorAppend(const char *s) {
  size_t n = strlen(editorName), z = s ? strlen(s) : 0;
  if (z && n+z < sizeof editorName) memcpy(editorName+n,s,z+1);
}

static void editorEvent(SDL_Keycode k) {
  if (creating) return;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK) {
    SDL_StopTextInput(); infoAdd = 0; return;
  }
  if (k == SDLK_BACKSPACE && editorSection == 0) {
    size_t z = strlen(editorName);
    if (z) {
      do { z--; } while (z && ((unsigned char)editorName[z] & 0xc0) == 0x80);
      editorName[z] = 0;
    }
    return;
  }
  if (k == SDLK_UP) {
    if (editorSection == 0) { if (editorKey >= 6) editorKey -= 6; else editorSection = 4; }
    else if (editorSection == 1) editorSection = 3;
    else if (editorSection == 2) {
      if (editorFocusAvatar >= 4) editorFocusAvatar -= 4; else editorSection = 1;
    } else if (editorSection == 3) editorSection = 2;
    else editorSection = 0;
    return;
  }
  if (k == SDLK_DOWN) {
    if (editorSection == 0) {
      if (editorKey + 6 < 28) editorKey += 6; else editorSection = 4;
    } else if (editorSection == 1) editorSection = 2;
    else if (editorSection == 2) {
      if (editorFocusAvatar + 4 < editorRowN) editorFocusAvatar += 4;
      else editorSection = 3;
    } else if (editorSection == 3) editorSection = 4;
    else editorSection = 0;
    return;
  }
  if (k == SDLK_LEFT) {
    if (editorSection == 0) { if (editorKey % 6) editorKey--; }
    else if (editorSection == 1) {
      if (editorCategory) { editorCategory--; editorFilter(); }
      else editorSection = 0;
    } else if (editorSection == 2) {
      if (editorFocusAvatar % 4) editorFocusAvatar--; else editorSection = 0;
    } else if (editorSection == 3) editorSection = 4;
    else editorSection = 0;
    return;
  }
  if (k == SDLK_RIGHT) {
    if (editorSection == 0) { if (editorKey % 6 < 5 && editorKey < 27) editorKey++; else editorSection = 1; }
    else if (editorSection == 1) {
      if (editorCategory < 5) { editorCategory++; editorFilter(); }
    } else if (editorSection == 2) {
      if (editorFocusAvatar % 4 < 3 && editorFocusAvatar+1 < editorRowN) editorFocusAvatar++;
    } else if (editorSection == 4) editorSection = 3;
    return;
  }
  if (k != SDLK_RETURN && k != SDLK_KP_ENTER && k != SDLK_SPACE) return;
  if (editorSection == 0) {
    if (editorKey < 26) {
      char c[2] = { editorKeys[editorKey],0 }; editorAppend(c);
    } else if (editorKey == 26) editorAppend(" ");
    else { size_t z = strlen(editorName);
      if (z) { do { z--; } while (z && ((unsigned char)editorName[z] & 0xc0) == 0x80);
        editorName[z] = 0; } }
  } else if (editorSection == 2 && editorRowN) {
    editorSelected = editorFiltered[editorFocusAvatar];
  } else if (editorSection == 4) {
    SDL_StopTextInput(); infoAdd = 0;
  } else if (editorSection == 3) {
    CreateTask *t;
    size_t z = strlen(editorName);
    while (z && editorName[z-1] == ' ') editorName[--z] = 0;
    if (!z) { errorCreate = 2; return; }
    t = calloc(1,sizeof *t);
    if (!t) { errorCreate = 1; return; }
    snprintf(t->name_str,sizeof t->name_str,"%s",editorName);
    t->idx_ = editorIndex;
    if (editorSelected >= 0) {
      ProfileAvatar *av = &editorAvatars[editorSelected];
      snprintf(t->avatarId,sizeof t->avatarId,"%s",av->id);
      snprintf(t->colorHex,sizeof t->colorHex,"%s",av->colorHex);
    }
    if (!t->idx_ && !t->colorHex[0]) snprintf(t->colorHex,sizeof t->colorHex,"#1E88E5");
    creating = 1; errorCreate = 0;
    if (pthread_create(&threadCreate,NULL,threadCreateProfile,t) == 0) pthread_detach(threadCreate);
    else { free(t); creating = 0; errorCreate = 1; }
  }
}

void profile_picker_start(void) {
  int i;
  modeManage = modeSwapManual = 0;
  awaitsSilenceOk = 0;
  optionsProfile = optionsFocus = editorIndex = 0;
  done2 = quit = repeat = infoAdd = 0;
  editorN = creating = errorCreate = 0;
  pinOf = -1;
  pinOp = pinConfirming = 0;
  pinNew[0] = pinPrev[0] = 0;
  pin[0] = 0;
  pinFocus = PS_PIN_OK;
  pinWrong = 0;
  pinNet = 0;
  verifying = 0;
  animEntry = 0.0f;
  animPin = 0.0f;
  atomic_fetch_add(&pinGen, 1);
  atomic_store(&resultPin, 0);
  // The cursor is born on the active profile. The rule lives in profiles.c because it's what
  // a test without SDL can prove.
  focus = profiles_index_suggested();
  for (i = 0; i <= ACCOUNT_PROFILE_MAX; i++) animFocus[i] = (i == focus) ? 1.0f : 0.0f;
  { const AccountProfile *p = profiles_item(focus);
    if (p) colorOf(p->colorHex, &bgR, &bgG, &bgB); }
}

void profile_picker_start_manage(void) {
  profile_picker_start();
  modeManage = 1;
}

void profile_picker_start_swap(void) {
  profile_picker_start();
  modeSwapManual = 1;
  // The menu opens this screen while the long OK is still pressed. Some
  // TVs repeat KEYDOWN/KEYUP in pairs: the release alone doesn't distinguish a new press.
  // Waiting for an interval without OK keeps the profile that is born focused from being confirmed.
  awaitsSilenceOk = 1;
  lastOkOfMenu = SDL_GetTicks();
}

static void choose(int i);
void profile_picker_start_swap_to(int slot) {
  profile_picker_start_swap();
  if (!profiles_item(slot)) return;
  focus = slot;
  for (int i = 0; i <= ACCOUNT_PROFILE_MAX; i++)
    animFocus[i] = i == slot ? 1.0f : 0.0f;
  choose(slot);
}

int profile_picker_mode_manage(void) { return modeManage; }

static void *threadVerify(void *u) {
  PinTask *t = u;
  // The verification lives in profiles.c, the only place that builds the RPC body.
  // There was a second copy here with snprintf, and it didn't escape the PIN:
  // a typed quote broke the JSON and the server refused everything.
  // Three answers: 1 accepted, 0 refused, -1 couldn't ask. The last
  // case becomes -2 here (this screen's "no connection" code), and not -1: saying
  // "PIN incorreto" to someone without network is blaming the person for the device's error.
  int v = profiles_verify_pin(t->idx_, t->value);
  // The PIN leaves memory as soon as it's no longer needed. There is no log of it
  // anywhere in this file, and there must never be.
  memset(t->value, 0, sizeof t->value);
  if (t->gen == atomic_load(&pinGen) && pinOf == t->slot && verifying)
    atomic_store(&resultPin, v > 0 ? 1 : (v < 0 ? -2 : -1));
  free(t);
  return NULL;
}

typedef struct {
  unsigned gen;
  int slot, idx_, op;
  char new_one[5], current[5];
} PinSaveTask;

static void *threadSavePin(void *u) {
  PinSaveTask *t = u;
  int ok = t->op == 3
    ? profiles_remove_pin(t->idx_, t->current)
    : profiles_set_pin(t->idx_, t->new_one, t->current);
  if (t->gen == atomic_load(&pinGen) &&
      pinOf == t->slot && verifying)
    atomic_store(&resultPin, ok ? 1 : -2);
  memset(t, 0, sizeof *t);
  free(t);
  return NULL;
}

static void savePin(void) {
  const AccountProfile *p = profiles_item(pinOf);
  PinSaveTask *t;
  if (!p) return;
  t = calloc(1, sizeof *t);
  if (!t) { pinNet = 1; return; }
  t->gen = atomic_load(&pinGen);
  t->slot = pinOf;
  t->idx_ = p->idx_;
  t->op = pinOp;
  snprintf(t->new_one, sizeof t->new_one, "%s", pinNew);
  snprintf(t->current, sizeof t->current, "%s", pinPrev);
  verifying = 1;
  pinNet = pinWrong = 0;
  atomic_store(&resultPin, 0);
  if (pthread_create(&threadPin, NULL, threadSavePin, t) == 0) pthread_detach(threadPin);
  else { memset(t, 0, sizeof *t); free(t); verifying = 0; pinNet = 1; }
}

static void choose(int i) {
  const AccountProfile *p = profiles_item(i);
  switch (profiles_action(i)) {
    case PROFILE_ACTION_PIN:
      pinOf = i; pin[0] = 0; pinFocus = PS_PIN_OK; pinWrong = pinNet = 0;
      return;
    case PROFILE_ACTION_ENTER:
      if (p) profiles_set_active(p->idx_);
      done2 = 1;
      return;
    default:
      return;
  }
}

static void eventPin(SDL_Keycode k) {
  if (verifying) {
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE) {
      atomic_fetch_add(&pinGen, 1); atomic_store(&resultPin, 0);
      verifying = 0; pinNet = 0; pinWrong = 0;
      memset(pinNew, 0, sizeof pinNew);
      memset(pinPrev, 0, sizeof pinPrev);
      pinConfirming = 0;
      pinOf = -1;
    }
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE) {
    if (pin[0]) { pin[strlen(pin) - 1] = 0; pinWrong = pinNet = 0; }
    else {
      pinOf = -1;
      pinNew[0] = pinPrev[0] = 0;
      pinConfirming = pinOp = 0;
    }
    return;
  }
  if (k == SDLK_LEFT)  { if (pinFocus % PS_KEY_COLS > 0) pinFocus--; return; }
  if (k == SDLK_RIGHT) { if (pinFocus % PS_KEY_COLS < PS_KEY_COLS - 1) pinFocus++; return; }
  if (k == SDLK_UP)    { if (pinFocus >= PS_KEY_COLS) pinFocus -= PS_KEY_COLS; return; }
  if (k == SDLK_DOWN)  { if (pinFocus + PS_KEY_COLS < PS_KEY_COLS * PS_KEY_LINES)
                           pinFocus += PS_KEY_COLS; return; }
  if (k != SDLK_RETURN && k != SDLK_KP_ENTER) return;

  if (pinFocus == PS_PIN_ERASE) { if (pin[0]) pin[strlen(pin) - 1] = 0; return; }
  if (pinFocus == PS_PIN_OK) {
    PinTask *t;
    const AccountProfile *p = profiles_item(pinOf);
    if (!pin[0]) return;
    if (pinOp) {
      if (strlen(pin) != 4) { pinWrong = 3; return; }
      if (pinOp >= 2 && !pinPrev[0]) {
        snprintf(pinPrev, sizeof pinPrev, "%s", pin);
        memset(pin, 0, sizeof pin);
        if (pinOp == 3) savePin();
        return;
      }
      if (!pinConfirming) {
        snprintf(pinNew, sizeof pinNew, "%s", pin);
        memset(pin, 0, sizeof pin);
        pinConfirming = 1;
        return;
      }
      if (strcmp(pinNew, pin)) {
        memset(pin, 0, sizeof pin);
        memset(pinNew, 0, sizeof pinNew);
        pinConfirming = 0;
        pinWrong = 2;
        return;
      }
      memset(pin, 0, sizeof pin);
      savePin();
      return;
    }
    t = malloc(sizeof *t);
    if (!t || !p) { free(t); pinNet = 1; return; }
    t->gen = atomic_load(&pinGen); t->slot = pinOf; t->idx_ = p->idx_;
    snprintf(t->value, sizeof t->value, "%s", pin);
    verifying = 1;
    pinWrong = pinNet = 0;
    atomic_store(&resultPin, 0);
    // Verifying BLOCKS (a trip to the server). On a thread, so the screen doesn't
    // freeze for a second on every attempt.
    if (pthread_create(&threadPin, NULL, threadVerify, t) == 0) pthread_detach(threadPin);
    else { memset(t->value, 0, sizeof t->value); free(t); verifying = 0; pinNet = 1; }
    return;
  }
  { size_t z = strlen(pin);
    int digit = (pinFocus == PS_PIN_ZERO) ? 0 : pinFocus + 1;
    if (z < PS_PIN_MAX) { pin[z] = (char)('0' + digit); pin[z + 1] = 0; } }
}

void profile_picker_event(const SDL_Event *e) {
  SDL_Keycode k;
  int m = profiles_n();
  if (awaitsSilenceOk &&
      (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP)) {
    SDL_Keycode ok = e->key.keysym.sym;
    if (ok == SDLK_RETURN || ok == SDLK_KP_ENTER) {
      Uint32 now = SDL_GetTicks();
      if (e->type == SDL_KEYUP ||
          now - lastOkOfMenu < PS_OK_REST_MS) {
        lastOkOfMenu = now;
        return;
      }
      awaitsSilenceOk = 0;
    } else if (e->type == SDL_KEYDOWN) awaitsSilenceOk = 0;
  }
  if (e->type == SDL_KEYUP) return;
  if (infoAdd && e->type == SDL_TEXTINPUT) {
    editorAppend(e->text.text); return;
  }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (pinOf >= 0) { eventPin(k); return; }
  if (infoAdd) {
    editorEvent(k);
    return;
  }
  if (optionsProfile) {
    const AccountProfile *p = profiles_item(focus);
    int total = p && p->hasPin ? 3 : 2;
    if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) {
      optionsProfile = 0; return;
    }
    if (k == SDLK_UP && optionsFocus > 0) optionsFocus--;
    else if (k == SDLK_DOWN && optionsFocus < total - 1) optionsFocus++;
    else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && p) {
      optionsProfile = 0;
      if (optionsFocus == 0) editorOpen(p->idx_);
      else {
        pinOf = focus;
        pinOp = optionsFocus == 2 ? 3 : (p->hasPin ? 2 : 1);
        pin[0] = pinNew[0] = pinPrev[0] = 0;
        pinConfirming = pinWrong = pinNet = 0;
        pinFocus = PS_PIN_OK;
      }
    }
    return;
  }

  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) { quit = 1; return; }
  // With the list on screen, OK chooses. Without it (network down), OK is the only
  // action that makes sense: try again.
  if (m == 0 && sync_state() == SYNC_FAILED &&
      (k == SDLK_RETURN || k == SDLK_KP_ENTER)) { repeat = 1; return; }
  if (k == SDLK_RIGHT) { if (focus < m - 1 + hasAdd(m)) focus++; }
  else if (k == SDLK_LEFT) { if (focus > 0) focus--; }
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (focus == m && hasAdd(m)) editorOpen(0);
    else if (modeManage && focus < m) { optionsProfile = 1; optionsFocus = 0; }
    else choose(focus);
  }
}

void profile_picker_update(float dt, Uint32 now) {
  int i, reduced = settings_animations_reduced();
  (void)now;

  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.05f) dt = 0.05f;

  if (infoAdd) {
    int result = atomic_exchange(&resultCreate,0);
    if (!editorN) { editorN = profiles_avatars(editorAvatars,64); editorFilter(); }
    if (creating && result) {
      creating = 0;
      if (result > 0) {
        for (int i = 0; i < profiles_n(); i++) {
          const AccountProfile *p = profiles_item(i);
          if (p && p->idx_ == result) { focus = i; break; }
        }
        SDL_StopTextInput();
        infoAdd = 0;
      } else errorCreate = 1;
    }
  }

  animEntry = anim_reduced(anim_spring(animEntry, 1.0f, dt, NV_SPRING_SCREEN),
                              1.0f, reduced);
  animPin = anim_reduced(anim_spring(animPin, pinOf >= 0 ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN),
                          pinOf >= 0 ? 1.0f : 0.0f, reduced);
  { const AccountProfile *p = profiles_item(focus);
    float r=bgR, g=bgG, b=bgB;
    LiveColorPalette pal;
    if (p) {
      colorOf(p->colorHex,&r,&g,&b);
      // The image decides the gradient as soon as its texture finishes loading.
      // The color configured in the profile serves as a fallback during loading.
      if (p->avatarUrl[0] && live_color_palette(p->avatarUrl,&pal) && pal.ok) {
        r=pal.accent[0]; g=pal.accent[1]; b=pal.accent[2];
      }
      bgR = anim_reduced(anim_spring(bgR,r,dt,NV_SPRING_SCREEN),r,reduced);
      bgG = anim_reduced(anim_spring(bgG,g,dt,NV_SPRING_SCREEN),g,reduced);
      bgB = anim_reduced(anim_spring(bgB,b,dt,NV_SPRING_SCREEN),b,reduced);
    }
  }
  for (i = 0; i <= ACCOUNT_PROFILE_MAX; i++) {
    float target = (i == focus && pinOf < 0) ? 1.0f : 0.0f;
    animFocus[i] = anim_spring(animFocus[i], target, dt,
                            target > animFocus[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    if (reduced) animFocus[i] = target;
  }

  { int result = atomic_load(&resultPin);
  if (verifying && result) {
    atomic_store(&resultPin, 0);
    verifying = 0;
    if (result == 1) {
      if (pinOp) {
        pinOf = -1;
        pinOp = pinConfirming = 0;
        memset(pinNew, 0, sizeof pinNew);
        memset(pinPrev, 0, sizeof pinPrev);
        memset(pin, 0, sizeof pin);
      } else {
        const AccountProfile *p = profiles_item(pinOf);
        // The profile only changes after the server verifies the PIN.
        if (p) profiles_set_active(p->idx_);
        memset(pin, 0, sizeof pin);
        pinOf = -1;
        done2 = 1;
      }
    } else if (result == -2) {
      pinNet = 1;
      memset(pin, 0, sizeof pin);
      if (pinOp) {
        memset(pinNew, 0, sizeof pinNew);
        memset(pinPrev, 0, sizeof pinPrev);
        pinConfirming = 0;
      }
    } else {
      pinWrong = 1;
      memset(pin, 0, sizeof pin);
    }
  }
  }
  if (focus >= profiles_n() + hasAdd(profiles_n()))
    focus = profiles_n() > 0 ? profiles_n() - 1 + hasAdd(profiles_n()) : 0;

  // DO NOT conclude while the cycle that FETCHES the profiles is still running AND the
  // list is still empty.
  //
  // The defect this fixes: app.c switches to this screen right after
  // calling sync_start(), which is asynchronous. On the first frame profiles_n() is 0
  // because the response hasn't arrived — and "0 profiles" is indistinguishable from "a
  // single-person account". The screen dismissed itself BEFORE existing, and an
  // account of two people fell onto profile 1 silently: the app synced and
  // WROTE progress to the wrong profile, never asking.
  //
  // With the disk cache the list usually exists on the first frame, and then the
  // screen is already useful while the cycle confirms — that's why the guard also looks at
  // profiles_n(), and not only at the sync state.
  if (sync_state() == SYNC_RUNNING && profiles_n() == 0) return;

  // Once the cycle is finished, "none or one unlocked" is a real answer: go
  // straight on. A network error never equals "an account without profiles", so only
  // with SYNC_READY. The question is profiles_no_choice() and not
  // profiles_needs_choose(): this screen is also opened ON PURPOSE by the menu's
  // "trocar de perfil", and there the session flag is already on — the
  // screen would close itself on the next frame.
  if (!modeManage && !modeSwapManual && !infoAdd && sync_state() == SYNC_READY &&
      profiles_no_choice() && pinOf < 0) done2 = 1;
}

int profile_picker_wants_quit(void) { int v=quit; quit=0; return v; }
int profile_picker_asked_repeat(void) { int v=repeat; repeat=0; return v; }
void profile_picker_resume_active(void) {
  // Back only gets here after profiles_can_dismiss(): there is a saved
  // profile and it isn't protected by a PIN. It's the same conclusion as an
  // explicit choice, so Home and the trailer don't stay in an
  // intermediate state after keeping the previous profile.
  done2 = 1;
}

// --- DESENHO -----------------------------------------------------------------

// GIF ON THE AVATAR (issue #45). The profile photo can be a .gif uploaded by the
// account, and until now it became the first still image — every file goes
// through the ONE-frame decoder. Only the focused profile animates (gif.c holds
// ONE animation at a time) and only on Tizen: on webOS gif_texture returns 0 and the
// still photo stays, the same rule as the collection covers (#29).
static const AccountProfile *gifOwner;
static int    gifAnimate = -1;
static GLuint gifTex;

// The profile circle: dark socket, the account color on top and, when there is one,
// the photo. Three layers and not one because the color has to DIM outside focus
// without becoming a black hole over the background art — the socket is what guarantees
// the dimming is the same with art and without art.
static void disk(GfxRect a, const AccountProfile *p, float f, float alpha,
                  int focused) {
  float cr = 0.12f, cg = 0.53f, cb = 0.90f;
  float live = 0.86f + 0.14f * f;
  GLuint photo;
  int emGif = 0;
  colorOf(p->colorHex, &cr, &cg, &cb);
  colorReadable(&cr, &cg, &cb);
  gfx_rect(a, 0, GFX_DISK, 0, 0, 0, 0, 0.09f, 0.09f, 0.10f, alpha);
  gfx_rect(a, 0, GFX_DISK, 0, 0, 0, 0, cr, cg, cb, live * alpha);
  photo = p->avatarUrl[0] ? tex_get_larg(p->avatarUrl, a.w) : 0;
  if (focused && gif_can_animate() && !settings_animations_reduced()
      && p->avatarUrl[0] && strstr(p->avatarUrl, ".gif")) {
    // The file is requested on every frame in which this profile is the focus — outside
    // it no download starts (see the gif_can_animate note in gif.h).
    const char *fpath = tex_file(p->avatarUrl);
    if (gifOwner != p) { gifOwner = p; gifAnimate = -1; gifTex = 0; gif_stop(); }
    if (gifAnimate < 0 && fpath) gifAnimate = gif_animated(fpath);
    if (fpath && gifAnimate > 0) {
      // On every draw: the clock is gif.c's, and with no overdue frame the call
      // uploads nothing (1.4.7; the 67 ms step pinned the GIF to 15 fps).
      GLuint m = gif_texture(fpath, (int)a.w);
      if (m) gifTex = m;
      if (gifTex) { photo = gifTex; emGif = 1; }
    }
  }
  if (photo) {
    // The GIF comes in its own proportion: the recorded aspect is the still photo's,
    // which doesn't hold for the animated frame. Zero lets the frame decide.
    gfx_tex_aspect_current = emGif ? 0 : tex_aspect(p->avatarUrl);
    gfx_rect(a, photo, GFX_AVATAR, 0, 0, 0, 0, 1, 1, 1, live * alpha);
    gfx_tex_aspect_current = 0;
  } else {
    char ini[8];
    TxtLine l;
    initialOf(p->name_str, ini, sizeof ini);
    l = txt_line(a.w >= 230.0f ? TXT_TITLE1 : TXT_TITLE2, ini, 255, 255, 255, 255);
    txt_draw_alpha(l, a.x + (a.w - l.w) * 0.5f, a.y + (a.h - l.h) * 0.5f,
                       (0.80f + 0.20f * f) * alpha);
  }
}

// The background color comes from the focused profile's avatar and changes smoothly with the D-pad.
static void drawBg(void) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  gfx_color(screen, 0, .012f+bgR*.022f, .012f+bgG*.022f,
          .012f+bgB*.022f, 1);
  gfx_rect((GfxRect){ -850, -650, 2750, 2050 }, 0, GFX_SHADOW,
           1, 0, 0, 0.5f, .03f+bgR*.50f, .03f+bgG*.50f,
           .03f+bgB*.50f, .72f);
  gfx_rect((GfxRect){ -750, 310, 2130, 1260 }, 0, GFX_SHADOW,
           1, 0, 0, 0.5f, bgR*.26f, bgG*.26f, bgB*.26f, .36f);
  gfx_rect(screen, 0, GFX_VEIL_LOW, 0, 0, 0, 0,
           .015f, .015f, .018f, .76f);
}

static void drawPin(void) {
  static const char *ROT[PS_KEY_COLS * PS_KEY_LINES] =
    { "1","2","3", "4","5","6", "7","8","9", "←","0","OK" };
  const AccountProfile *p = profiles_item(pinOf);
  float width = PS_KEY_COLS * PS_KEY + (PS_KEY_COLS - 1) * PS_KEY_GAP;
  float x0 = (NV_SCREEN_W - width) * 0.5f;
  float y0 = 540.0f;
  float a = animPin;
  int i;
  size_t n = strlen(pin), show;

  { GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0.0f, 0.02f, 0.02f, 0.025f, 0.88f * a); }
  if (!p) return;

  // Who is being unlocked, with their face. Without the avatar here the keypad
  // could be any profile's, and on a numeric keypad there is nothing on the screen
  // that says whose lock it is.
  { GfxRect av = { (NV_SCREEN_W - 132.0f) * 0.5f, 176.0f, 132.0f, 132.0f };
    disk(av, p, 1.0f, a, 1); }

  { char t[128];
    TxtLine l;
    if (!pinOp)
      snprintf(t, sizeof t, i18n("PIN for %s"), p->name_str[0] ? p->name_str : i18n("perfil"));
    else if (pinOp >= 2 && !pinPrev[0])
      snprintf(t, sizeof t, "%s", i18n("Enter the current PIN"));
    else if (pinOp == 3)
      snprintf(t, sizeof t, "%s", i18n("Removing PIN…"));
    else if (pinConfirming)
      snprintf(t, sizeof t, "%s", i18n("Confirm the new PIN"));
    else snprintf(t, sizeof t, "%s", i18n("Create a 4-digit PIN"));
    l = txt_line(TXT_TITLE3, t, 255, 255, 255, 255);
    txt_draw_alpha(l, (NV_SCREEN_W - l.w) * 0.5f, 344.0f, a); }

  // Dots, never the digits: someone passing through the room doesn't need to read the PIN.
  // Discs and not asterisks — the font's '*' sits at CAPITAL HEIGHT, that is
  // floating at the top of the line, and the row read as dirt instead of a password.
  show = n > 4 ? n : 4;
  if (show > PS_PIN_MAX) show = PS_PIN_MAX;
  { float total = (float)show * PS_POINT_STEP - (PS_POINT_STEP - PS_POINT);
    float px = (NV_SCREEN_W - total) * 0.5f;
    size_t k;
    for (k = 0; k < show; k++) {
      GfxRect d = { px + (float)k * PS_POINT_STEP, 434.0f, PS_POINT, PS_POINT };
      gfx_rect(d, 0, GFX_DISK, 0, 0, 0, 0, 1, 1, 1, (k < n ? 0.96f : 0.20f) * a);
    } }

  { const char *notice = NULL;
    int cr = 236, cg = 108, cb = 108;
    if (verifying)   { notice = "checking…"; cr = 200; cg = 202; cb = 210; }
    else if (pinNet)  { notice = pinOp ? "Could not save the PIN. Try again."
                                           : "No connection. Try again."; cg = 150; cb = 150; }
    else if (pinWrong == 2) notice = "PINs do not match.";
    else if (pinWrong == 3) notice = "Enter 4 digits.";
    else if (pinWrong){ notice = "Wrong PIN"; }
    if (notice) {
      TxtLine l = txt_line(TXT_BODY, notice, cr, cg, cb, 255);
      txt_draw_alpha(l, (NV_SCREEN_W - l.w) * 0.5f, 486.0f, a);
    } }

  for (i = 0; i < PS_KEY_COLS * PS_KEY_LINES; i++) {
    int col = i % PS_KEY_COLS, lin = i / PS_KEY_COLS;
    GfxRect r = { x0 + col * (PS_KEY + PS_KEY_GAP),
                  y0 + lin * (PS_KEY + PS_KEY_GAP), PS_KEY, PS_KEY };
    int f = (i == pinFocus && !verifying);
    TxtLine l;
    // FOCUS ON SURFACE: DARK background (--focus-bg #303030) with white text and
    // the 4px ring outside. This screen did the opposite — white pill with
    // black text —, which is exactly the pattern the NV_COR_FOCO note in
    // layout.h describes as wrong and says not to repeat.
    if (f) {
      gfx_color(r, NV_RADIUS_PILL, NV_COLOR_FOCUS_R, NV_COLOR_FOCUS_G, NV_COLOR_FOCUS_B, a);
      float ar, ag, ab; settings_accent(&ar, &ag, &ab);
      gfx_ring_outside(r, NV_RADIUS_PILL, 0.0f, NV_RING_FOCUS, ar, ag, ab, a);
    } else {
      gfx_color(r, NV_RADIUS_PILL, 1.0f, 1.0f, 1.0f, 0.09f * a);
    }
    l = txt_line(TXT_TITLE3, ROT[i], f ? 255 : 214, f ? 255 : 216, f ? 255 : 224, 255);
    txt_draw_alpha(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a);
  }
}

static void drawOptions(void) {
  const AccountProfile *p = profiles_item(focus);
  int total = p && p->hasPin ? 3 : 2;
  float x = 630.0f, y = 330.0f, w = 660.0f;
  if (!p) return;
  gfx_color((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,.0f,.0f,.0f,.72f);
  gfx_color((GfxRect){x,y,w,150.0f+total*76.0f},.035f,.105f,.105f,.105f,1);
  { char title_text[128];
    snprintf(title_text,sizeof title_text,"%s %s",i18n("Manage"),p->name_str);
    TxtLine t=txt_line_cut(TXT_TITLE2,title_text,255,255,255,255,w-70.0f);
    txt_draw(t,x+35.0f,y+30.0f); }
  for (int i=0;i<total;i++) {
    const char *name_str = i==0 ? "Edit profile" :
      i==1 ? (p->hasPin ? "Change PIN" : "Set PIN") : "Remove PIN";
    GfxRect r={x+30.0f,y+112.0f+i*76.0f,w-60.0f,64.0f};
    int active=i==optionsFocus;
    float ar,ag,ab;
    settings_accent(&ar,&ag,&ab);
    gfx_color(r,.5f,active?ar:.18f,active?ag:.18f,active?ab:.18f,1);
    TxtLine t=txt_line(TXT_BODY,i18n(name_str),
                        active?settings_ink_focus():242,
                        active?settings_ink_focus():242,
                        active?settings_ink_focus():242,255);
    txt_draw(t,r.x+28.0f,r.y+(r.h-t.h)*.5f);
  }
}

static void drawEditor(void) {
  GfxRect box = {70,65,1780,950};
  GfxRect create = {1600,112,176,66}, cancel = {1380,112,200,66};
  const float avatarTop = 225.0f;
  const float categoriesTop = 250.0f;
  const float gradeTop = 340.0f;
  const ProfileAvatar *av = editorSelected >= 0 ? &editorAvatars[editorSelected] : NULL;
  gfx_color(box,.025f,.075f,.066f,.065f,.98f);
  txt_draw(txt_line(TXT_TITLE2,i18n(editorIndex ? "Edit profile" : "Create Profile"),255,255,255,255),145,117);
  gfx_color(create,.2f,editorSection==3?.94f:.22f,editorSection==3?.70f:.20f,
          editorSection==3?.18f:.18f,1);
  gfx_color(cancel,.2f,editorSection==4?.35f:.17f,editorSection==4?.34f:.16f,
          editorSection==4?.36f:.17f,1);
  { TxtLine l=txt_line(TXT_BODY,creating?i18n("Saving…"):i18n(editorIndex ? "Save" : "Create"),255,255,255,255);
    txt_draw(l,create.x+(create.w-l.w)*.5f,create.y+(create.h-l.h)*.5f);
    l=txt_line(TXT_BODY,i18n("Cancel"),240,240,242,255);
    txt_draw(l,cancel.x+(cancel.w-l.w)*.5f,cancel.y+(cancel.h-l.h)*.5f);
  }

  { GfxRect photo = {282,avatarTop,200,200};
    float r=.12f,g=.53f,b=.9f;
    if (av) colorOf(av->colorHex,&r,&g,&b);
    else if (editorIndex) for (int j=0;j<profiles_n();j++)
      if (profiles_item(j)->idx_==editorIndex)
        colorOf(profiles_item(j)->colorHex,&r,&g,&b);
    gfx_color(photo,.5f,r,g,b,1);
    if (av) {
      GLuint t = tex_get_larg(av->url,200);
      if (t) gfx_rect(photo,t,GFX_AVATAR,0,0,0,0,1,1,1,1);
    } else if (editorIndex) {
      for (int j=0;j<profiles_n();j++) if (profiles_item(j)->idx_==editorIndex) {
        GLuint t = tex_get_larg(profiles_item(j)->avatarUrl,200);
        if (t) gfx_rect(photo,t,GFX_AVATAR,0,0,0,0,1,1,1,1);
      }
    } else {
      TxtLine q=txt_line(TXT_TITLE1,"?",255,255,255,255);
      txt_draw(q,photo.x+(photo.w-q.w)*.5f,photo.y+(photo.h-q.h)*.5f);
    }
  }
  txt_draw(txt_line(TXT_HEADLINE,i18n("Profile name"),195,195,198,255),179,447);
  gfx_color((GfxRect){178,505,450,70},.13f,.16f,.15f,.15f,1);
  txt_draw(txt_line_cut(TXT_BODY,editorName[0]?editorName:i18n("Profile name"),
                              editorName[0]?255:150,editorName[0]?255:150,
                              editorName[0]?255:150,255,420),200,520);
  for (int i=0;i<28;i++) {
    int lin=i/6,col=i%6;
    GfxRect keycode={179+col*75.0f,605+lin*60.0f,66,54};
    char rot[3]={0};
    if (i<26) { rot[0]=editorKeys[i]; }
    else if (i==26) { rot[0]='_'; }
    else { rot[0]='<'; }
    gfx_color(keycode,.12f,editorSection==0&&editorKey==i?.85f:.22f,
            editorSection==0&&editorKey==i?.63f:.21f,
            editorSection==0&&editorKey==i?.17f:.22f,1);
    TxtLine l=txt_line(TXT_BODY,rot,255,255,255,255);
    txt_draw(l,keycode.x+(keycode.w-l.w)*.5f,keycode.y+(keycode.h-l.h)*.5f);
  }
  txt_draw(txt_line(TXT_BODY,i18n("Choose Avatar"),195,195,198,255),800,204);
  for (int i=0;i<6;i++) {
    GfxRect cat={800+i*162.0f,categoriesTop,152,55};
    int active=i==editorCategory, focused=editorSection==1&&active;
    gfx_color(cat,.3f,focused?.80f:active?.26f:.16f,
            focused?.58f:active?.20f:.16f,focused?.16f:active?.14f:.16f,1);
    TxtLine l=txt_line_cut(TXT_PG_LABEL,i18n(editorCats[i]),240,240,242,255,142);
    txt_draw(l,cat.x+(cat.w-l.w)*.5f,cat.y+(cat.h-l.h)*.5f);
  }
  { int firstLine=editorFocusAvatar/4-2;
    if (firstLine<0) firstLine=0;
    for (int j=firstLine*4; j<editorRowN && j<firstLine*4+12; j++) {
      int pos=editorFiltered[j], col=j%4, lin=j/4-firstLine;
      ProfileAvatar *a=&editorAvatars[pos];
      GfxRect photo={830+col*230.0f,gradeTop+lin*178.0f,130,130};
      float r=.14f,g=.40f,b=.7f;
      int focused=editorSection==2&&j==editorFocusAvatar;
      colorOf(a->colorHex,&r,&g,&b);
      gfx_color(photo,.5f,r,g,b,1);
      GLuint t=tex_get_larg(a->url,130);
      if (t) gfx_rect(photo,t,GFX_AVATAR,0,0,0,0,1,1,1,1);
      if (focused||pos==editorSelected)
        gfx_ring_outside(photo,.5f,0,focused?5:3,1,.77f,.26f,1);
      TxtLine l=txt_line_cut(TXT_PG_END,a->name_str,190,190,195,255,176);
      txt_draw(l,photo.x+(photo.w-l.w)*.5f,photo.y+134);
    }
  }
  if (errorCreate) {
    const char *s=errorCreate==2?i18n("Enter a profile name."):
                             i18n("Could not save the profile. Try again.");
    txt_draw(txt_line(TXT_BODY,s,240,125,125,255),800,910);
  } else if (!editorN) {
    txt_draw(txt_line(TXT_BODY,atomic_load(&avatarsLoaded)
                 ? i18n("No avatars available. You can create a profile with an initial.")
                 : i18n("Loading avatars…"),170,170,175,255),800,910);
  }
}

void profile_picker_draw(Uint32 now) {
  int i, m = profiles_n(), total = m + hasAdd(m);
  float d, will, width, x, rise, a;
  const char *brand = extras_path_brand_name("best_nuvio");
  GLuint logo;
  (void)now;

  drawBg();
  if (infoAdd) { drawEditor(); return; }
  rise = (1.0f - animEntry) * 20.0f;
  a = animEntry;

  logo = tex_get_larg(brand, PS_BRAND_W);
  if (logo) gfx_rect((GfxRect){ PS_BRAND_X, PS_BRAND_Y + rise,
                               PS_BRAND_W, PS_BRAND_H }, logo,
                     GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, a);
  {
    const char *s = "BEST";
    // The reference aligns BEST to the start of the wordmark, not to its center.
    // The spacing follows the proportion of the package's transparent mark.
    txt_tracking(TXT_CAPTION, s, 252, 249, 246,
                 PS_BRAND_X + PS_BRAND_W * 0.355f,
                 PS_BRAND_Y + 7.0f + rise, a, 22.0f);
  }

  { const char *title_text = modeManage ? "Manage Profiles" : "Who's watching?";
    TxtLine t = txt_line(TXT_COND_TITLE1, title_text, 255, 255, 255, 255);
    txt_draw_alpha(t, (NV_SCREEN_W - t.w) * 0.5f,
                       PS_TITLE_Y + rise, a); }
  { TxtLine t = txt_line(TXT_COND_HEADLINE,
                           modeManage ? "Select a profile to edit, set a PIN, or add another."
                                         : "Select a profile to continue.",
                           177, 170, 169, 255);
    txt_draw_alpha(t, (NV_SCREEN_W - t.w) * 0.5f, PS_SUB_Y + rise, a); }

  if (m == 0) {
    const char *msg = sync_state() == SYNC_FAILED
      ? "Could not load the profiles. OK: try again"
      : (sync_state() == SYNC_READY ? "No profiles found for this account."
                                        : "Loading your account profiles…");
    TxtLine e = txt_line(TXT_COND_CALLOUT, msg, 190, 180, 179, 255);
    txt_draw_alpha(e, (NV_SCREEN_W - e.w) * 0.5f, 570 + rise, a);
  } else {
    d = diameter(total);
    will = willOf(total, d);
    width = (float)total * d + (float)(total - 1) * will;
    x = (NV_SCREEN_W - width) * 0.5f;
    for (i = 0; i < total; i++) {
      const AccountProfile *p = i < m ? profiles_item(i) : NULL;
      float f = animFocus[i], cx = x + (float)i * (d + will) + d * 0.5f;
      float size2 = d + 12.0f * f;
      float y = PS_QUEUE_Y + rise - 6.0f * f;
      GfxRect ring = { cx - size2 * 0.5f, y, size2, size2 };
      GfxRect av = { ring.x + 17, ring.y + 17, ring.w - 34, ring.h - 34 };
      TxtLine name_str;
      const char *label2 = p ? p->name_str : "Add Profile";
      int color = p ? (int)(178 + 77 * f) : (int)(130 + 125 * f);

      gfx_color(ring, 0.5f, 0.15f, 0.11f, 0.11f, 0.55f * a);
      gfx_ring(ring, 0.5f, f > 0.01f ? 5.0f : 2.0f,
               f > 0.01f ? 1.0f : 0.27f,
               f > 0.01f ? 0.78f : 0.23f,
               f > 0.01f ? 0.29f : 0.22f, a);
      if (p) {
        disk(av, p, f, a, i == focus && pinOf < 0);
        if (p->primary) {
          GfxRect badge = { ring.x + ring.w - 39, ring.y + ring.h - 39, 48, 48 };
          TxtLine star = txt_line(TXT_BODY, "★", 255, 255, 255, 255);
          gfx_rect(badge, 0, GFX_DISK, 0, 0, 0, 0, 1.0f, 0.69f, 0.0f, a);
          gfx_ring_outside(badge, 0.5f, 0, 3, 0.12f, 0.08f, 0.07f, a);
          txt_draw_alpha(star, badge.x + (badge.w - star.w) * 0.5f,
                             badge.y + (badge.h - star.h) * 0.5f, a);
        }
      } else {
        const float sideMore = 50.0f, dashMore = 6.0f;
        float middleY = ring.y + size2 * 0.5f;
        float cr = 0.53f + 0.42f * f;
        float cg = 0.49f + 0.46f * f;
        float cb = 0.48f + 0.47f * f;
        gfx_rect(av, 0, GFX_DISK, 0, 0, 0, 0,
                 0.24f, 0.19f, 0.18f, (0.42f + f * 0.24f) * a);
        gfx_color((GfxRect){ cx - sideMore*.5f, middleY - dashMore*.5f,
                            sideMore, dashMore },
                0.5f, cr, cg, cb, a);
        // gfx_color measures the radius as a fraction of the HEIGHT. On the vertical bar, 0.5
        // created a capsule of radius 25px on a width of 6px: the core became the
        // diamond seen on the TV. Both bars now have a radius of 3px.
        gfx_color((GfxRect){ cx - dashMore*.5f, middleY - sideMore*.5f,
                            dashMore, sideMore },
                dashMore/(2.0f*sideMore), cr, cg, cb, a);
      }

      name_str = txt_line_cut(total >= 6 ? TXT_COND_DET_BUTTON : TXT_COND_HEADLINE, label2,
                             color, color, color, 255, d + will * 0.65f);
      txt_draw_alpha(name_str, cx - name_str.w * 0.5f,
                         PS_QUEUE_Y + d + PS_NAME_GAP + rise, a);
      if (p && p->primary) {
        const char *s = "PRIMARY";
        float w = txt_tracking(TXT_COND_CAPTION, s, 255, 179, 0, -1, 0, 0, 1.7f);
        txt_tracking(TXT_COND_CAPTION, s, 255, 179, 0, cx - w * 0.5f,
                     PS_QUEUE_Y + d + 80 + rise, a, 1.7f);
      } else if (p && p->hasPin) {
        TxtLine pinTxt = txt_line(TXT_COND_CAPTION, "PIN", 180, 175, 174, 255);
        txt_draw_alpha(pinTxt, cx - pinTxt.w * 0.5f,
                           PS_QUEUE_Y + d + 80 + rise, a);
      }
    }
  }

  { const char *s = focus == m && hasAdd(m)
      ? "Add profiles in Best Nuvio"
      : (modeManage ? "Select a profile to manage." :
                         "Select a profile to continue.");
    TxtLine l = txt_line(TXT_COND_CALLOUT, s, 142, 135, 133, 255);
    txt_draw_alpha(l, (NV_SCREEN_W - l.w) * 0.5f, PS_HINT_Y, a); }

  if (optionsProfile) drawOptions();
  if (animPin > 0.004f) drawPin();
}

#ifdef NV_PROFILE_PICKER_TEST
void profile_picker_test_state(ProfileSelTestState *e) {
  int i;
  if (!e) return;
  memset(e, 0, sizeof *e);
  for (i = 0; i <= ACCOUNT_PROFILE_MAX; i++) e->focus[i] = animFocus[i];
  e->pin = animPin;
  e->info_add = infoAdd;
  e->options_profile = optionsProfile;
}
#endif

int profile_picker_done(void) { return done2; }
