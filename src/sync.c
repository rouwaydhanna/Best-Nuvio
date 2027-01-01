#include "sync.h"
#include "session.h"
#include "cloud.h"
#include "profiles.h"
#include "schedule.h"
#include "dropped.h"
#include "reminder.h"
#include "data.h"
#include "addons.h"
#include "plugins.h"
#include "debrid.h"
#include "stalker.h"
#include "xtream.h"
#include "collections.h"
#include "account_lib.h"
#include "saved.h"
#include "map.h"
#include "recommend.h"
#include "source_pref.h"
#include "recent_searches.h"
#include "trakt.h"
#include "trakt_auth.h"
#include "catalog.h"
#include "watched_ep.h"
#include "progress.h"
#include "sync_progress.h"
#include "settings.h"
#include "cat_order.h"
#include "cat_order_cache.h"
#include "discovery.h"
#include "home_state.h"
#include "art_cache.h"
#include "extras.h"
#include "art_choice.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define SY_ADD_MAX ADD_LIST_MAX

static pthread_t thread;
static int threadLive, threadReady;
static SyncState state = SYNC_STOPPED;
static char summary[220] = "not synced";
static unsigned lastOk;
static unsigned lastError;
static int dirtyProgress, dirtyAddons, dirtySettings;
static int crashAddons, crashPlugins;

// The thread does NOT touch the app: it only fills these boxes, and sync_step applies them on the
// main loop. Without this separation, a network response would rewrite the addon list
// in the middle of a frame that was already reading from it.
static AddonRemote addonsRem[SY_ADD_MAX];
static int nAddonsRem, hasAddonsRem;
// The profiles screen can fetch the lists of ALL profiles in one read,
// but no URL (which may contain a key) enters the active list before the PIN and
// the choice. Each group stays private until sync_step applies the chosen one.
static struct {
  int profile, n;
  AddonRemote list[SY_ADD_MAX];
} addonsBefore[ACCOUNT_PROFILE_MAX];
static int nAddonsBefore, addonsBeforeReady;
static char ownerAddonsBefore[80];
// A list larger than the limit can be used partially on this TV, but
// cannot go back to the account by push: that would erase the items that were left out.
static int addonsRemCut;
// Addons ready BEFORE the end of the cycle. See the early publishing in
// sync_step. `volatile` because the writer is the sync thread and the reader is the
// main thread, and the barrier here is the same as `threadReady` has always been: the value is only
// set AFTER the buffer is full.
static volatile int addonsEarly;
static PluginRepo pluginsRem[PLUGIN_REPO_MAX];
static int nPluginsRem, hasPluginsRem;
static volatile int pluginsEarly;
static int cacheProfile = -1;
static char cacheOwner[80];

// The account is the source of truth, but a temporary failure in it must not
// leave the TV without the sources that already worked in the previous session. The file
// stays in the private data directory and is separated by account and profile.
static void nameCache(char *dst, size_t size, const char *class,
                      const char *owner, int profile) {
  char safe[73];
  size_t i;
  snprintf(safe, sizeof safe, "%.72s", owner ? owner : "");
  for (i = 0; safe[i]; i++)
    if (!((safe[i] >= 'a' && safe[i] <= 'z') ||
          (safe[i] >= 'A' && safe[i] <= 'Z') ||
          (safe[i] >= '0' && safe[i] <= '9') || safe[i] == '-'))
      safe[i] = '_';
  snprintf(dst, size, "%s-%s-p%d.json", class, safe, profile);
}

static void storeAddonsCache(const char *owner, int profile) {
  char file[150];
  Jsw w;
  int i;
  if (!owner || !*owner || profile < 1 || nAddonsRem < 1) return;
  nameCache(file, sizeof file, "addons-cache", owner, profile);
  jsw_start(&w); jsw_arr_ini(&w);
  for (i = 0; i < nAddonsRem; i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w, "url", addonsRem[i].url);
    jsw_cs(&w, "name", addonsRem[i].name_str);
    jsw_cb(&w, "enabled", addonsRem[i].active);
    jsw_obj_end(&w);
  }
  jsw_arr_end(&w);
  if (jsw_text_final(&w)) data_write(file, jsw_text_final(&w));
  jsw_free(&w);
}

static void storePluginsCache(const char *owner, int profile) {
  char file[150];
  Jsw w;
  int i;
  if (!owner || !*owner || profile < 1 || nPluginsRem < 1) return;
  nameCache(file, sizeof file, "plugins-cache", owner, profile);
  jsw_start(&w); jsw_arr_ini(&w);
  for (i = 0; i < nPluginsRem; i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w, "url", pluginsRem[i].url);
    jsw_cs(&w, "name", pluginsRem[i].name_str);
    jsw_cs(&w, "repo_type", pluginsRem[i].kind);
    jsw_cb(&w, "enabled", pluginsRem[i].active);
    jsw_obj_end(&w);
  }
  jsw_arr_end(&w);
  if (jsw_text_final(&w)) data_write(file, jsw_text_final(&w));
  jsw_free(&w);
}

static void restoreSourcesCache(void) {
  char file[150], *r, owner[80];
  int profile, source2, k;
  const char *p;
  if (!session_logged_in() || profiles_needs_choose() || !profiles_owner()[0]) return;
  profile = profiles_active();
  snprintf(owner, sizeof owner, "%s", profiles_owner());
  if (cacheProfile == profile && !strcmp(cacheOwner, owner)) return;
  // No list from the previous profile may serve as a source while the account
  // fetches the new profile's list.
  if (addons_profile_da_list() > 0 && addons_profile_da_list() != profile)
    addons_forget();
  plugins_set_list(NULL, 0);
  plugins_local_profile(owner, profiles_active_plugins());

  source2 = profiles_active_addons();
  nameCache(file, sizeof file, "addons-cache", owner, source2);
  r = data_read(file);
  if (r) {
    AddonRemote list[SY_ADD_MAX];
    k = 0;
    for (p = js_root_array(r); p && k < SY_ADD_MAX; p = js_next(js_end(p))) {
      const char *f = js_end(p);
      char b[16];
      memset(&list[k], 0, sizeof list[k]);
      if (!js_text(p, f, "url", list[k].url, sizeof list[k].url) ||
          strncmp(list[k].url, "https://", 8)) continue;
      // Earlier caches had url[600] and could store a configuration
      // cut exactly at byte 599. The account pull repopulates this entry.
      if (strlen(list[k].url) == 599 ||
          strlen(list[k].url) == sizeof list[k].url - 1) continue;
      js_text(p, f, "name", list[k].name_str, sizeof list[k].name_str);
      list[k].active = js_raw(p, f, "enabled", b, sizeof b)
                       ? strcmp(b, "false") != 0 : 1;
      k++;
    }
    if (k) {
      int changed = addons_set_list(list, k);
      addons_mark_da_account(profile);
      if (changed) desc_repeat_addons();
      printf("[sync] %d addons restored from profile %d cache\n", k, profile);
    }
    free(r);
  }

  nameCache(file, sizeof file, "plugins-cache", owner,
            profiles_active_plugins());
  r = data_read(file);
  if (r) {
    PluginRepo list[PLUGIN_REPO_MAX];
    k = 0;
    for (p = js_root_array(r); p && k < PLUGIN_REPO_MAX; p = js_next(js_end(p))) {
      const char *f = js_end(p);
      char b[16];
      memset(&list[k], 0, sizeof list[k]);
      if (!js_text(p, f, "url", list[k].url, sizeof list[k].url) ||
          strncmp(list[k].url, "https://", 8)) continue;
      js_text(p, f, "name", list[k].name_str, sizeof list[k].name_str);
      js_text(p, f, "repo_type", list[k].kind, sizeof list[k].kind);
      list[k].active = js_raw(p, f, "enabled", b, sizeof b)
                       ? strcmp(b, "false") != 0 : 1;
      k++;
    }
    if (k) {
      plugins_set_list(list, k);
      printf("[sync] %d repos restored from profile %d cache\n", k, profile);
    }
    free(r);
  }
  cacheProfile = profile;
  snprintf(cacheOwner, sizeof cacheOwner, "%s", owner);
}

static char traktTok[300];
static int  hasTraktRem;

// Service keys that the account stores and the app used to read from the owner's file.
// MEASURED on the real account: the providers present are animeskip, debrid:*,
// introdb, mdblist and tmdb — and there is NO "trakt". The trakt reader stays here
// because the RPC is the same and the row shows up as soon as the web app writes it.
static char tmdbKey[120], mdbKey[120];
static int  hasTmdb, hasMdb;


// Counts from the last cycle, so the settings screen summary can tell
// the truth instead of an unqualified "synced". Watched and library stopped being ONLY a count
// — see the big note in the "read-only" section.
static int cWatched, cLib, cCollections, hasSettingsProfile, hasCatHome;

