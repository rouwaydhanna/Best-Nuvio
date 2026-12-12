#include "profiles.h"
#include "session.h"
#include "cloud.h"
#include "data.h"
#include "rows.h"   /* row_set_profile: the row choice is per profile */
// source_pref_set_profile DECLARED BY HAND, and not by #include: source_pref.h
// pulls in streams.h, which pulls in SDL, and tests/profile_picker.sh compiles profiles.c ALONE
// (with js.c and jsw.c) precisely to prove that the profile rule doesn't depend
// on SDL or the network. An include here would break that test without anything on this
// screen having changed. The remembered source is per profile for the same reason the
// rows are — see source_pref.h.
void source_pref_set_profile(int profile);
// Same reason (art_choice.h doesn't pull in SDL, but it stays in the same mold).
void art_pick_set_profile(int profile);
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdatomic.h>

#define FILE_ACTIVE "perfil.txt"
#define FILE_LIST "perfis.txt"

static AccountProfile list[ACCOUNT_PROFILE_MAX];
static int n;
static char owner[64];
static int active = 1;
// CHOSEN IS PER SESSION, SAVED IS ON DISK — and the difference between the two is the whole
// behavior change of this screen.
//
// Before there was only `escolhido`, and profiles_load_active() turned it on when reading
// perfil.txt: the screen appeared ONCE PER INSTALLATION and never again. On a
// living-room TV that means whoever turns on the device silently inherits the profile of
// whoever turned it off — and since `p_profile_id` goes in almost every RPC, the app starts
// WRITING progress to the other person's profile without ever having asked.
//
// Now `escolhido` is zeroed at every startup (the question holds once per session) and
// `gravado` records that there is an answer from yesterday — which is what lets
// Back dismiss the screen without choosing anything, and what makes the cursor be born on the
// right profile.
static int chosen;      // 1 after the user decided IN THIS session
static int written;        // 1 when perfil.txt existed at startup

static void readOwner(void) {
  char *r;
  int st = 0;
  if (owner[0]) return;
  r = session_rpc("get_sync_owner", "{}", &st);
  if (r && st >= 200 && st < 300) {
    // MEASURED: the response is a RAW JSON string — "441bf572-…" — and not an
    // object. js_text doesn't work here; the value is between the quotes of the
    // whole body.
    const char *a = strchr(r, '"');
    const char *b = a ? strchr(a + 1, '"') : NULL;
    if (a && b && b > a + 1 && (size_t)(b - a - 1) < sizeof owner) {
      memcpy(owner, a + 1, (size_t)(b - a - 1));
      owner[b - a - 1] = 0;
    }
  }
  free(r);
  if (!owner[0]) {
    // Without the owner, reading the addons table has nothing to filter by. Falling back
    // to the token's `sub` is the correct approximation: in an account that isn't
    // shared the two are the same thing.
    snprintf(owner, sizeof owner, "%s", session_user());
    printf("[profiles] get_sync_owner didn't answer; using the token sub\n");
  }
}

// --- DISK CACHE OF THE LIST --------------------------------------------------
//
// One line per profile, fields separated by TAB:
//
//   indice \t hasPin \t primario \t usaAddons \t colorHex \t nome \t avatar \t fundo
//
// Line format and not JSON on purpose: it's the same style as perfil.txt and
// progresso.txt, it doesn't need the JSON reader on the startup path, and a file
// truncated in half costs ONE line, not the whole file.
//
// TAB is the separator because none of the fields can contain it: on writing,
// tabs and line breaks are replaced by spaces before writing. Without that, a profile
// name with a tab inside would shift all the following fields.
static void clean(char *dst, size_t size, const char *src) {
  size_t i = 0;
  if (!size) return;
  for (; src && src[i] && i + 1 < size; i++)
    dst[i] = (src[i] == '\t' || src[i] == '\n' || src[i] == '\r') ? ' ' : src[i];
  dst[i] = 0;
}