// The profile's settings blob, raw, waiting to be applied on the main thread — and,
// since the settings push (#85), KEPT after that: it is the BASE of the stitch
// that goes up. See settings_merge_blob.
// `applySettings` starts on: at startup there is no local change to
// preserve, and that is when the account has to dictate.
//
// ALLOCATED, and not a fixed vector. MEASURED on the TV with a real account: the blob
// did not fit in 4096 bytes and the app refused to apply it — the refusal was right
// (applying half the options would bring half the account and half the default), but the
// effect was that the feature simply did not work. The web app stores in the same
// object many more keys than this app knows, and picking a ceiling here is
// picking an account that will not work.
static char *settingsBlob;
static int  hasSettingsBlob;
static int  applySettings = 1;
// On-disk flag: the person already changed settings on this TV after the last
// sync_reapply_settings. Without it, EVERY startup began with applySettings=1
// and the account blob (still without the local changes — the TV does not push layout)
// overwrote ajustes.txt. See sync_protect_settings_local.
#define SY_SETTINGS_LOCAL "ajustes-locais.txt"

static void loadProtectionSettings(void) {
  static int already = 0;
  char *t;
  if (already) return;
  already = 1;
  t = data_read(SY_SETTINGS_LOCAL);
  if (t && t[0] == '1') {
    applySettings = 0;
    printf("[sync] local settings protected: account blob not reapplied this boot\n");
    fflush(stdout);
  }
  free(t);
}

// The home rows' order, raw, also waiting for the main thread. It is not
// counted like the other read-only ones: it is the person's home, and until now the
// response arrived, became a number in the summary and was thrown away.
static char *catHomeBlob;
static int   hasCatHomeBlob;
// The order cache is per profile. When the person switches profile, the
// previous order has to leave before the new one enters; when the app updates, it
// enters before the first network response.
static int catOrderCacheProfile = -1;
// Which profile the in-flight cycle belongs to, and what it left pending. See
// sync_start (request with the thread alive) and sync_step (repeat on finishing).
static int profileOfCycle, cycleInterrupted, requestWithThreadLive;
static char *colBlob;       // sync_pull_collections, lido por collections.c no fio principal
static int   hasColBlob;
// sync_pull_library and sync_pull_watched_items, raw, read by account_lib.c on the
// main thread. Keeping the body instead of counting is this issue's fix: the
// two responses were freed after being counted.
static char *bibBlob;
static int   hasBibBlob;
static char *watchedBlob;
static int   hasWatchedBlob;

// ---------------------------------------------------------------- utilitarios

static int ok2xx(const char *r, int st) { return r && st >= 200 && st < 300; }

// ---------------------------------------------------------------- addons

static void prefetchAddons(void) {
  char query[400], owner[80];
  char ownerOriginal[80];
  char *r;
  const char *p;
  int st = 0;
  if (!profiles_owner()[0]) return;
  snprintf(ownerOriginal, sizeof ownerOriginal, "%s", profiles_owner());
  cloud_url_escape(profiles_owner(), owner, sizeof owner);
  snprintf(query, sizeof query,
           "user_id=eq.%s&select=*&order=profile_id.asc,sort_order.asc", owner);
  r = session_table("addons", query, &st);
  if (!ok2xx(r, st)) { free(r); return; }
  if (!session_logged_in() || strcmp(ownerOriginal, profiles_owner())) {
    free(r);
    return;
  }
  nAddonsBefore = 0;
  for (p = js_root_array(r); p; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    int profile = (int)js_num(p, f, "profile_id", 0), q, k;
    char b[16];
    if (profile <= 0) continue;
    for (q = 0; q < nAddonsBefore && addonsBefore[q].profile != profile; q++);
    if (q == nAddonsBefore) {
      if (nAddonsBefore == ACCOUNT_PROFILE_MAX) continue;
      addonsBefore[q].profile = profile;
      addonsBefore[q].n = 0;
      nAddonsBefore++;
    }
    k = addonsBefore[q].n;
    if (k == SY_ADD_MAX) continue;
    memset(&addonsBefore[q].list[k], 0, sizeof addonsBefore[q].list[k]);
    if (!js_text(p, f, "url", addonsBefore[q].list[k].url,
                  sizeof addonsBefore[q].list[k].url)) continue;
    if (strlen(addonsBefore[q].list[k].url) == sizeof addonsBefore[q].list[k].url - 1)
      continue;
    js_text(p, f, "name", addonsBefore[q].list[k].name_str,
             sizeof addonsBefore[q].list[k].name_str);
    addonsBefore[q].list[k].active = js_raw(p, f, "enabled", b, sizeof b)
                                    ? strcmp(b, "false") != 0 : 1;
    addonsBefore[q].n++;
  }
  free(r);
  snprintf(ownerAddonsBefore, sizeof ownerAddonsBefore, "%s", ownerOriginal);
  addonsBeforeReady = 1;
  printf("[sync] %d addon list(s) prepared in the profile picker\n", nAddonsBefore);
}

static void pullAddons(void) {
  char query[400], owner[80], ownerOriginal[80];
  char *r;
  int st = 0, k = 0, profileSource;
  const char *p;

  if (!profiles_owner()[0]) return;
  addonsRemCut = 0;
  snprintf(ownerOriginal, sizeof ownerOriginal, "%s", profiles_owner());
  profileSource = profiles_active_addons();
  cloud_url_escape(profiles_owner(), owner, sizeof owner);
  // MEASURED: `sync_pull_addons` DOES NOT EXIST on this server (PGRST202), and the
  // `tv_addons` table does not either (PGRST205). The only path that answers is the
  // `addons` table, which is exactly the web app's happy path.
  // profiles_active_addons(), not profiles_active(): a profile marked
  // uses_primary_plugins READS profile 1's addons. Asking by its own index
  // the response came back empty and the profile opened with no addons at all.
  snprintf(query, sizeof query,
           "user_id=eq.%s&profile_id=eq.%d&select=*&order=sort_order.asc",
           owner, profileSource);
  // With the anonymous key RLS answers 401 "permission denied for table
  // addons": reading someone's rows requires the token of whoever is asking.
  r = session_table("addons", query, &st);
  if (!ok2xx(r, st)) {
    crashAddons = 1;
    if (r && cloud_error_missing(r)) printf("[sync] addons table missing\n");
    else if (st) printf("[sync] addons read: HTTP %d\n", st);
    free(r);
    return;
  }
  for (p = js_root_array(r); p && k < SY_ADD_MAX; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    char b[16];
    memset(&addonsRem[k], 0, sizeof addonsRem[k]);
    if (!js_text(p, f, "url", addonsRem[k].url, sizeof addonsRem[k].url)) continue;
    if (strlen(addonsRem[k].url) == sizeof addonsRem[k].url - 1) {
      addonsRemCut = 1;
      continue;
    }
    js_text(p, f, "name", addonsRem[k].name_str, sizeof addonsRem[k].name_str);
    // Absent counts as ON: that is how the web reads it, and an addon that disappears
    // because of a field the server did not send is worse than one extra.
    addonsRem[k].active = js_raw(p, f, "enabled", b, sizeof b)
                         ? (strcmp(b, "false") != 0) : 1;
    k++;
  }
  addonsRemCut |= p != NULL;
  if (addonsRemCut)
    printf("[sync] addons: partial list (count or URL limit), sending blocked\n");
  free(r);
  nAddonsRem = k;
  hasAddonsRem = 1;
  if (k && !addonsRemCut && profileOfCycle == profiles_active() &&
      !strcmp(ownerOriginal, profiles_owner()))
    storeAddonsCache(ownerOriginal, profileSource);
  // RECORDS THE REQUESTED PROFILE, and not just the result. The defect that led to this
  // line (secondary profile with "0 addons", report from Mane155) was a
  // WELL-FORMED request for the wrong profile: PostgREST answers 200 with an empty array,
  // with no error at all, and the log had not a single clue about which profile_id
  // had been queried. `perfil != ativo` with `0 line(s)` is the exact
  // signature of this class of error.
  printf("[sync] addons: profile %d (active %d) -> %d line(s)\n",
         profileSource, profiles_active(), k);
}