static void writeCache(void) {
  // 8 profiles x (2 URLs of 300 + name + color + four numbers) fits with room to spare.
  char buf[8192];
  size_t p = 0;
  int i;
  if (n <= 0) return;
  for (i = 0; i < n && p < sizeof buf; i++) {
    char name_str[64], av[300], fu[300], color[10], aid[64];
    clean(name_str, sizeof name_str, list[i].name_str);
    clean(av, sizeof av, list[i].avatarUrl);
    clean(fu, sizeof fu, list[i].bgUrl);
    clean(color, sizeof color, list[i].colorHex);
    clean(aid, sizeof aid, list[i].avatarId);
    p += (size_t)snprintf(buf + p, sizeof buf - p, "%d\t%d\t%d\t%d\t%s\t%s\t%s\t%s\t%d\t%s\n",
                          list[i].idx_, list[i].hasPin, list[i].primary,
                          list[i].usesAddonsOfPrimary, color, name_str, av, fu,
                          list[i].usesPluginsOfPrimary, aid);
  }
  if (p >= sizeof buf) return;   // don't write a truncated file
  data_write(FILE_LIST, buf);
}

// Reads a field up to the next TAB or end of line and advances `*p`.
static void field(const char **p, char *dst, size_t size) {
  const char *s = *p;
  size_t i = 0;
  while (*s && *s != '\t' && *s != '\n') {
    if (i + 1 < size) dst[i++] = *s;
    s++;
  }
  if (size) dst[i] = 0;
  if (*s == '\t') s++;
  *p = s;
}

static void readCache(void) {
  char *b = data_read(FILE_LIST);
  const char *p;
  int new_ones = 0;
  if (!b) return;
  memset(list, 0, sizeof list);
  for (p = b; *p && new_ones < ACCOUNT_PROFILE_MAX; ) {
    char num[16];
    AccountProfile *d = &list[new_ones];
    field(&p, num, sizeof num); d->idx_ = atoi(num);
    field(&p, num, sizeof num); d->hasPin = atoi(num);
    field(&p, num, sizeof num); d->primary = atoi(num);
    field(&p, num, sizeof num); d->usesAddonsOfPrimary = atoi(num);
    field(&p, d->colorHex, sizeof d->colorHex);
    field(&p, d->name_str, sizeof d->name_str);
    field(&p, d->avatarUrl, sizeof d->avatarUrl);
    field(&p, d->bgUrl, sizeof d->bgUrl);
    if (*p && *p != '\n' && *p != '\r') {
      field(&p, num, sizeof num); d->usesPluginsOfPrimary = atoi(num);
    }
    if (*p && *p != '\n' && *p != '\r') field(&p, d->avatarId, sizeof d->avatarId);
    while (*p == '\n' || *p == '\r') p++;
    // A line without an index is garbage (file from another version, interrupted write):
    // skipping a line is better than giving up on the whole file.
    if (d->idx_ > 0) new_ones++;
    else memset(d, 0, sizeof *d);
  }
  free(b);
  if (new_ones > 0) {
    n = new_ones;
    printf("[profiles] %d profile(s) from cache: the picker can open now\n", n);
  }
}

// --- OFFICIAL AVATAR CATALOG -------------------------------------------------
//
// get_avatar_catalog returns 42 rows with `id` and `storage_path`
// ("avatar_lalo" -> "animals/bram-v1.png"), and the public image lives at
// <url>/storage/v1/object/public/avatars/<storage_path>. MEASURED: the RPC responds
// with the ANONYMOUS key, without a user token — the catalog is the same for
// everyone, so there is nothing to authorize.
//
// Fetched ONCE per session and kept whole: it's ~4 KB of JSON, and asking per
// profile would make the same call up to eight times at startup.
#define AV_MAX 64
typedef struct { char id[64], path_str[128], name_str[64], category[32], colorHex[10]; } AvatarCat;
static AvatarCat avCat[AV_MAX];
static _Atomic int nAvCat;
static int avCatTried;
static pthread_mutex_t avCatLock = PTHREAD_MUTEX_INITIALIZER;

static void avatarCatalogLoad(void) {
  char *r;
  int st = 0, total = 0;
  const char *p;
  pthread_mutex_lock(&avCatLock);
  if (avCatTried) { pthread_mutex_unlock(&avCatLock); return; }
  avCatTried = 1;
  r = cloud_rpc_with("get_avatar_catalog", "{}", NULL, &st);
  if (!r || st < 200 || st >= 300) {
    if (st) printf("[profiles] avatar catalog: HTTP %d\n", st);
    free(r);
    avCatTried = 0; // allow another attempt when opening the editor
    pthread_mutex_unlock(&avCatLock);
    return;
  }
  for (p = js_root_array(r); p && total < AV_MAX; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    AvatarCat *a = &avCat[total];
    a->id[0] = a->path_str[0] = 0;
    js_text(p, f, "id", a->id, sizeof a->id);
    js_text(p, f, "storage_path", a->path_str, sizeof a->path_str);
    js_text(p, f, "display_name", a->name_str, sizeof a->name_str);
    js_text(p, f, "category", a->category, sizeof a->category);
    js_text(p, f, "bg_color", a->colorHex, sizeof a->colorHex);
    if (a->id[0] && a->path_str[0]) total++;
  }
  free(r);
  atomic_store(&nAvCat,total);
  pthread_mutex_unlock(&avCatLock);
  printf("[profiles] %d official avatars in the catalog\n", total);
  fflush(stdout);
}

void profiles_load_avatars(void) { avatarCatalogLoad(); }

int profiles_avatars(ProfileAvatar *dst, int max) {
  int n = atomic_load(&nAvCat), total = n < max ? n : max;
  if (!dst || max <= 0) return 0;
  for (int i = 0; i < total; i++) {
    AvatarCat *a = &avCat[i];
    memset(&dst[i], 0, sizeof dst[i]);
    snprintf(dst[i].id,sizeof dst[i].id,"%s",a->id);
    snprintf(dst[i].name_str,sizeof dst[i].name_str,"%s",a->name_str);
    snprintf(dst[i].category,sizeof dst[i].category,"%s",a->category);
    snprintf(dst[i].colorHex,sizeof dst[i].colorHex,"%s",a->colorHex);
    snprintf(dst[i].url,sizeof dst[i].url,"%s/storage/v1/object/public/avatars/%s",
             cloud_url(),a->path_str);
  }
  return total;
}