static void pullPlugins(void) {
  char query[400], owner[80], ownerOriginal[80];
  char *r;
  int st=0,k=0,profileSource;
  const char *p;
  if (!profiles_owner()[0]) return;
  snprintf(ownerOriginal,sizeof ownerOriginal,"%s",profiles_owner());
  profileSource=profiles_active_plugins();
  cloud_url_escape(profiles_owner(),owner,sizeof owner);
  snprintf(query,sizeof query,
    "user_id=eq.%s&profile_id=eq.%d&select=*&order=sort_order.asc",
    owner,profileSource);
  r=session_table("plugins",query,&st);
  if(!ok2xx(r,st)) {
    crashPlugins=1;
    if(st) printf("[sync] plugins read: HTTP %d\n",st);
    free(r); return;
  }
  for(p=js_root_array(r);p && k<PLUGIN_REPO_MAX;p=js_next(js_end(p))) {
    const char *f=js_end(p); char b[16];
    memset(&pluginsRem[k],0,sizeof pluginsRem[k]);
    if(!js_text(p,f,"url",pluginsRem[k].url,sizeof pluginsRem[k].url)) continue;
    js_text(p,f,"name",pluginsRem[k].name_str,sizeof pluginsRem[k].name_str);
    js_text(p,f,"repo_type",pluginsRem[k].kind,sizeof pluginsRem[k].kind);
    pluginsRem[k].active=js_raw(p,f,"enabled",b,sizeof b)?strcmp(b,"false")!=0:1;
    k++;
  }
  free(r);
  nPluginsRem=k; hasPluginsRem=1;
  if(k && profileOfCycle==profiles_active() &&
     !strcmp(ownerOriginal,profiles_owner()))
    storePluginsCache(ownerOriginal,profileSource);
  printf("[sync] plugins: profile %d (active %d) -> %d repo(s)\n",
         profileSource,profiles_active(),k);
}

static void pushAddons(void) {
  AddonRemote current[SY_ADD_MAX];
  Jsw w;
  char *r;
  int st = 0, n, i;

  if (addonsRemCut) {
    printf("[sync] addon send blocked: the account list exceeds %d\n",
           SY_ADD_MAX);
    return;
  }
  n = addons_export(current, SY_ADD_MAX);
  // An empty local list does NOT become a push. An empty push erases the person's addons on
  // all their devices, and "I have not loaded anything yet" is indistinguishable from
  // "the user removed everything" from this side.
  if (n <= 0) return;

  jsw_start(&w);
  jsw_obj_ini(&w);
  // The SAME profile as the read. Reading from profile 1 and writing to the current profile's
  // index would create a diverging copy on every sync; writing to 1 without reading from it
  // would overwrite the addons of whoever shares.
  jsw_ci(&w, "p_profile_id", profiles_active_addons());
  jsw_key(&w, "p_addons");
  jsw_arr_ini(&w);
  for (i = 0; i < n; i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w, "url", current[i].url);
    jsw_ci(&w, "sort_order", i);
    jsw_cb(&w, "enabled", current[i].active);
    if (current[i].name_str[0]) jsw_cs(&w, "name", current[i].name_str);
    jsw_obj_end(&w);
  }
  jsw_arr_end(&w);
  jsw_obj_end(&w);
  r = session_rpc("sync_push_addons", jsw_text_final(&w), &st);
  jsw_free(&w);
  if (!ok2xx(r, st)) printf("[sync] addon push failed (HTTP %d)\n", st);
  else dirtyAddons = 0;
  free(r);
}

// ---------------------------------------------------------------- credenciais

static void pullCredentials(void) {
  Jsw w;
  char *r;
  int st = 0;
  const char *p;

  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", profiles_active());
  jsw_obj_end(&w);
  r = session_rpc("sync_pull_provider_credentials", jsw_text_final(&w), &st);
  jsw_free(&w);
  if (!ok2xx(r, st)) { free(r); return; }

  // Trakt, debrid and mdblist share the SAME RPC, separated only by the
  // `provider` field. One read serves all three.
  for (p = js_root_array(r); p; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    char prov[48], cred[900];
    if (!js_text(p, f, "provider", prov, sizeof prov)) continue;
    if (!js_raw(p, f, "credential_json", cred, sizeof cred)) continue;
    if (!strcmp(prov, "trakt")) {
      // The credential_json may come as an OBJECT or as a JSON string — the web
      // handles both. Here it is enough to look for the key inside the raw text.
      char tk[300];
      if (js_text(cred, cred + strlen(cred), "access_token", tk, sizeof tk)) {
        snprintf(traktTok, sizeof traktTok, "%s", tk);
        hasTraktRem = 1;
      }
    }
    else if (!strcmp(prov, "tmdb")) {
      if (js_text(cred, cred + strlen(cred), "api_key", tmdbKey, sizeof tmdbKey))
        hasTmdb = 1;
    }
    else if (!strcmp(prov, "mdblist")) {
      if (js_text(cred, cred + strlen(cred), "api_key", mdbKey, sizeof mdbKey))
        hasMdb = 1;
    }
    else if (!strncmp(prov, "debrid:", 7)) {
      // The loose key serves to resolve a torrent without url (debrid.c). Whoever has
      // the key embedded in the addon URL is not affected: those already come with a url.
      char k[200];
      if (js_text(cred, cred + strlen(cred), "api_key", k, sizeof k))
        debrid_set_key(prov + 7, k);
    }
  }
  free(r);
}

// ---------------------------------------------------------------- progress
//
// Lives in sync_progress.c (pull/push/apply) on top of progress.c (the local record).
// It left here for two reasons: to have a test without bringing up the whole cycle, and
// because the format this file sent diverged from the web in three points
// (key, series type, time) — PLANO-PROGRESSO.md, Part 1.

// ---------------------------------------------------------------- so leitura

// THESE SURFACES WERE COUNTED AND THROWN AWAY, and that was the reported defect.
//
// What was written here before — "the native app has no screen of its own for
// them" — was true for SAVED and for WATCHED when this file
// was born, and stopped being so: the Library screen exists (src/library.c) and the
// "watched" history exists (cat_history_set_id). The code did not
// keep up. The effect measured by the reporter (@Haylefal, webOS 4) was an empty
// Library with the "LOCAL" badge on an account that had items: the response
// arrived, became a number in the settings summary and the body was freed.
//
// The other side of the rule still holds: the app PULLS and does not PUSH any
// of these. Pushing a list this app does not edit would send an empty list,
// and an empty list erases the data on the person's other devices (section 1.6, rule 2).
//
// An RPC the server does not have is NOT asked again — one trip per cycle,
// forever, against an error that never changes.
#define SY_MISSING 8
static const char *missing[SY_MISSING];
static int nMissing;

static int alreadyMissing(const char *func) {
  int i;
  for (i = 0; i < nMissing; i++)
    if (!strcmp(missing[i], func)) return 1;
  return 0;
}

// Pulls an array RPC, COUNTS the rows and KEEPS the body in *destino, for the
// main thread to interpret. Returns the count, or -1 when there was no useful
// response (and then *destino stays as it was).
//
// It replaced a `contarRpc` that only returned the number. The collections already showed
// why it was no good: to keep the body, they called the SAME RPC
// TWICE per cycle — once to count, once to store. The cycle had
// eight requests and one of them was an exact copy of the previous one.
//
// The body is NOT interpreted here. This is the network thread; touching the catalog, the
// collections or the rows from here is touching a vector that the draw code is reading
// at the same instant — the same reason the addons wait for sync_step.
static int pullBlob(const char *func, const char *body_text, char **dest) {
  char *r;
  int st = 0, k = 0;
  const char *p;
  if (alreadyMissing(func)) return -1;
  r = session_rpc(func, body_text, &st);
  if (!ok2xx(r, st)) {
    if (r && cloud_error_missing(r)) {
      printf("[sync] %s doesn't exist on this server\n", func);
      if (nMissing < SY_MISSING) missing[nMissing++] = func;
    } else if (st) {
      printf("[sync] %s: HTTP %d\n", func, st);
    }
    free(r);
    return -1;
  }
  for (p = js_root_array(r); p; p = js_next(js_end(p))) k++;
  if (dest) { free(*dest); *dest = r; }
  else free(r);
  return k;
}

// Appends the JSON array `pagina` to the end of the array `*acum` (both `[...]`, as
// every Supabase RPC answers). Returns 1 if it appended. Does not validate the JSON: the one that
// reads is contalib, with js.c, which already tolerates whatever comes.
static int pasteArray(char **accum, const char *page) {
  const char *a, *b, *fa;
  size_t in, nb;
  char *new_one;
  if (!*accum) return 0;
  a = strchr(page, '[');
  b = strrchr(page, ']');
  if (!a || !b || b <= a) return 0;
  a++;
  while (a < b && (unsigned char)*a <= ' ') a++;
  if (a >= b) return 1;                      // empty page: nothing to paste
  fa = strrchr(*accum, ']');
  if (!fa) return 0;
  in = (size_t)(fa - *accum);
  nb = (size_t)(b - a);
  new_one = (char *)malloc(in + nb + 3);
  if (!new_one) return 0;
  memcpy(new_one, *accum, in);
  // An empty accumulated array ("[]") gets no comma before the first item.
  { size_t z = in;
    while (z > 0 && (unsigned char)new_one[z - 1] <= ' ') z--;
    in = z;
    if (in > 0 && new_one[in - 1] != '[') new_one[in++] = ','; }
  memcpy(new_one + in, a, nb);
  new_one[in + nb] = ']';
  new_one[in + nb + 1] = 0;
  free(*accum);
  *accum = new_one;
  return 1;
}