static int saveProfile(int change, const char *name_str, const char *avatarId, const char *colorHex) {
  char *r, *res;
  int st = 0, used[7] = {0}, total = 0, new_one = 0;
  const char *p;
  Jsw w;
  if (!name_str || !name_str[0]) return 0;
  r = session_rpc("sync_pull_profiles", "{}", &st);
  if (!r || st < 200 || st >= 300) { free(r); return 0; }
  { const char *q=r;
    while (*q == ' ' || *q == '\n' || *q == '\t' || *q == '\r') q++;
    if (*q != '[') { free(r); return 0; }
  }
  for (p = js_root_array(r); p; p = js_next(js_end(p))) {
    int idx = (int)js_num(p,js_end(p),"profile_index",0);
    if (!idx) idx = (int)js_num(p,js_end(p),"id",0);
    if (idx >= 1 && idx <= 6) used[idx] = 1;
    total++;
  }
  // A transient empty response can't erase the profiles already seen in this
  // account: the push RPC receives the whole list and replaces the remote state.
  if ((change == 0 && total >= 6) || (total == 0 && n > 0) ||
      (change > 0 && (change > 6 || !used[change]))) { free(r); return 0; }
  if (change) new_one = change;
  else for (int i = 2; i <= 6; i++) if (!used[i]) { new_one = i; break; }
  if (!new_one) { free(r); return 0; }
  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w,"p_client_max_profiles",6);
  jsw_key(&w,"p_profiles"); jsw_arr_ini(&w);
  for (p = js_root_array(r); p; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    char name[64]="", color[10]="#1E88E5", id[64]="", url[320]="";
    char bgId[64]="", bgUrl[320]="", flag[16];
    int idx = (int)js_num(p,f,"profile_index",0);
    if (!idx) idx = (int)js_num(p,f,"id",0);
    js_text(p,f,"name",name,sizeof name);
    js_text(p,f,"avatar_color_hex",color,sizeof color);
    js_text(p,f,"avatar_id",id,sizeof id);
    js_text(p,f,"avatar_url",url,sizeof url);
    js_text(p,f,"profile_background_id",bgId,sizeof bgId);
    js_text(p,f,"profile_background_url",bgUrl,sizeof bgUrl);
    if (idx == change) {
      snprintf(name,sizeof name,"%s",name_str);
      if (avatarId) {
        snprintf(id,sizeof id,"%s",avatarId);
        url[0] = 0;
      }
      if (colorHex && colorHex[0]) snprintf(color,sizeof color,"%s",colorHex);
    }
    jsw_obj_ini(&w);
    jsw_ci(&w,"profile_index",idx);
    jsw_cs(&w,"name",name);
    jsw_cs(&w,"avatar_color_hex",color);
    jsw_cs(&w,"avatar_id",id[0]?id:NULL);
    jsw_cs(&w,"avatar_url",url[0]?url:NULL);
    jsw_cs(&w,"profile_background_id",bgId[0]?bgId:NULL);
    jsw_cs(&w,"profile_background_url",bgUrl[0]?bgUrl:NULL);
    jsw_cb(&w,"uses_primary_addons",js_raw(p,f,"uses_primary_addons",flag,sizeof flag)
           && !strcmp(flag,"true"));
    jsw_cb(&w,"uses_primary_plugins",js_raw(p,f,"uses_primary_plugins",flag,sizeof flag)
           && !strcmp(flag,"true"));
    jsw_obj_end(&w);
  }
  if (!change) {
    jsw_obj_ini(&w);
    jsw_ci(&w,"profile_index",new_one);
    jsw_cs(&w,"name",name_str);
    jsw_cs(&w,"avatar_color_hex",colorHex && colorHex[0]?colorHex:"#1E88E5");
    jsw_cs(&w,"avatar_id",avatarId && avatarId[0]?avatarId:NULL);
    jsw_cs(&w,"avatar_url",NULL);
    jsw_cs(&w,"profile_background_id",NULL);
    jsw_cs(&w,"profile_background_url",NULL);
    jsw_cb(&w,"uses_primary_addons",0);
    jsw_cb(&w,"uses_primary_plugins",0);
    jsw_obj_end(&w);
  }
  jsw_arr_end(&w); jsw_obj_end(&w);
  free(r);
  if (!jsw_text_final(&w)) { jsw_free(&w); return 0; }
  res = session_rpc("sync_push_profiles",jsw_text_final(&w),&st);
  jsw_free(&w);
  free(res);
  if (st < 200 || st >= 300) return 0;
  profiles_pull();
  return new_one;
}

int profiles_create(const char *name_str, const char *avatarId, const char *colorHex) {
  return saveProfile(0, name_str, avatarId, colorHex);
}

int profiles_edit(int idx_, const char *name_str, const char *avatarId, const char *colorHex) {
  return saveProfile(idx_, name_str, avatarId, colorHex);
}

int profiles_set_pin(int idx_, const char *new_one, const char *current) {
  Jsw w;
  char *r;
  int st = 0;
  if (idx_ < 1 || !new_one || strlen(new_one) != 4) return 0;
  jsw_start(&w); jsw_obj_ini(&w);
  jsw_ci(&w,"p_profile_id",idx_);
  jsw_cs(&w,"p_pin",new_one);
  if (current && current[0]) jsw_cs(&w,"p_current_pin",current);
  jsw_obj_end(&w);
  r = session_rpc("set_profile_pin",jsw_text_final(&w),&st);
  jsw_free(&w); free(r);
  if (st < 200 || st >= 300) return 0;
  profiles_pull();
  return 1;
}