// The whole `sync_pull_library`, in ACCOUNT_LIB_PAGE pages, until one comes
// incomplete or ACCOUNT_LIB_PAGES pages. Returns the total rows (-1 when
// the FIRST page failed — the following ones failing only shorten the list, and
// a short list is still better than none: contalib keeps the most recent of
// what arrived).
static int pullLibrary(int profile, char **dest) {
  char body_text[160];
  char *accum = NULL, *page2 = NULL;
  int page, total = 0, c;
  for (page = 0; page < ACCOUNT_LIB_PAGES; page++) {
    snprintf(body_text, sizeof body_text,
             "{\"p_profile_id\":%d,\"p_limit\":%d,\"p_offset\":%d}",
             profile, ACCOUNT_LIB_PAGE, page * ACCOUNT_LIB_PAGE);
    c = pullBlob("sync_pull_library", body_text, page ? &page2 : &accum);
    if (c < 0) {
      if (!page) return -1;
      printf("[sync] library: page %d failed; keeping %d lines\n",
             page + 1, total);
      break;
    }
    if (page && page2) {
      if (!pasteArray(&accum, page2)) {
        printf("[sync] library: page %d didn't stick; keeping %d lines\n",
               page + 1, total);
        free(page2); page2 = NULL;
        break;
      }
      free(page2); page2 = NULL;
    }
    total += c;
    if (c < ACCOUNT_LIB_PAGE) break;
    if (page + 1 == ACCOUNT_LIB_PAGES)
      printf("[sync] library: %d lines downloaded and the account has more; the "
             "rest was not requested\n", total);
  }
  free(page2);
  if (dest) { free(*dest); *dest = accum; }
  else free(accum);
  return total;
}

// The settings blob is NOT counted, it is read: it is the person's layout. Until now
// this RPC only fed a number in the summary, and the ~40 preferences came from
// the defaults transcribed by hand from the profile of whoever built the package.
static int pullSettingsProfile(const char *body_text) {
  char *r;
  int st = 0, ok = 0;
  const char *p;
  loadProtectionSettings();
  // ALWAYS PULLS, even with local protection on — and that is this version's
  // change. The blob is the BASE of the upward stitch: without it, pushSettings has
  // nothing to rewrite and would stay silent forever, precisely on the TV that
  // just protected the local settings. What the protection decides now is only whether
  // the blob is APPLIED (hasSettingsBlob below), not whether it is fetched.
  r = session_rpc("sync_pull_profile_settings_blob", body_text, &st);
  if (!ok2xx(r, st)) { free(r); return 0; }
  // The response is [{ "settings_json": { ... } }]; what matters is the object
  // inside, raw and WHOLE.
  p = js_root_array(r);
  if (p) {
    const char *endObj = js_end(p);
    const char *k = strstr(p, "\"settings_json\"");
    if (k && k < endObj) {
      const char *v = strchr(k, ':');
      if (v) {
        v++;
        while (*v && (unsigned char)*v <= ' ') v++;
        if (*v == '{') {
          const char *f = js_end(v);
          size_t n = (size_t)(f - v);
          char *new_one = (char *)malloc(n + 1);
          if (new_one) {
            memcpy(new_one, v, n);
            new_one[n] = 0;
            free(settingsBlob);
            settingsBlob = new_one;
            hasSettingsBlob = applySettings;
            ok = 1;
            printf("[sync] settings blob: %d bytes\n", (int)n);
          }
        } else {
          // The web also accepts the blob as a serialized JSON STRING. This
          // server returns an object; if one day it returns a string, the right thing is to
          // say so, not to apply a piece.
          printf("[sync] settings blob didn't come as an object; not applied\n");
        }
      }
    }
  }
  free(r);
  return ok;
}

// SETTINGS FROM THIS TV -> ACCOUNT (#85). Pushes the STITCHED blob: what came from the
// account, with the local values written over the keys this app
// knows. See settings_merge_blob for the rule on what goes up.
//
// THREE LOCKS, all against the same family of defect — the device erasing data from the
// account:
//   1. NO BASE, NO PUSH. If no pull for this profile brought a blob (network down,
//      first startup, profile with no saved settings), there is nothing to stitch and
//      nothing is sent. Building a blob from scratch here would send this app's ~40 keys
//      and erase all the others from the account — the "empty list erases
//      everything" of section 1.6, in its settings version.
//   2. AFTER THIS SAME CYCLE'S PULL. The base is always the newest the
//      server gave, so what only the web changed is not overwritten by an old blob
//      kept in memory.
//   3. ONLY A KEY THAT ALREADY EXISTS, only its value (settings_merge_blob).
//
// The stored base is swapped for what was ACCEPTED: without that, the next cycle
// would stitch over a blob the server no longer has and would send the same
// difference again.
static void pushSettings(void) {
  char *merged = NULL, *r;
  Jsw w;
  int st = 0;
  if (!dirtySettings) return;
  if (alreadyMissing("sync_push_profile_settings_blob")) return;
  if (!settingsBlob) {
    printf("[sync] local settings pending, but no account blob to stitch: nothing sent\n");
    return;
  }
  if (settings_merge_blob(settingsBlob, &merged) <= 0 || !merged) {
    // Nothing different from what the account already has: pending resolved without a trip.
    free(merged);
    dirtySettings = 0;
    return;
  }
  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", profiles_active());
  jsw_cs(&w, "p_platform", "tv");
  jsw_key(&w, "p_settings_json");
  jsw_raw(&w, merged);
  jsw_obj_end(&w);
  r = session_rpc("sync_push_profile_settings_blob", jsw_text_final(&w), &st);
  jsw_free(&w);
  if (ok2xx(r, st)) {
    dirtySettings = 0;
    free(settingsBlob);
    settingsBlob = merged;
    // Does NOT set hasSettingsBlob: the blob now IS the local state: applying it
    // would be work to change nothing.
    printf("[sync] this TV's settings saved in the account\n");
  } else {
    free(merged);
    if (r && cloud_error_missing(r)) {
      // THE SERVER DOES NOT HAVE THE FUNCTION. It is the case that keeps `ajustes-locais.txt`
      // existing: without push, the only defense against the next startup undoing
      // the local change remains not applying the blob.
      printf("[sync] sync_push_profile_settings_blob doesn't exist on this server: "
             "settings stay local (ajustes-locais.txt)\n");
      if (nMissing < SY_MISSING)
        missing[nMissing++] = "sync_push_profile_settings_blob";
    } else {
      // `dirtySettings` STAYS ON: 5xx and network down are to be retried on the
      // next cycle. A 4xx stays too — it is cheap, and the cycle is 5 minutes.
      printf("[sync] settings push failed (HTTP %d)\n", st);
    }
  }
  free(r);
}

// The whole response is stored, not interpreted here: the one that reads is cat_order.c,
// on the main thread. Interpreting on this thread is changing the order of the rows in the middle of
// a frame that is already drawing the home — the same reason that makes the addons
// wait for sync_step.
static int pullCatHome(const char *body_text) {
  char *r;
  int st = 0;
  if (alreadyMissing("sync_pull_home_catalog_settings")) return 0;
  r = session_rpc("sync_pull_home_catalog_settings", body_text, &st);
  if (!ok2xx(r, st)) {
    // PRINTS, as the contarRpc that used to be here already did. Without this line
    // the missing RPC and the empty response have the SAME symptom in the log —
    // silence — and that is exactly what happened on the first deploy: there was no way
    // to tell whether the server lacks the function or the account configured no
    // order at all. One case is a server limitation, the other is the app
    // working; confusing them costs an investigation session.
    printf("[sync] catalog order: HTTP %d%s\n", st,
           (r && cloud_error_missing(r)) ? " (function doesn't exist on this server)" : "");
    if (r && cloud_error_missing(r) && nMissing < SY_MISSING)
      missing[nMissing++] = "sync_pull_home_catalog_settings";
    free(r);
    return 0;
  }
  free(catHomeBlob);
  catHomeBlob = r;          // the main thread frees it after reading
  hasCatHomeBlob = 1;
  return 1;
}

static void pullSoRead(void) {
  char body_text[160];
  int profile = profiles_active();

  snprintf(body_text, sizeof body_text, "{\"p_profile_id\":%d}", profile);
  cCollections = pullBlob("sync_pull_collections", body_text, &colBlob);
  if (cCollections > 0) hasColBlob = 1;
  if (cloud_brake_active()) return;

  // THE LIBRARY IS PAGINATED, and the old code did not send the page.
  //
  // READ in the web app (NuvioWeb-0.3.38-beta,
  // js/core/profile/savedLibrarySyncService.js:7): the service it calls
  // "saved library" uses the RPC `sync_pull_library` with
  // { p_profile_id, p_limit, p_offset } and sums pages of 500 until one comes
  // incomplete.
  //
  // THE DEAD CALL THAT LEFT HERE: there was a second request to
  // `sync_pull_saved_library`, with these same parameters. That function does not
  // exist — not on this server (PGRST202, measured and recorded in section 1.4 of
  // PLANO-CONTA-SYNC.md, line 114) nor anywhere else: the web itself,
  // in the file above, calls `sync_pull_library`. The table in section 1.4 lists
  // "Library" and "Saved library" as two surfaces; they are the SAME, and the
  // old code had the two halves swapped — it called `sync_pull_library`
  // without the page parameters and `sync_pull_saved_library` with them.
  //
  // PAGES UNTIL ONE COMES INCOMPLETE, like the web. It was ONE page of the ceiling's size
  // (200), and that hid the newly saved title for whoever has more than that:
  // the server does not promise an order, so the first page is not the newest
  // ones (issue from Owlphibia29, "the counter never went past 205"). The pages
  // are GLUED into a single array and contalib keeps the most recent ACCOUNT_LIB_MAX.
  cLib = pullLibrary(profile, &bibBlob);
  if (cLib >= 0) hasBibBlob = 1;
  if (cloud_brake_active()) return;

  // MEASURED: `p_page` starts at 1. With 0 the server answers 400 "OFFSET must
  // not be negative" — its calculation is (p_page - 1) * p_page_size.
  // 900 is the web's page size (WATCHED_ITEMS_PAGE_SIZE), not a number
  // picked here.
  snprintf(body_text, sizeof body_text,
           "{\"p_profile_id\":%d,\"p_page\":1,\"p_page_size\":900}", profile);
  cWatched = pullBlob("sync_pull_watched_items", body_text, &watchedBlob);
  if (cWatched >= 0) hasWatchedBlob = 1;
  if (cloud_brake_active()) return;

  snprintf(body_text, sizeof body_text,
           "{\"p_profile_id\":%d,\"p_platform\":\"tv\"}", profile);
  hasSettingsProfile = pullSettingsProfile(body_text);
  if (cloud_brake_active()) return;

  snprintf(body_text, sizeof body_text,
           "{\"p_profile_id\":%d,\"p_platform\":\"home_catalog_shared\"}", profile);
  hasCatHome = pullCatHome(body_text);
}

// ---------------------------------------------------------------- ciclo

static void *run(void *u) {
  (void)u;
  crashAddons = crashPlugins = 0;
  profiles_pull();
  if (cloud_brake_active()) {
    snprintf(summary, sizeof summary, "no connection to the account; retrying");
    state = SYNC_FAILED;
    threadReady = 1;
    return NULL;
  }
  if (profiles_needs_choose()) prefetchAddons();
  // PENDING PROFILE CHOICE: STOP HERE, and do not guess profile 1.
  //
  // Issue #19, "Random Profile Data Appears Briefly Before My Trakt Profile
  // Loads". Everything else in this cycle is PER PROFILE — addons, credentials,
  // progress, library, watched, collections, settings, home catalogs; each
  // RPC carries p_profile_id. `ativo` is born as 1 (profiles.c) and only becomes the real
  // profile when someone chooses. On an account with more than one profile and no
  // saved choice ON THIS TV, the first cycle pulled everything from profile 1, the home
  // was built with its data, the person chose their profile and everything switched —
  // which is exactly what the reporter describes and filmed.
  //
  // This WAS KNOWN and was written in app.c, at the point that runs the second
  // cycle: "brings THIS profile's addons and progress, and not profile 1's that the
  // first cycle picked up for lack of a choice". The second round fixed the
  // data; it did not fix what the person had already seen on screen.
  //
  // An empty home for a few seconds is better than another profile's home. And it
  // costs nothing for whoever already chose: with a saved profile, profiles_needs_choose()
  // is false and the cycle proceeds in full, as always. app.c opens the choice screen
  // and calls sync_start() again as soon as there is a choice.
  if (profiles_needs_choose()) {
    printf("[sync] cycle interrupted: %d profiles and none chosen on this TV\n",
           profiles_n());
    fflush(stdout);
    snprintf(summary, sizeof summary, "waiting for a profile to be chosen");
    cycleInterrupted = 1;
    state = SYNC_READY;
    threadReady = 1;
    return NULL;
  }
  // Read AFTER the gate: when the person answers while profiles_pull
  // is still in flight, this cycle already proceeds with the chosen profile.
  profileOfCycle = profiles_active();
  pullAddons();
  // THE ADDONS ARE THE CYCLE'S SECOND RPC, AND WERE APPLIED ON ITS LAST LINE.
  //
  // MEASURED ON THE C9, at startup with an account: the account's addons arrive in ~2 s and
  // were applied at t=28 s, because sync_step only looks at the buffer when
  // `threadReady` — and `threadReady` is the end of run(), after pullSoRead(),
  // which makes seven RPCs. The effect was not delay, it was REDONE WORK: the
  // discovery started at t=0.8 s with the LOCAL addons, spent 24 s (14 s of
  // Trakt in series + 7 s of manifests) to publish the home, and then this cycle's
  // `remontar` threw everything away and redid it with the account's 7 addons,
  // finishing at t=40 s. Two complete rounds, and the first was useless —
  // in a distributed package it does not even have a local addon to use.
  //
  // Publishing here, the remontar happens with ~1.5 s of work thrown away instead
  // of 27 s.
  //
  // ONLY WHEN THERE IS NO PENDING LOCAL CHANGE. With `dirtyAddons`, the old order is
  // the right one: `pushAddons` (below) sends THIS TV's list, with the
  // addon the person just turned on, and only then is the account's list
  // applied. Anticipating there would overwrite the choice before it was sent,
  // and the person would see their own tap disappear.
  if (hasAddonsRem && !dirtyAddons) addonsEarly = 1;
  pullPlugins();
  if (hasPluginsRem) pluginsEarly = 1;
  if (cloud_brake_active()) {
    snprintf(summary, sizeof summary, "account unavailable; using saved sources");
    state = SYNC_FAILED;
    threadReady = 1;
    return NULL;
  }
  pullCredentials();
  if (cloud_brake_active()) {
    snprintf(summary, sizeof summary, "account unavailable; using saved data");
    state = SYNC_FAILED;
    threadReady = 1;
    return NULL;
  }
  sync_progress_pull();
  if (cloud_brake_active()) {
    snprintf(summary, sizeof summary, "account unavailable; using saved data");
    state = SYNC_FAILED;
    threadReady = 1;
    return NULL;
  }
  pullSoRead();
  if (cloud_brake_active()) {
    snprintf(summary, sizeof summary, "account unavailable; using saved data");
    state = SYNC_FAILED;
    threadReady = 1;
    return NULL;
  }
  // Push AFTER pull, like the web's startupSyncService: pulling after
  // pushing would make the device overwrite with what it itself sent.
  // What was pulled is NOT applied here, but in sync_step, on the main thread — and
  // there the rule is "local pending wins": what was watched between the pull and the
  // push does not go back.
  // THE PERSON SWITCHED PROFILE IN THE MIDDLE OF THE CYCLE: nothing goes up. Each push carries
  // p_profile_id = profiles_active() (now the NEW profile), but the stitch's base
  // (the settings blob, the addon list) came from the PREVIOUS profile — going up
  // would be writing profile 1 into profile 2 on the account. sync_step discards what
  // was pulled and asks for the right round.
  if (profiles_active() != profileOfCycle) {
    printf("[sync] profile switched midway through the cycle (%d -> %d): nothing uploads\n",
           profileOfCycle, profiles_active());
    fflush(stdout);
    snprintf(summary, sizeof summary, "profile changed; syncing again");
    state = SYNC_READY;
    threadReady = 1;
    return NULL;
  }
  if (dirtyAddons) pushAddons();
  // AFTER pullSoRead, for the same reason as the addons and with an aggravating factor:
  // the stitch's base is the blob that just arrived. See pushSettings.
  pushSettings();
  // Always, not only when `dirtyProgress`: rows migrated from the old format
  // are born pending without anyone having marked anything.
  if (sync_progress_push() >= 0) dirtyProgress = 0;

  // Picked here rather than through i18n(): this runs off the UI thread, and
  // the counts make the final string impossible to match as a table key.
  snprintf(summary, sizeof summary,
           settings_lang_english()
             ? "%d addons · %d in progress · %d watched · %d in list · %d collections%s"
             : "%d addons · %d progressos · %d vistos · %d na lista · %d coleções%s",
           nAddonsRem, sync_progress_pulled(), cWatched < 0 ? 0 : cWatched,
           cLib < 0 ? 0 : cLib, cCollections < 0 ? 0 : cCollections,
           hasTraktRem ? " · Trakt" : "");
  if (crashAddons || crashPlugins) {
    // Whole sentences, not a "%s" format: this runs off the UI thread, so the
    // text is translated when drawn, and only a complete string matches a key.
    snprintf(summary, sizeof summary, "%s",
             crashAddons && crashPlugins ? "failed to update addons and plugins; retrying soon" :
             crashAddons ? "failed to update addons; retrying soon" :
                           "failed to update plugins; retrying soon");
    state = SYNC_FAILED;
  } else state = SYNC_READY;
  threadReady = 1;
  return NULL;
}