int profiles_remove_pin(int idx_, const char *current) {
  Jsw w;
  char *r;
  int st = 0;
  if (idx_ < 1 || !current || strlen(current) != 4) return 0;
  jsw_start(&w); jsw_obj_ini(&w);
  jsw_ci(&w,"p_profile_id",idx_);
  jsw_cs(&w,"p_current_pin",current);
  jsw_obj_end(&w);
  r = session_rpc("clear_profile_pin",jsw_text_final(&w),&st);
  jsw_free(&w); free(r);
  if (st < 200 || st >= 300) return 0;
  profiles_pull();
  return 1;
}

// Builds the public URL of avatar `id`. Returns 1 when found.
static int avatarOfficial(const char *id, char *dst, size_t size) {
  int i;
  if (!id || !id[0] || !dst || !size) return 0;
  avatarCatalogLoad();
  for (i = 0; i < atomic_load(&nAvCat); i++) {
    if (strcmp(avCat[i].id, id)) continue;
    snprintf(dst, size, "%s/storage/v1/object/public/avatars/%s",
             cloud_url(), avCat[i].path_str);
    return 1;
  }
  return 0;
}

int profiles_pull(void) {
  char *r;
  int st = 0;
  const char *p;

  readOwner();

  r = session_rpc("sync_pull_profiles", "{}", &st);
  if (!r || st < 200 || st >= 300) { free(r); return n; }

  // An empty list does NOT erase what is already in memory: it's the same rule the web
  // app applies on every surface. An empty response may be a wrong profile, a badly
  // handled 401 or a server that is down, and none of those is "the user deleted the
  // profiles".
  { int new_ones = 0;
    AccountProfile tmp[ACCOUNT_PROFILE_MAX];
    memset(tmp, 0, sizeof tmp);
    for (p = js_root_array(r); p && new_ones < ACCOUNT_PROFILE_MAX; p = js_next(js_end(p))) {
      const char *f = js_end(p);
      double idx = js_num(p, f, "profile_index", 0);
      if (idx <= 0) idx = js_num(p, f, "id", 0);
      if (idx <= 0) continue;
      tmp[new_ones].idx_ = (int)idx;
      // "AccountProfile %d" stayed here when the Perfil struct became AccountProfile
      // to avoid colliding with the legacy trakt.h. The type changed name; what the
      // user reads didn't.
      if (!js_text(p, f, "name", tmp[new_ones].name_str, sizeof tmp[new_ones].name_str))
        snprintf(tmp[new_ones].name_str, sizeof tmp[new_ones].name_str, "Profile %d", (int)idx);
      js_text(p, f, "avatar_url", tmp[new_ones].avatarUrl, sizeof tmp[new_ones].avatarUrl);
      // THE OFFICIAL AVATAR COMES BY ID, and not by URL. `avatar_url` is only
      // filled in for a photo the person uploaded; whoever chooses one of Nuvio's
      // avatars stores `avatar_id` ("avatar_lalo") and the image comes from the catalog.
      // See avatarOfficial: it's an RPC, get_avatar_catalog, and not the table
      // `avatars` — it was by looking for the table that an old measurement
      // concluded there was no way to resolve the id, and the profiles all stayed
      // with the initial in a colored circle.
      js_text(p, f, "avatar_id", tmp[new_ones].avatarId, sizeof tmp[new_ones].avatarId);
      if (!tmp[new_ones].avatarUrl[0] && tmp[new_ones].avatarId[0]) {
        if (!avatarOfficial(tmp[new_ones].avatarId, tmp[new_ones].avatarUrl, sizeof tmp[new_ones].avatarUrl))
          // The profile ASKS for an avatar that the catalog doesn't have. Without this line the
          // circle falls back to the initial and nothing says why — indistinguishable from a
          // profile that never chose any avatar.
          printf("[profiles] avatar \"%s\" is not in the catalog\n", tmp[new_ones].avatarId);
      }
      js_text(p, f, "profile_background_url", tmp[new_ones].bgUrl,
               sizeof tmp[new_ones].bgUrl);
      if (!js_text(p, f, "avatar_color_hex", tmp[new_ones].colorHex, sizeof tmp[new_ones].colorHex))
        snprintf(tmp[new_ones].colorHex, sizeof tmp[new_ones].colorHex, "#1E88E5");
      { char b[16];
        // Without the field, profile 1 is the primary — it's the same rule as the web.
        tmp[new_ones].primary = js_raw(p, f, "is_primary", b, sizeof b)
                              ? (strcmp(b, "true") == 0) : ((int)idx == 1); }
      { char b[16];
        // `uses_primary_addons`, NOT `uses_primary_plugins`. They are TWO different
        // columns on the server and this field decides which profile the list of
        // ADDONS comes from; the plugins one doesn't exist here. Report from Mane155 who caught
        // this: his profile 2 showed "0 addons" on native and 3 on the web app.
        // With uses_primary_addons=true and uses_primary_plugins=false, the web
        // resolved to profile 1 (and found the 3) while native asked for
        // profile 2, which has no row at all in the `addons` table — an
        // empty response, no error, and the settings screen saying zero.
        // The old name stays as a fallback: a row saved by a version that only
        // knew that column keeps being read.
        tmp[new_ones].usesAddonsOfPrimary =
          js_raw(p, f, "uses_primary_addons", b, sizeof b)
          ? (strcmp(b, "true") == 0)
          : (js_raw(p, f, "uses_primary_plugins", b, sizeof b)
             ? (strcmp(b, "true") == 0) : 0); }
      { char b[16];
        tmp[new_ones].usesPluginsOfPrimary =
          js_raw(p, f, "uses_primary_plugins", b, sizeof b) &&
          !strcmp(b, "true"); }
      new_ones++;
    }
    if (new_ones > 0) { memcpy(list, tmp, sizeof list); n = new_ones; }
  }
  free(r);

  // Locks: a profile with a PIN can't be opened just by being on the list.
  r = session_rpc("sync_pull_profile_locks", "{}", &st);
  if (r && st >= 200 && st < 300) {
    for (p = js_root_array(r); p; p = js_next(js_end(p))) {
      const char *f = js_end(p);
      int idx = (int)js_num(p, f, "profile_id", 0);
      char b[16];
      int i, locked;
      if (!idx) idx = (int)js_num(p, f, "profile_index", 0);
      // MEASURED: this RPC returns ONE ROW PER PROFILE, with `pin_enabled` false
      // when there is no PIN — it's not a list of only the locked ones. Marking every profile
      // that appears here locked ALL of them, and since none has a PIN no
      // typing would be accepted: nobody would get into their own account.
      locked = js_raw(p, f, "pin_enabled", b, sizeof b)
                ? (strcmp(b, "true") == 0) : 0;
      for (i = 0; i < n; i++)
        if (list[i].idx_ == idx) list[i].hasPin = locked;
    }
  }
  free(r);

  writeCache();
  printf("[profiles] %d profile(s), owner=%s, active=%d\n", n, owner, active);
  return n;
}