// THE LOCAL ORDER DOES NOT DEPEND ON THE NETWORK, AND ALSO DOES NOT DEPEND ON THE THREAD (#125).
//
// This used to live AFTER `if (threadLive) return` in sync_start. Startup with
// a multi-profile account calls sync_start with the saved profile, the thread stops at
// "cycle interrupted" waiting for the question, and the person answers. If they
// answer before sync_step sees the thread finish — the question opens from the profile
// cache on the first frame, and profiles_pull is still on the network —, the
// chosen profile's sync_start returned on the first line: the chosen profile's
// cache was never read, and the home stayed in the saved profile's order (or the
// default) until the account blob arrived and reordered everything. MEASURED in
// tests/syncordem.sh, session 5: saved 1, picks 2 with the thread alive -> no
// "ordem restaurada ... (perfil 2)", and afterwards "3 na ordem da conta" + "ordem
// guardada" — the same pair of lines as the field logs.
//
// Restore also before the brake, as before: on a boot after an update, with no
// internet or with the server paused, the Home still needs to open with the
// choice that was already on the device.
//
// REBUILD ALSO WHEN THE NEW PROFILE HAS NO CACHE, if there was an order in
// memory: cat_order_cache_load forgets the previous order before reading, and the
// home would stay drawn in the OTHER profile's order until the network answered.
static void restoreOrderLocal(void) {
  int had, changed;
  if (!session_logged_in() || catOrderCacheProfile == profiles_active()) return;
  had = cat_order_has_order();
  changed = cat_order_cache_load(profiles_active(), session_user());
  catOrderCacheProfile = profiles_active();
  if (changed || had) desc_rebuild_rows();
}

void sync_start(void) {
  restoreOrderLocal();
  if (!session_logged_in()) return;
  restoreSourcesCache();
  // A REQUEST WITH THE THREAD ALIVE IS NOT LOST. Returning quietly left a hole: the
  // thread that was in flight may be precisely the one interrupted by the profile
  // question, and then the chosen profile's complete cycle only started with
  // sync_periodic, five minutes later (the interrupted cycle sets
  // SYNC_READY and counts as `lastOk`). sync_step decides, when the thread
  // finishes, whether another round is needed.
  if (threadLive) { requestWithThreadLive = 1; return; }
  requestWithThreadLive = 0;
  if (cloud_brake_active()) return;
  cycleInterrupted = 0;
  profileOfCycle = profiles_active();
  state = SYNC_RUNNING;
  threadReady = 0;
  if (pthread_create(&thread, NULL, run, NULL) == 0) { pthread_detach(thread); threadLive = 1; }
  else { state = SYNC_FAILED; snprintf(summary, sizeof summary, "no connection to sync"); }
}

// One automatic cycle, if the interval has passed. Returns 1 when it fired.
// Separate from sync_step because the caller knows whether the time is right: during
// playback it is NOT — a burst of HTTP in the middle of the video competes for CPU and network
// with the decoder, and a picture stutter costs more than 5 minutes of
// progress delay.
int sync_periodic(unsigned nowMs) {
  if (!session_logged_in() || threadLive) return 0;
  if (cloud_brake_active()) return 0;
  // With no successful cycle yet, whoever calls sync_start is in charge
  // — there is no point insisting on top of a failure that the brake is already holding.
  if (state == SYNC_FAILED) {
    if (nowMs - lastError < 30000u) return 0;
    sync_start();
    return 1;
  }
  if (!lastOk) return 0;
  if (nowMs - lastOk < SYNC_INTERVAL_MS) return 0;
  sync_start();
  return 1;
}