int           profiles_n(void)         { return n; }
const AccountProfile *profiles_item(int i)     { return (i >= 0 && i < n) ? &list[i] : NULL; }

const AccountProfile *profiles_item_active(void) {
  int i;
  for (i = 0; i < n; i++) if (list[i].idx_ == active) return &list[i];
  return NULL;
}
const char   *profiles_owner(void)      { return owner; }
int           profiles_active(void)     { return active > 0 ? active : 1; }

// Addons are NOT per profile when the profile says it inherits the primary's.
//
// MEASURED in the web app (js/data/local/pluginStore.js:26):
//   return profile?.usesPrimaryPlugins && normalized !== "1" ? "1" : normalized;
// Native ignored this and always asked for profile_id=<index>, so a profile
// with the flag came back with ZERO addons — the report "profiles don't sync
// addons". Profile 1 is never redirected: it IS the origin.
int profiles_active_addons(void) {
  const AccountProfile *p = profiles_item_active();
  int a = profiles_active();
  return (p && p->usesAddonsOfPrimary && a != 1) ? 1 : a;
}

int profiles_active_plugins(void) {
  const AccountProfile *p = profiles_item_active();
  int a = profiles_active();
  return (p && p->usesPluginsOfPrimary && a != 1) ? 1 : a;
}

void profiles_load_active(void) {
  char *b = data_read(FILE_ACTIVE);
  if (b) {
    int v = atoi(b);
    // `gravado`, and NOT `escolhido`: reading the file proves that someone chose
    // yesterday, not that whoever is in front of the TV now is the same person.
    if (v > 0) { active = v; written = 1; }
    free(b);
  }
  // The row choice follows the profile from startup, otherwise profile 1's home
  // is built with profile 2's file until the first switch.
  row_set_profile(active);
  // THE REMEMBERED SOURCE FOLLOWS THE PROFILE from startup, for the same reason as the
  // rows: without this, profile 2 would resume on the dubbed source that profile 1
  // chose, until the first switch.
  source_pref_set_profile(active);
  art_pick_set_profile(active);
  readCache();
}

void profiles_set_active(int idx_) {
  char line[32];
  if (idx_ <= 0) return;
  active = idx_;
  row_set_profile(idx_);
  source_pref_set_profile(idx_);
  art_pick_set_profile(idx_);
  chosen = 1;
  written = 1;
  snprintf(line, sizeof line, "%d\n", idx_);
  data_write(FILE_ACTIVE, line);
  printf("[profiles] active profile: %d\n", idx_);
}

void profiles_keep_active(void) { chosen = 1; }

int profiles_no_choice(void) {
  if (n <= 0) return 1;
  if (n == 1) return !list[0].hasPin;
  return 0;
}

int profiles_needs_choose(void) {
  return !chosen && !profiles_no_choice();
}

int profiles_can_dismiss(void) {
  const AccountProfile *p;
  if (chosen) return 1;
  if (!written) return 0;
  p = profiles_item_active();
  // Without the profile on the list there is no way to know if it is locked; refusing is the
  // safe answer. With it, Back only counts when there is no PIN — otherwise the
  // back key would be the lock's key.
  return p && !p->hasPin;
}

int profiles_index_suggested(void) {
  int i;
  for (i = 0; i < n; i++) if (list[i].idx_ == active) return i;
  return 0;
}

ProfileAction profiles_action(int i) {
  if (i < 0 || i >= n) return PROFILE_ACTION_NOTHING;
  return list[i].hasPin ? PROFILE_ACTION_PIN : PROFILE_ACTION_ENTER;
}

int profiles_verify_pin(int idx_, const char *pin) {
  Jsw w;
  char *r;
  int st = 0, ok = 0;
  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", idx_);
  jsw_cs(&w, "p_pin", pin ? pin : "");
  jsw_obj_end(&w);
  r = session_rpc("verify_profile_pin", jsw_text_final(&w), &st);
  jsw_free(&w);
  // THREE answers and not two. "I couldn't ask" is not "you got it wrong": with
  // two values, a TV without network accused the person of getting the PIN wrong that they
  // typed correctly — and the screen even had the connection warning, just unreachable.
  if (!r || st < 200 || st >= 300) { free(r); return -1; }
  // The RPC returns a boolean; accepting only HTTP 200 would let a wrong PIN
  // through, which answers 200 with `false`.
  ok = (strstr(r, "true") != NULL);
  free(r);
  return ok;
}

void profiles_forget(void) {
  memset(list, 0, sizeof list);
  n = 0;
  owner[0] = 0;
  active = 1;
  chosen = 0;
  written = 0;
  data_erase(FILE_ACTIVE);
  // The LIST cache goes with it. It holds the names of the previous account's people
  // and their avatar URLs — leaving it on the device would make the next account's
  // choice screen open showing the previous account's family.
  data_erase(FILE_LIST);
  printf("[profiles] profiles forgotten (left the account)\n");
}