void sync_step(unsigned nowMs) {
  restoreSourcesCache();
  // The profiles screen's cycle finished. Apply only the group whose origin
  // matches the confirmed profile (including inheritance from the primary).
  if (addonsBeforeReady && !profiles_needs_choose() &&
      session_logged_in()) {
    int q, source2 = profiles_active_addons();
    if (!dirtyAddons && !strcmp(ownerAddonsBefore, profiles_owner()))
      for (q = 0; q < nAddonsBefore; q++)
        if (addonsBefore[q].profile == source2 && addonsBefore[q].n > 0) {
          int profilePrev = addons_profile_da_list();
          int changed = addons_set_list(addonsBefore[q].list, addonsBefore[q].n);
          addons_mark_da_account(profiles_active());
          if (changed) desc_repeat_addons();
          if (changed || profilePrev != profiles_active()) desc_redo_resume();
          break;
        }
    memset(addonsBefore, 0, sizeof addonsBefore);
    nAddonsBefore = addonsBeforeReady = 0;
    ownerAddonsBefore[0] = 0;
  }
  // BEFORE THE `threadReady` GATE: see the comment in run(). The rest of the
  // cycle is still applied all at once, at the end — only the addons go
  // ahead, because only they change WHAT the discovery will fetch.
  if (addonsEarly) {
    addonsEarly = 0;
    if (hasAddonsRem && profileOfCycle == profiles_active()) {
      // _addons: the round that has not read the list yet (the startup and
      // profile choice case) answers the request by itself, without being thrown away.
      // The list is valid for pruning rows ONLY AFTER being marked as this
      // profile's — and before desc_repeat_addons, so the round it triggers
      // can already prune. See addons_mark_da_account.
      { int profilePrev = addons_profile_da_list();
        int changed = addons_set_list(addonsRem, nAddonsRem);
        if (nAddonsRem > 0) addons_mark_da_account(profileOfCycle);
        if (changed) desc_repeat_addons();
        if (nAddonsRem > 0 && (changed || profilePrev != profiles_active()))
          desc_redo_resume(); }
      hasAddonsRem = 0;
    }
  }
  // Local repositories and the ones that came from the account stay available even if
  // library, history or settings are still syncing.
  if (pluginsEarly) {
    pluginsEarly = 0;
    if (hasPluginsRem && profileOfCycle == profiles_active()) {
      plugins_local_profile(profiles_owner(), profiles_active_plugins());
      plugins_set_list(pluginsRem, nPluginsRem);
      hasPluginsRem = 0;
    }
  }
  // ALSO BEFORE THE GATE, and for a different reason than the addons': the
  // discovery republishes the whole catalog several times per cycle
  // (cat_set_all), and each republication erases the items the account
  // added. Without this line the account Library worked from the end of the sync
  // until the end of the discovery and then emptied itself — an
  // intermittent and silent defect, which is the worst kind this area produces.
  //
  // Cost in the common case: an integer comparison (cat_n) and a 16-byte strcmp.
  // Nothing is redone while the catalog is the same.
  account_lib_reconcile();
  if (!threadLive || !threadReady) return;
  threadLive = 0;
  threadReady = 0;
  if (state == SYNC_FAILED) lastError = nowMs;

  // THE WHOLE CYCLE BELONGS TO ONE PROFILE. Switching profile with the thread in flight (the
  // person enters 1 and goes back to 2 before the cycle ends) made profile 1's cycle
  // be applied to 2: collections, library, watched, Trakt credential and
  // PROGRESS — prog_apply_remote writes with profiles_active(), so 1's rows
  // went into the file as if they were 2's and 2's "Continue watching"
  // became 1's (measured on the owner's C9, 24/09: 103 rows accepted).
  // Discard everything and ask for the right profile's round; what was already on screen
  // is the new profile's (invalidateProfile in app.c).
  if (!cycleInterrupted && profileOfCycle != profiles_active()) {
    printf("[sync] profile %d cycle discarded: the active profile is now %d\n",
           profileOfCycle, profiles_active());
    fflush(stdout);
    hasAddonsRem = 0;
    hasPluginsRem = 0;
    hasTraktRem = 0; traktTok[0] = 0;
    hasTmdb = hasMdb = 0;
    free(catHomeBlob); catHomeBlob = NULL; hasCatHomeBlob = 0;
    free(colBlob);     colBlob = NULL;     hasColBlob = 0;
    free(bibBlob);     bibBlob = NULL;     hasBibBlob = 0;
    free(watchedBlob);  watchedBlob = NULL;  hasWatchedBlob = 0;
    hasSettingsBlob = 0;
    sync_progress_forget();
    requestWithThreadLive = 0;
    sync_start();
    return;
  }

  // A credential that changes the catalog's CONTENT forces a rebuild. It applies
  // to Trakt (own rows) and to addons (they are the catalogs' source).
  // The TMDB and mdblist keys only enrich what is already there.
  // TWO SIGNALS, and not one. `remontar` lumped together four causes with very
  // different costs: addons and Trakt change WHAT TO FETCH and require a new network
  // cycle; catalog order and collections change only WHICH ROWS EXIST and in what
  // sequence — no item changes. Triggering desc_repeat() because of the last two
  // redid Trakt and all the manifests for nothing, and since the new cycle
  // publishes a different set from the previous one, the home loaded one catalog,
  // swapped it for another and only then settled on the final order.
  { int rebuild = 0, soRows = 0, soAddons = 0;
  // ONLY REBUILD WHEN THE LIST ACTUALLY CHANGED. Setting `remontar` because the
  // response arrived caused a complete discovery cycle every five minutes
  // with an identical list — see listSame in addons.c.
  if (hasAddonsRem) {
    int profilePrev = addons_profile_da_list();
    if (addons_set_list(addonsRem, nAddonsRem)) soAddons = 1;
    // The other profile's cycle was already discarded above: this list is the active one's.
    if (nAddonsRem > 0) addons_mark_da_account(profileOfCycle);
    if (nAddonsRem > 0 && (soAddons || profilePrev != profiles_active()))
      desc_redo_resume();
    hasAddonsRem = 0;
  }
  if (hasPluginsRem) {
    plugins_local_profile(profiles_owner(),profiles_active_plugins());
    plugins_set_list(pluginsRem,nPluginsRem);
    hasPluginsRem=0;
  }
  // A link made ON THIS TV beats what the account sends: the server does not accept the
  // push of "trakt" (400 22023), so the account's row may be an old, expired
  // token — applying it over the new one returned 401 on everything right
  // after the person had just authorized.
  // "ON THIS TV" MEANS "THIS PROFILE ON THIS TV": the local link is per profile
  // (trakt-p<N>.txt, trakt_auth.c) and trakt_auth_state() is the active profile's. The
  // account credential of this cycle is also the active profile's — another
  // profile's cycle was already discarded above —, so profile 2 without a local link receives
  // THEIR account's Trakt, and never profile 1's local link.
  // THE SAME CREDENTIAL AGAIN DOES NOT REBUILD. The account sends the Trakt token on
  // EVERY cycle, and `remontar` was always set: one desc_repeat per sync — every
  // five minutes a whole network cycle, and at startup the in-flight assembly
  // discarded ("remontagem pedida no meio") over a credential it was
  // already using.
  if (hasTraktRem)  { if (trakt_auth_state() != TRA_ON) {
                        if (!trakt_credential_same(traktTok, cloud_trakt_client())) {
                          trakt_set(traktTok, cloud_trakt_client()); rebuild = 1; } }
                      else printf("[sync] trakt: local link kept, account credential ignored\n");
                      hasTraktRem = 0; }
  if (hasTmdb)      { desc_tmdb_set(tmdbKey);   hasTmdb = 0; }
  if (hasMdb)       { extras_set_key(mdbKey); hasMdb = 0; }
  // The home's order goes into the SAME remontar, and only when it actually CHANGED.
  // One rebuild per sync cycle would cost the whole home every 5 minutes,
  // and this TV's jank baseline has no room for that; two rebuilds in the same
  // frame (addons and order) would cost double for nothing.
  if (hasCatHomeBlob && catHomeBlob) {
    if (cat_order_read(catHomeBlob)) {
      cat_order_cache_write(profiles_active(), session_user(), catHomeBlob);
      if (cat_order_has_hide_not_released())
        settings_set_hide_not_released(cat_order_hide_not_released());
      // `hide_catalog_underline` is read and NOT applied: there is no catalog
      // underline drawn in this app. Reading it already avoids confusing "the account did not
      // send it" with "the account sent false" when the row gets a label.
      soRows = 1;
    }
    free(catHomeBlob);
    catHomeBlob = NULL;
    hasCatHomeBlob = 0;
  }
  if (hasColBlob && colBlob) {
    if (col_set_json(colBlob) > 0) soRows = 1;
    free(colBlob); colBlob = NULL; hasColBlob = 0;
  }
  // THE ACCOUNT'S LIBRARY. Reading and applying are separate steps on purpose:
  // account_lib_read_library may REFUSE the response (empty remote list with a
  // stored list — section 1.6, rule 1), and in that case what is already in the
  // catalog stays where it is.
  //
  // It does NOT set `remontar` nor `soRows`: the account's items go at the end of the
  // item vector and neither create nor reorder any row. Asking for a
  // rebuild here would cost the entire network cycle for nothing, every five
  // minutes — it was the mistake the catalog order already made in this file.
  //
  // WHAT THIS STILL DOES NOT DO, written down so it is not a surprise: removing a title
  // with the detail's "+" talks to TRAKT (app.c), not to the account. The row
  // stays in `sync_pull_library` and comes back on the next cycle. Closing that
  // requires `sync_push_library`, which this app does not have — and cannot gain it
  // just like that: a push of the LOCAL list before the first pull arrives
  // would send a short list and erase items on the person's other devices
  // (section 1.6, rule 2). The right path is a DELETE push by key, as
  // `sync_delete_watched_items` does with watched.
  if (hasBibBlob && bibBlob) {
    if (account_lib_read_library(bibBlob) > 0) account_lib_apply_catalog();
    free(bibBlob); bibBlob = NULL; hasBibBlob = 0;
  }
  // THE ACCOUNT'S WATCHED, and only when Trakt is NOT live.
  //
  // It is what the web does: `shouldUseSupabaseWatchProgressSync` in
  // js/core/profile/watchedItemsSyncService.js skips this whole sync
  // when a provider (Trakt or Simkl) is chosen. The reason here is concrete: Trakt's
  // history is written by the app itself when the person marks something on the
  // TV (trakt.c, cat_history_set_id after the 2xx), and an old account row
  // applied on top would undo that mark on the next cycle — the person
  // would unmark a title and it would come back marked on its own.
  //
  // Without Trakt, this is the ONLY source of "watched" the app has, and until now
  // it did not exist: it was the same complaint from the issue from another angle.
  if (hasWatchedBlob && watchedBlob) {
    if (account_lib_read_watched(watchedBlob) > 0 && !trakt_active())
      account_lib_apply_watched();
    free(watchedBlob); watchedBlob = NULL; hasWatchedBlob = 0;
  }
  // Network only when what to fetch changes. When both change in the same
  // cycle, the network cycle already rebuilds the rows at the end — there is nothing to add.
  // A new credential asks for the whole round again (the Trakt already read is the old one);
  // only the addon list, not always — see desc_repeat_addons.
  if (rebuild) desc_repeat();
  else if (soAddons) desc_repeat_addons();
  else if (soRows) desc_rebuild_rows(); }
  if (hasSettingsBlob && settingsBlob) {
    settings_apply_blob(settingsBlob);
    // THE BLOB IS NOT FREED HERE (changed in #85): it is the base of the stitch that
    // goes up on the next cycle. Whoever frees it is the next pull, which replaces it,
    // and logout.
    hasSettingsBlob = 0;
    applySettings = 0;   // from here on, what the person changes on the TV stays
  }
  // Account progress: progress.c decides row by row (local pending wins,
  // otherwise the newest), keeps even what has no title in the catalog yet, and
  // the catalog receives only what was accepted.
  // A newly accepted one rebuilds the row: without this, what the phone watched only showed up
  // in "Continue watching" on the next discovery cycle (issue #38).
  if (sync_progress_apply(NULL) > 0) desc_redo_resume();
  if (state == SYNC_READY) lastOk = nowMs;
  // THE ROUND THAT WAS REQUESTED WITH THE THREAD ALIVE. Only when it serves a purpose: the
  // cycle that just ended stopped at the profile question (and the question has already been
  // answered) or pulled for a profile that is no longer the active one. When the
  // person answers during profiles_pull, the cycle itself proceeds in full with the
  // chosen profile — repeating there would be the network cycle twice for nothing.
  if (requestWithThreadLive) {
    requestWithThreadLive = 0;
    if ((cycleInterrupted && !profiles_needs_choose()) ||
        (!cycleInterrupted && profileOfCycle != profiles_active()))
      sync_start();
  }
}

SyncState  sync_state(void)      { return state; }
const char *sync_summary(void)      { return summary; }
unsigned    sync_last_ok(void)   { return lastOk; }
void        sync_dirty_progress(void) { dirtyProgress = 1; }
void        sync_dirty_addons(void)    { dirtyAddons = 1; }
// Provider that the server refused with "Unsupported provider credential": today's
// server does not store trakt/simkl, and the response does not change until the app
// restarts. Asking again at every token renewal was a 400 in the log per
// cycle, always the same. Notes the provider and stops asking this session; the
// link remains valid on this TV, stored on disk.
#define SY_CRED_REFUSED 4
static char credRefused[SY_CRED_REFUSED][16];
static int nCredRefused;

static int credAlreadyRefused(const char *provider) {
  int i;
  for (i = 0; i < nCredRefused; i++)
    if (!strcmp(credRefused[i], provider)) return 1;
  return 0;
}

int sync_push_credential(const char *provider, const char *credJson) {
  Jsw w;
  char *r;
  int st = 0, ok;
  if (!session_logged_in() || !provider || !*provider || !credJson || !*credJson) return 0;
  // -1, like any 4xx refusal: the caller closes the pending item.
  if (credAlreadyRefused(provider)) return -1;
  jsw_start(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", profiles_active());
  jsw_cs(&w, "p_origin_client_id", data_client_id());
  jsw_key(&w, "p_credentials");
  jsw_arr_ini(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "provider", provider);
  jsw_key(&w, "credential_json");
  jsw_raw(&w, credJson);
  jsw_obj_end(&w);
  jsw_arr_end(&w);
  jsw_obj_end(&w);
  r = session_rpc("sync_push_provider_credentials", jsw_text_final(&w), &st);
  jsw_free(&w);
  ok = ok2xx(r, st) ? 1 : (st >= 400 && st < 500 ? -1 : 0);
  if (!ok2xx(r, st)) {
    printf("[sync] credential %s push failed (HTTP %d): %.200s\n", provider, st, r ? r : "");
    if (st == 400 && r && strstr(r, "Unsupported provider") && nCredRefused < SY_CRED_REFUSED) {
      snprintf(credRefused[nCredRefused++], sizeof credRefused[0], "%s", provider);
      printf("[sync] server doesn't accept credential %s: not trying again this session\n", provider);
    }
  } else printf("[sync] credential %s saved in the account\n", provider);
  free(r);
  return ok;
}

void sync_reapply_settings(void) {
  // The account or the active profile changed: release the pins of both groups so that each
  // surface then publishes the set belonging to the new context.
  art_cache_clear_refs();
  applySettings = 1;
  // The account sends again: local protection stops applying until the person touches something.
  data_erase(SY_SETTINGS_LOCAL);
  // AND THE UPWARD PENDING GOES WITH IT. This function is called on entering and when
  // SWITCHING PROFILE: a pending change from the previous profile pushed after the switch
  // would write one profile's values into the other's blob. The one in charge now is the
  // account; the person touching again marks again.
  dirtySettings = 0;
  // The old base belongs to the old profile. Releasing it here also prevents a push in the
  // first cycle from stitching over another profile's blob.
  free(settingsBlob);
  settingsBlob = NULL;
  hasSettingsBlob = 0;
}

void sync_protect_settings_local(void) {
  applySettings = 0;
  data_write(SY_SETTINGS_LOCAL, "1\n");
  // AND MARKS FOR UPLOAD (#85). The two things go together on purpose: the
  // protection holds the account blob UNTIL the push happens, and the push is what
  // resolves the divergence at the source. If the push works, the two say the same
  // thing; if the server lacks the function or the network is down, the protection
  // remains the only defense — and that is why it was not removed.
  dirtySettings = 1;
}

void sync_forget_user(void) {
  // The order matters little, but the SET does not: each line here corresponds to
  // something that survived logout.
  cat_order_forget();
  cat_order_cache_forget();
  catOrderCacheProfile = -1;
  requestWithThreadLive = 0;
  home_state_forget();
  art_cache_clear_refs();
  // THE CATALOG CACHE TOO. It stores the assembled catalog of the account that
  // left — watchlist, continue watching, friends feed with name and avatar —
  // and, worse, the `base` of each row, which in Xperience carries a JWT inside
  // the path (catalog.h:236). Without this line, the next opening showed the
  // home of whoever left until the network replaced it, with their credential on disk.
  //
  // The cache also refuses itself for not matching the user in the header,
  // but refusing only serves whoever OPENS; deleting is what takes the file off the device.
  cat_erase_cache();
  // The map of watched episodes belongs to the account that left, like everything else.
  watched_ep_forget();
  free(catHomeBlob);
  catHomeBlob = NULL;
  hasCatHomeBlob = 0;
  // The library and watched of the previous account. On a living-room TV this is not a
  // detail: without this line, the next person to log in would see the saved movies list
  // of whoever left on their Library screen.
  account_lib_forget();
  // THE LOCAL LIST OF SAVED, for the same reason as the line above and with an aggravating factor:
  // it does not depend on any account to exist, so without this call it
  // would survive logout on disk and the next person would open the BLUE key's panel
  // with the movies of whoever left.
  saved_forget();
  // The Explore taste map is derived from the history of whoever left.
  map_forget();
  // AND THE AGENDA: the calendar and reminders are the series list of whoever
  // left, with the day each one returns. Same argument as the saved ones, and with the
  // aggravating factor that the Agenda screen shows that whole list at once.
  schedule_forget();
  // And the shows they gave up on.
  dropped_forget();
  // And the guide's program reminders, for the same reason.
  reminder_forget_all();
  // AND THE RECOMMENDATIONS, for the same reason with an aggravating factor of their own: they carry
  // the NAME of whoever sent them. Without this line the next person to log in would open
  // the Social tab with the friends list of whoever left.
  recommend_forget();
  // AND EACH TITLE'S REMEMBERED SOURCE. It is not exactly a secret, but it says
  // what the person watched and in what language — and, like the saved list, it
  // does not depend on any account to exist, so without this line it would
  // survive logout on disk and would start dictating playback for the
  // next person.
  source_pref_forget();
  // AND THE ART PICKED BY HAND (#142): it says what the person opened and kept, and
  // without this line the next account would inherit the photos of whoever left.
  art_pick_forget();
  // AND RECENT SEARCHES. They do not go up to the account (they are this device's), but they are
  // what the person looked for — the next one to log in would open Search with the list
  // of whoever left in the pills, one OK away from redoing each one.
  recent_searches_forget();
  free(bibBlob);    bibBlob = NULL;    hasBibBlob = 0;
  free(watchedBlob); watchedBlob = NULL; hasWatchedBlob = 0;
  // colBlob was missing from this list since it was created, next to a
  // catHomeBlob that was already being freed. A cycle that ended right before logout
  // left the previous account's collections waiting for the next sync_step, which
  // would apply them in the next session.
  free(colBlob);    colBlob = NULL;    hasColBlob = 0;
  addons_forget();
  desc_forget();   // releases the manifest cache of the account that left
  debrid_forget();
  // The IPTV portal goes along too, and it has to: the MAC authenticates the subscription of
  // WHOEVER LEFT. Leaving the file on the device would hand that person's paid access
  // to the next one who logged in on this TV.
  stalker_forget();
  xtream_forget();   // same reason: user and password are the subscription of whoever left
  trakt_forget();
  // The stored URLs may contain addon credentials. Delete the copy for
  // all of this account's profiles on logout, like the active list above.
  if (profiles_owner()[0]) {
    char file[150];
    int p;
    for (p = 1; p <= ACCOUNT_PROFILE_MAX; p++) {
      nameCache(file, sizeof file, "addons-cache", profiles_owner(), p);
      data_erase(file);
      nameCache(file, sizeof file, "plugins-cache", profiles_owner(), p);
      data_erase(file);
    }
  }
  profiles_forget();
  plugins_forget();
  prog_forget_all();
  sync_progress_forget();

  // The boxes the thread fills too: a cycle that ended right before
  // logout would apply the previous account's addons on the next sync_step.
  memset(addonsRem, 0, sizeof addonsRem);
  nAddonsRem = 0; hasAddonsRem = 0; addonsEarly = 0;
  memset(addonsBefore, 0, sizeof addonsBefore);
  nAddonsBefore = addonsBeforeReady = 0;
  ownerAddonsBefore[0] = 0;
  nPluginsRem = 0; hasPluginsRem = 0; pluginsEarly = 0;
  cacheProfile = -1; cacheOwner[0] = 0;
  addonsRemCut = 0;
  traktTok[0] = 0; hasTraktRem = 0;
  memset(tmdbKey, 0, sizeof tmdbKey); hasTmdb = 0;
  memset(mdbKey, 0, sizeof mdbKey);   hasMdb = 0;
  cWatched = cLib = cCollections = 0;
  hasSettingsProfile = hasCatHome = 0;
  state = SYNC_STOPPED;
  lastOk = 0;
  lastError = 0;
  dirtyProgress = 0; dirtyAddons = 0; dirtySettings = 0;
  free(settingsBlob);
  settingsBlob = NULL;
  hasSettingsBlob = 0;
  applySettings = 1;
  data_erase(SY_SETTINGS_LOCAL);
  snprintf(summary, sizeof summary, "no account");
  printf("[sync] user data erased from this device\n");
}

void        sync_end(void)    { }
