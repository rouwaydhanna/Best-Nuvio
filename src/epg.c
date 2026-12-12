// EPG: external XMLTV grid for the live channels. See epg.h for the why.
//
// FLOW:
//   epg_start()     -> thread downloads BR1+BR2 (.gz) from epgshare01,
//                        inflates with zlib, writes the XML to the data folder
//                        and processes it.
//   epg_step()       -> on the draw thread: publishes the ready grid and asks
//                        for a reload when the cache is past 12 h.
//   epg_match(nome)   -> addon name -> channel index in the grid, or -1.
//   epg_now/proximo -> program on air and the following ones.
//   epg_window/faixa  -> how much the grid covers and the programs of an
//                        interval (multi-day grid in the guide).
//
// ABOUT THE SOURCE'S DEPTH (MEASURED on 2026-09-18 on the five XMLs in
// ~/.nuvio, downloaded on 2026-09-16): each file covers from 3.3 to 3.8 days
// AHEAD of the download and from 0.3 to 1.8 days back; the five sources ended
// at the SAME instant (2026-09-20 04:28 UTC) despite being downloaded at
// different hours — the horizon belongs to the publisher, not to the clock of
// whoever downloads. A week is NOT in the file; what can be offered to the
// guide is the whole window that comes, and this module already retained
// everything that is future. 801 channels and 72257 raw programs in the five
// files; 797 channels / 59297 programs published with a fresh file
// (BR1/BR2 duplicates and the cut of the past explain the difference).
//
// THE MATCHING BY NAME is the heart of this file. The addon calls the channel
// one way ("RecordTV Paulista"), the grid another ("Record TV", "RECORD").
// The rule, in this order:
//   1. exact normalized key (accents out, lowercase, alphanumerics only;
//      quality suffixes "hd/4k/sd" and the words "canal/tv/channel"
//      discarded in the short variant);
//   2. known aliases (ALIAS table below);
//   3. the longest grid key that is a PREFIX of the channel's
//      ("recordtvpaulista" inherits "recordtv");
//   4. the channel's key is a prefix of ONLY ONE grid key
//      (ambiguous doesn't match — the alias table decides ties).
// What is left without a match (the marathon "24h" ones, reality cams, event
// feeds) simply has no real grid: the guide shows them "live", without a
// program — and that is the truth, not a defect of the matching.
#include "epg.h"
#include "net.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <zlib.h>

#define EPG_MAX_CHANNEL 1400
#define EPG_MAX_KEYS 6
// The grid speaks ~3.5 days ahead; refreshing twice a day covers the rollover
// without downloading ~1.4 MB on every app opening.
#define EPG_CACHE_SEC (12 * 3600)
// An event that ended longer ago than this is discarded on load. It was 2 h
// when the guide only showed "now/next"; with the multi-day grid yesterday
// matters. 48 h is a CEILING for stale cache from another session (the file
// itself never went past 1.8 days back — measured), not a cut of what the
// source delivers.
#define EPG_WINDOW_PAST (48 * 3600)
// The grid's vectors GROW on demand from these sizes and stop at these
// ceilings. Measured with a fresh file: ~72 thousand raw insertions and 1.46 MB
// of titles; the ceilings give ~5x of slack and limit the damage to Tizen's
// fixed 256 MiB heap if a source bloats (a program beyond the ceiling is
// discarded with one log line, never an overflow). Before, it was 90000 evs
// and 8 MiB of arena allocated FIXED per grid — 11.3 MB, twice during the W/P
// swap, for ~3 MB of data.
#define EPG_EVS_INI   32768
#define EPG_EVS_MAX   400000
#define EPG_ARENA_INI (1L << 20)
#define EPG_ARENA_MAX (16L << 20)

// BR1/BR2 cover FrostView. PT1/MX1/AR1 come in for the OTHER channel addons the
// owner may install — Portugal and Latin America are the most common channel
// catalogs after the Brazilian one. US/UK are left out: 6.5 MB of gzip become
// ~60 MB of XML, too expensive for a rare gain.
#define EPG_N_SOURCES 5
static const char *SOURCE[EPG_N_SOURCES] = {
  "https://epgshare01.online/epgshare01/epg_ripper_BR1.xml.gz",
  "https://epgshare01.online/epgshare01/epg_ripper_BR2.xml.gz",
  "https://epgshare01.online/epgshare01/epg_ripper_PT1.xml.gz",
  "https://epgshare01.online/epgshare01/epg_ripper_MX1.xml.gz",
  "https://epgshare01.online/epgshare01/epg_ripper_AR1.xml.gz",
};
// CACHE_XML only names the log and erases the old cache (see writeGz); what
// stays written is the .gz, CACHE_GZ.
static const char *CACHE_XML[EPG_N_SOURCES] = {
  "epg-br1.xml", "epg-br2.xml", "epg-pt1.xml", "epg-mx1.xml", "epg-ar1.xml" };
static const char *CACHE_GZ[EPG_N_SOURCES] = {
  "epg-br1.xml.gz", "epg-br2.xml.gz", "epg-pt1.xml.gz", "epg-mx1.xml.gz", "epg-ar1.xml.gz" };
static const char *CACHE_TS[EPG_N_SOURCES]  = {
  "epg-br1.ts",  "epg-br2.ts",  "epg-pt1.ts",  "epg-mx1.ts",  "epg-ar1.ts"  };

typedef struct {
  char id[96];
  char name_str[96];                      // display-name, for log and debugging
  char keys[EPG_MAX_KEYS][96];    // variantes normalizadas de nome/id
  int  nKeys;
  long evIni, evN;                    // window in the events vector
} EpgChannel;

// `tit` is an OFFSET in the arena, not a pointer: the arena grows by realloc
// during loading and a pointer stored here would point to the old block. The
// pointer is resolved at query time (P.arena + tit), when the arena no longer
// changes. Cost MEASURED on the Mac (64 bits): 32 B per event, plus 20.2 B of
// title in the arena on average (1464717 B / 72257 programs). Also MEASURED on
// wasm32 with upstream emsdk 6.0.9: 32 B (an 8-byte time_t aligns to 8). NOT
// measured: the Samsung Emscripten fork that tizen.sh uses, and the LG's
// 32-bit ARM (16 B if its time_t is 4 bytes — an assumption).
typedef struct {
  int    channel;
  time_t ini, end_pos;
  long   ttl;
} EpgEv;

// TWO SETS, and the separation is what makes concurrency safe:
//   W_* = the grid UNDER CONSTRUCTION. Only the load thread (or the test)
//   touches it.
//   publicados = the grid that epg_match/agora read. Swapped all at once, under
//   the lock, when the thread finishes.
typedef struct {
  EpgChannel channels[EPG_MAX_CHANNEL];
  int      nChannels;
  long     orderById[EPG_MAX_CHANNEL];  // indices de canais, ordenados por id
  EpgEv   *evs;    int nEvs, capEvs;
  char    *arena;  long arenaN, arenaCap;
} EpgGrade;

static EpgGrade W;                     // construcao (fio / teste)
static EpgGrade P;                     // publicada (fio de desenho)

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int      state = EPG_STOPPED;
static time_t   loadedEm;
static int      threadLive;
static int      pendReady, pendOk;    // the thread finished and has a result

// --- name normalization --------------------------------------------------------
// Undoes the UTF-8: accented letters become the base letter (á->a, ç->c);
// anything non-alphanumeric separates words. `curta` also discards the words
// that don't identify the channel ("canal", "tv", "channel", "rede") — "Canal
// Sony" matches "SONY", "TV Brasil" matches "TV BRASIL".
static int letterBase(unsigned cp) {
  if (cp >= 0xC0 && cp <= 0xC5) return 'a';
  if (cp == 0xC7) return 'c';
  if (cp >= 0xC8 && cp <= 0xCB) return 'e';
  if (cp >= 0xCC && cp <= 0xCF) return 'i';
  if (cp == 0xD1) return 'n';
  if ((cp >= 0xD2 && cp <= 0xD6) || cp == 0xD8) return 'o';
  if (cp >= 0xD9 && cp <= 0xDC) return 'u';
  if (cp == 0xDD) return 'y';
  if (cp >= 0xE0 && cp <= 0xE5) return 'a';
  if (cp == 0xE7) return 'c';
  if (cp >= 0xE8 && cp <= 0xEB) return 'e';
  if (cp >= 0xEC && cp <= 0xEF) return 'i';
  if (cp == 0xF1) return 'n';
  if ((cp >= 0xF2 && cp <= 0xF6) || cp == 0xF8) return 'o';
  if (cp >= 0xF9 && cp <= 0xFC) return 'u';
  if (cp == 0xFD || cp == 0xFF) return 'y';
  if (cp == 0xB2) return '2';
  if (cp == 0xB3) return '3';            // ³ (ids "HD.³.br" do epgshare01)
  // Extended Latin A (š ž ł…): ranges of uppercase/lowercase pairs with the
  // same base letter. What isn't here becomes a separator, never an error.
  if (cp >= 0x100 && cp <= 0x17F) {
    if (cp <= 0x105) return 'a';
    if (cp <= 0x10D) return 'c';
    if (cp <= 0x111) return 'd';
    if (cp <= 0x11B) return 'e';
    if (cp <= 0x123) return 'g';
    if (cp <= 0x127) return 'h';
    if (cp <= 0x131) return 'i';
    if (cp <= 0x135) return cp <= 0x133 ? 'i' : 'j';   // Ĳĳ, Ĵĵ
    if (cp <= 0x138) return 'k';
    if (cp <= 0x142) return 'l';
    if (cp <= 0x14B) return 'n';
    if (cp <= 0x153) return 'o';                       // Œœ viram 'o'
    if (cp <= 0x159) return 'r';
    if (cp <= 0x161) return 's';
    if (cp <= 0x167) return 't';
    if (cp <= 0x173) return 'u';
    if (cp <= 0x175) return 'w';
    if (cp <= 0x178) return 'y';
    if (cp <= 0x17E) return 'z';
    return 's';                                        // ſ
  }
  return 0;
}

static int tokenUseless(const char *t, int n, int short_f) {
  static const char *which[] = { "hd","fhd","uhd","4k","sd","hdtv","fullhd" };
  static const char *marc[] = { "canal","channel","tv","rede","and","e" };
  int i;
  for (i = 0; i < 7; i++)
    if ((int)strlen(which[i]) == n && !strncmp(which[i], t, (size_t)n)) return 1;
  if (short_f)
    for (i = 0; i < 6; i++)
      if ((int)strlen(marc[i]) == n && !strncmp(marc[i], t, (size_t)n)) return 1;
  return 0;
}

// Writes the key into `dst`. Returns the length. If `prim` is not NULL, it
// receives the FIRST accepted token — it is the way to recognize a regional
// affiliate: "SBT RJ" opens with "sbt", the whole key of the parent network's
// grid.
static int normKey(const char *s, char *dst, int cap, int short_f,
                     char *prim, int pcap) {
  char tok[48]; int tn = 0, n = 0, primOk = 0;
  unsigned cp; const unsigned char *p = (const unsigned char *)s;
  if (prim && pcap > 0) prim[0] = 0;
  #define FLUSHTOK() do { \
    if (tn && !tokenUseless(tok, tn, short_f)) { \
      if (n + tn < cap - 1) { memcpy(dst + n, tok, (size_t)tn); n += tn; } \
      if (prim && !primOk && tn < pcap) \
        { memcpy(prim, tok, (size_t)tn); prim[tn] = 0; primOk = 1; } } \
    tn = 0; } while (0)
  while (*p) {
    cp = 0;
    if (*p < 0x80) cp = *p++;
    else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
    else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; }
    else { p++; continue; }
    if (cp >= 'A' && cp <= 'Z') cp += 32;
    if ((cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9')) {
      if (tn < (int)sizeof tok - 1) tok[tn++] = (char)cp;
    } else {
      int b = letterBase(cp);
      if (b) { if (tn < (int)sizeof tok - 1) tok[tn++] = (char)b; }
      else FLUSHTOK();
    }
  }
  FLUSHTOK();
  #undef FLUSHTOK
  dst[n] = 0;
  return n;
}

// --- aliases -------------------------------------------------------------------
// Addon name (already normalized) -> grid key. Each line exists because a real
// FrostView channel was left without a pair by the generic rules. Keep it
// short: the list's natural tendency is to grow with every new channel without
// a grid.
static const char *ALIAS[][2] = {
  { "h2",            "history2"             },
  { "premiere1",     "premiereclubes"       },   // Premiere 1 = Premiere FC/Clubes
  { "discoveryhh",   "discoveryhomehealth"  },
  { "universaltv",   "universal"            },
  { "sonychannel",   "sony"                 },
  { "cnbbrasil",     "cnbc"                 },
  { "historychannel","history"              },
  { "uniao",         "recordtv"             },   // TV Uniao (Record, Fortaleza)
  { "uniaofortaleza","recordtv"             },
};

// --- XMLTV time ----------------------------------------------------------------
// "20250914223000 -0300" -> epoch. Hinnant's days-from-civil, without relying
// on timegm (Tizen/emscripten don't guarantee it).
static long daysOfCivil(int y, int m, int d) {
  long was; unsigned yoe, doy, doe;
  y -= m <= 2;
  was = (y >= 0 ? y : y - 399) / 400;
  yoe = (unsigned)(y - was * 400);
  doy = (153 * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1;
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return was * 146097 + (long)doe - 719468;
}
static time_t xmltvTime(const char *s) {
  int y, m, d, hh, mm, ss;
  long sec;
  if (strlen(s) < 14) return 0;
  y  = (s[0]-'0')*1000 + (s[1]-'0')*100 + (s[2]-'0')*10 + (s[3]-'0');
  m  = (s[4]-'0')*10 + (s[5]-'0');   d  = (s[6]-'0')*10 + (s[7]-'0');
  hh = (s[8]-'0')*10 + (s[9]-'0');   mm = (s[10]-'0')*10 + (s[11]-'0');
  ss = (s[12]-'0')*10 + (s[13]-'0');
  sec = daysOfCivil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss;
  { const char *f = s + 14;
    while (*f == ' ') f++;
    if ((*f == '+' || *f == '-') && f[1] && f[4]) {
      int off = ((f[1]-'0')*10 + (f[2]-'0')) * 3600 +
                ((f[3]-'0')*10 + (f[4]-'0')) * 60;
      sec += (*f == '+') ? -off : off;
    } }
  return (time_t)sec;
}

// --- varredura ---------------------------------------------------------------------
static const char *findsAtr(const char *tag, const char *end_pos, const char *atr,
                           char *dst, int cap) {
  char default_[64];
  const char *p, *v;
  int n;
  snprintf(default_, sizeof default_, "%s=\"", atr);
  p = strstr(tag, default_);
  if (!p || p > end_pos) { dst[0] = 0; return NULL; }
  v = p + strlen(default_);
  p = strchr(v, '"');
  if (!p || p > end_pos) { dst[0] = 0; return NULL; }
  n = (int)(p - v);
  if (n >= cap) n = cap - 1;
  memcpy(dst, v, (size_t)n); dst[n] = 0;
  return p;
}

static void unentity(char *s) {
  char *r = s, *w = s;
  while (*r) {
    if (*r == '&') {
      char *p = strchr(r, ';');
      if (p && p - r < 10) {
        if      (!strncmp(r, "&amp;",  5)) { *w++ = '&';  r = p + 1; continue; }
        else if (!strncmp(r, "&lt;",   4)) { *w++ = '<';  r = p + 1; continue; }
        else if (!strncmp(r, "&gt;",   4)) { *w++ = '>';  r = p + 1; continue; }
        else if (!strncmp(r, "&quot;", 6)) { *w++ = '"';  r = p + 1; continue; }
        else if (!strncmp(r, "&apos;", 6)) { *w++ = '\''; r = p + 1; continue; }
        else if (r[1] == '#') {
          long cp = atol(r + 2); r = p + 1;
          if (cp < 0x80)  { *w++ = (char)cp; continue; }
          if (cp < 0x800) { *w++ = (char)(0xC0 | (cp >> 6));
                            *w++ = (char)(0x80 | (cp & 0x3F)); continue; }
        }
      }
    }
    *w++ = *r++;
  }
  *w = 0;
}

// --- grade em construcao (W_*) ----------------------------------------------------
static int wChannelById(EpgGrade *g, const char *id) {
  long lo = 0, hi = g->nChannels - 1;
  while (lo <= hi) {
    long m = (lo + hi) >> 1;
    int c = strcmp(id, g->channels[g->orderById[m]].id);
    if (!c) return (int)g->orderById[m];
    if (c < 0) hi = m - 1; else lo = m + 1;
  }
  return -1;
}

static void wAddKey(EpgGrade *g, int i, const char *name_str) {
  char k[96]; int j, short_f;
  for (short_f = 0; short_f < 2; short_f++) {
    if (!normKey(name_str, k, sizeof k, short_f, NULL, 0) || !k[0]) continue;
    for (j = 0; j < g->channels[i].nKeys; j++)
      if (!strcmp(k, g->channels[i].keys[j])) break;
    if (j < g->channels[i].nKeys || g->channels[i].nKeys >= EPG_MAX_KEYS) continue;
    snprintf(g->channels[i].keys[g->channels[i].nKeys++], 96, "%s", k);
  }
}

// The id "Globo.RJ.br" also becomes a name: where the display-name is missing
// or differs, the id's form is the only clue. The epgshare01 ids come in two
// molds: "Sao.Paulo/SP..Cartoonito.br" (city/state..channel) and "SBT.br"
// (direct channel). The channel name is what comes after the ".."; without it
// the last "/" returned "SP..cartoonito" and the key came out "spcartoonito" —
// half a hundred BR1 channels were unmatchable ("cartoonito" was never
// generated).
static void wKeyById(EpgGrade *g, int i) {
  char buf[96], tmp[96];
  const char *s;
  unsigned k;
  snprintf(buf, sizeof buf, "%s", g->channels[i].id);
  { char *b = strrchr(buf, '.');
    if (b && (b - buf) > 2 && b[1] && b[2] && !b[3]) *b = 0; }   // ".br" do fim
  { char *dd = strstr(buf, "..");
    s = dd ? dd + 2 : buf; }                   // "Cidade/UF..X" -> "X"
  { const char *b = strrchr(s, '/');           // fallback without "..": "a/b" -> "b"
    if (b) s = b + 1; }
  for (k = 0; *s && k < sizeof tmp - 1; s++) {
    if (*s == '(') {                           // "(espelho)"/"(aberta)": nao
      while (*s && *s != ')') s++;             // identificam o canal
      if (!*s) break;
      continue; }
    tmp[k++] = (*s == '.' || *s == '_') ? ' ' : *s;
  }
  tmp[k] = 0;
  wAddKey(g, i, tmp);
}

// Reserves the initial vectors of a grid under construction. 0 = out of memory.
static int wOpen(EpgGrade *g) {
  memset(g, 0, sizeof *g);
  g->capEvs = EPG_EVS_INI;
  g->evs = malloc(sizeof(EpgEv) * (size_t)g->capEvs);
  g->arenaCap = EPG_ARENA_INI;
  g->arena = malloc((size_t)g->arenaCap);
  if (!g->evs || !g->arena) { free(g->evs); free(g->arena); g->evs = NULL; g->arena = NULL; return 0; }
  return 1;
}

// Ensures room for one more event, doubling up to the ceiling. 0 = ceiling or
// out of memory; the caller discards the program (and the grid stays valid).
static int wReserveEv(EpgGrade *g) {
  if (g->nEvs < g->capEvs) return 1;
  if (g->capEvs >= EPG_EVS_MAX) return 0;
  { int cap = g->capEvs * 2 > EPG_EVS_MAX ? EPG_EVS_MAX : g->capEvs * 2;
    EpgEv *no = realloc(g->evs, sizeof(EpgEv) * (size_t)cap);
    if (!no) return 0;
    g->evs = no; g->capEvs = cap; }
  return 1;
}

// Copies the title into the arena and returns the offset, or -1 if it didn't
// fit (ceiling or out of memory). Doubles the arena when needed — that is why
// whoever keeps the result keeps an offset, never a pointer (see EpgEv).
static long wTitle(EpgGrade *g, const char *s) {
  long n = (long)strlen(s) + 1, d;
  if (g->arenaN + n > g->arenaCap) {
    long cap = g->arenaCap;
    while (cap < g->arenaN + n && cap < EPG_ARENA_MAX) cap *= 2;
    if (cap > EPG_ARENA_MAX) cap = EPG_ARENA_MAX;
    if (cap < g->arenaN + n) return -1;
    { char *no = realloc(g->arena, (size_t)cap);
      if (!no) return -1;
      g->arena = no; g->arenaCap = cap; }
  }
  d = g->arenaN;
  memcpy(g->arena + d, s, (size_t)n); g->arenaN += n;
  return d;
}

static int wCmpEv(const void *a, const void *b) {
  const EpgEv *x = a, *y = b;
  if (x->channel != y->channel) return x->channel - y->channel;
  return (x->ini > y->ini) - (x->ini < y->ini);
}

// Closes the built grid: sorts the events, removes the BR1/BR2 duplicates (same
// channel, same start and end) and measures each channel's window.
static void wClose(EpgGrade *g) {
  int i, w; long ini;
  qsort(g->evs, (size_t)g->nEvs, sizeof(EpgEv), wCmpEv);
  for (i = 0, w = 0; i < g->nEvs; i++)
    if (w == 0 || g->evs[i].channel != g->evs[w-1].channel ||
        g->evs[i].ini != g->evs[w-1].ini || g->evs[i].end_pos != g->evs[w-1].end_pos)
      g->evs[w++] = g->evs[i];
  g->nEvs = w;
  for (i = 0, ini = 0; i < g->nChannels; i++) {
    g->channels[i].evIni = ini;
    while (ini < g->nEvs && g->evs[ini].channel == i) ini++;
    g->channels[i].evN = ini - g->channels[i].evIni;
  }
}

// Processes a whole XMLTV buffer ON TOP of `g` (adds to what already exists —
// BR1 and BR2 go through the same vectors). The buffer is written in place.
static int wProcess(EpgGrade *g, char *xml) {
  char *p = xml, *closes;
  int n = 0, discarded = 0;
  time_t now = time(NULL);

  // PASSO 1: canais.
  while ((p = strstr(p, "<channel "))) {
    char id[96];
    int i;
    closes = strstr(p, "</channel>");
    if (!closes) break;
    if (findsAtr(p, closes, "id", id, sizeof id)) {
      i = wChannelById(g, id);
      if (i < 0) {
        if (g->nChannels >= EPG_MAX_CHANNEL) break;
        i = g->nChannels++;
        memset(&g->channels[i], 0, sizeof g->channels[i]);
        snprintf(g->channels[i].id, sizeof g->channels[i].id, "%s", id);
        { int j = g->nChannels - 1;
          while (j > 0 && strcmp(g->channels[g->orderById[j-1]].id, id) > 0)
            { g->orderById[j] = g->orderById[j-1]; j--; }
          g->orderById[j] = i; }
        wKeyById(g, i);
      }
      { char *d = strstr(p, "<display-name");
        if (d && d < closes) {
          char *a = strchr(d, '>'), *b = strstr(d, "</display-name>");
          if (a && b && a < b) {
            char name_str[96]; int tn = (int)(b - (a + 1));
            if (tn > (int)sizeof name_str - 1) tn = sizeof name_str - 1;
            memcpy(name_str, a + 1, (size_t)tn); name_str[tn] = 0;
            unentity(name_str);
            if (!g->channels[i].name_str[0])
              snprintf(g->channels[i].name_str, sizeof g->channels[i].name_str, "%s", name_str);
            wAddKey(g, i, name_str);
          } }
      }
    }
    p = closes + 10;
  }

  // PASSO 2: programas.
  p = xml;
  while ((p = strstr(p, "<programme "))) {
    char id[96], iniS[32], endS[32], *t;
    int ci;
    time_t ini, fimp;
    closes = strstr(p, "</programme>");
    if (!closes) break;
    if (!findsAtr(p, closes, "channel", id, sizeof id)) { p = closes + 12; continue; }
    ci = wChannelById(g, id);
    if (ci < 0) { p = closes + 12; continue; }
    if (!findsAtr(p, closes, "start", iniS, sizeof iniS) ||
        !findsAtr(p, closes, "stop",  endS, sizeof endS)) { p = closes + 12; continue; }
    ini = xmltvTime(iniS); fimp = xmltvTime(endS);
    if (fimp <= ini || fimp < now - EPG_WINDOW_PAST) { p = closes + 12; continue; }
    t = strstr(p, "<title");
    if (t && t < closes) {
      char *a = strchr(t, '>'), *b = strstr(t, "</title>");
      if (a && b && a < b) {
        // A title longer than this doesn't exist in the source (measured maximum: 106
        // B); the cut is only protection against malformed XML.
        char title_text[240]; int tn = (int)(b - (a + 1));
        long copy;
        if (tn > (int)sizeof title_text - 1) tn = sizeof title_text - 1;
        memcpy(title_text, a + 1, (size_t)tn); title_text[tn] = 0;
        unentity(title_text);
        if (!wReserveEv(g) || (copy = wTitle(g, title_text)) < 0) {
          discarded++;
        } else {
          g->evs[g->nEvs].channel = ci;
          g->evs[g->nEvs].ini   = ini;
          g->evs[g->nEvs].end_pos   = fimp;
          g->evs[g->nEvs].ttl   = copy;
          g->nEvs++; n++;
        }
      }
    }
    p = closes + 12;
  }
  if (discarded) {
    // Hit the ceiling (EPG_EVS_MAX/EPG_ARENA_MAX) or ran out of memory. One line,
    // not one per program: the symptom in the guide is "the grid ends before the
    // end".
    printf("[epg] %d programs discarded: grid memory cap\n", discarded);
    fflush(stdout);
  }
  return n;
}

// --- loading: disk, network, gzip ---------------------------------------------------
// The output buffer GROWS as the inflate advances — a fixed estimate (gz*10)
// overflowed on the larger regional sources (PT1 compresses ~11x).
static char *gunzip(const char *buf, long n, long *nOut) {
  z_stream z; long cap = n * 6 + (1 << 20), made_it = 0;
  char *out = malloc((size_t)cap);
  if (!out) return NULL;
  memset(&z, 0, sizeof z);
  if (inflateInit2(&z, 16 + 15) != Z_OK) { free(out); return NULL; }
  z.next_in = (Bytef *)buf; z.avail_in = (uInt)n;
  for (;;) {
    if (cap - made_it < (1 << 16)) {                 // folga minima: dobra
      char *no = realloc(out, (size_t)(cap * 2));
      if (!no) { inflateEnd(&z); free(out); return NULL; }
      out = no; cap *= 2;
    }
    z.next_out = (Bytef *)out + made_it;
    z.avail_out = (uInt)(cap - made_it);
    { int r = inflate(&z, 0);
      made_it = (long)z.total_out;
      if (r == Z_STREAM_END) break;
      if (r != Z_OK) { inflateEnd(&z); free(out); return NULL; } }
  }
  inflateEnd(&z);
  *nOut = made_it;
  return out;
}

static long fileAge(const char *name_str) {
  char *ts = data_read(name_str);
  long old = EPG_CACHE_SEC + 1;
  if (ts) { long t = atol(ts); if (t > 0) old = (long)time(NULL) - t; free(ts); }
  return old;
}

// THE CACHE KEEPS THE .gz AS IT CAME FROM THE NETWORK, and not the opened XML
// (23/09/2026).
//
// On Tizen the data folder is IDBFS: the next flush (data.c) hands IndexedDB
// the WHOLE CONTENT of each changed file, cloned at once in a task on the MAIN
// THREAD (IDBFS.reconcile -> store.put, in the getRemoteSet callback — outside
// even the log's `idbfs=N/X ms`, which only measures the scan). With the XML
// opened it was the five whole grids, ~10x the gzip (the comment at the top
// speaks of ~1.4 MB of gzip). The Samsung 1.4.1 log (record 1638) has the flush
// right after the new grid costing 1157 ms in the measured part alone, the
// largest of the whole session, and the FPS dropping from 25 to 0.4 right
// after. Writing the .gz, the main thread clones what came from the network;
// the cost of opening the gzip again (inflate, ~tens of ms) stays on the grid
// thread, which already paid it on the first load.
//
// Direct write to the path, under the FS lock that Tizen requires.
static void writeGz(int i, const char *gz, long n) {
  char cam[640], tbuf[24]; FILE *f;
  int ok = 0;
  if (!data_path(cam, sizeof cam, CACHE_GZ[i])) return;
  data_fs_lock();
  f = fopen(cam, "wb");
  if (f) { ok = fwrite(gz, 1, (size_t)n, f) == (size_t)n; ok = (fclose(f) == 0) && ok; }
  data_fs_free();
  if (!ok) return;
  snprintf(tbuf, sizeof tbuf, "%ld", (long)time(NULL));
  data_write_light(CACHE_TS[i], tbuf);
  data_mark_dirty(1);
}

// Reads the .gz from the cache (binary: data_read cuts at the first NUL).
static char *readGz(int i, long *n) {
  char cam[640]; FILE *f; char *b = NULL; long t;
  *n = 0;
  if (!data_path(cam, sizeof cam, CACHE_GZ[i])) return NULL;
  data_fs_lock();
  f = fopen(cam, "rb");
  if (f) {
    fseek(f, 0, SEEK_END); t = ftell(f); fseek(f, 0, SEEK_SET);
    if (t > 0 && (b = malloc((size_t)t)) != NULL) {
      if ((long)fread(b, 1, (size_t)t, f) == t) *n = t;
      else { free(b); b = NULL; }
    }
    fclose(f);
  }
  data_fs_free();
  return b;
}

// gzip -> XML with the NUL at the end (the parser treats it as text).
static char *openGz(const char *gz, long ngz, long *nOut) {
  char *xml = gunzip(gz, ngz, nOut), *c;
  if (!xml) return NULL;
  c = realloc(xml, (size_t)*nOut + 1);
  if (!c) { free(xml); return NULL; }
  c[*nOut] = 0;
  return c;
}

static char *getXml(int i, long *nOut) {
  char *xml;
  long ngz = 0;
  char *gz;
  // The old cache, of opened XML, goes away: on Tizen it was the largest IDBFS
  // flush. Without a file, data_erase does nothing.
  { static int cleared[EPG_N_SOURCES];
    if (!cleared[i]) { cleared[i] = 1; data_erase(CACHE_XML[i]); } }
  // Fresh cache first: the opening doesn't pay the network when the day's file
  // is already on the device.
  if (fileAge(CACHE_TS[i]) < EPG_CACHE_SEC) {
    gz = readGz(i, &ngz);
    xml = gz ? openGz(gz, ngz, nOut) : NULL;
    free(gz);
    if (xml && xml[0] == '<') return xml;
    free(xml);
  }
  gz = net_download_bin(SOURCE[i], 60, &ngz);
  if (!gz) return NULL;
  xml = openGz(gz, ngz, nOut);
  if (xml && xml[0] == '<') writeGz(i, gz, ngz);
  free(gz);
  return xml;
}

static void *threadEpg(void *u) {
  int i, ok = 0;
  (void)u;
  if (!wOpen(&W)) { pendReady = 1; pendOk = 0; return NULL; }
  for (i = 0; i < EPG_N_SOURCES; i++) {
    long n = 0;
    char *xml = getXml(i, &n);
    if (xml) {
      int found = wProcess(&W, xml);
      printf("[epg] %s: %d programs\n", CACHE_XML[i], found);
      fflush(stdout);
      free(xml);
      ok = 1;
    }
  }
  wClose(&W);
  pendReady = 1; pendOk = ok;
  return NULL;
}

// --- API ---------------------------------------------------------------------------
void epg_start(void) {
  pthread_t t;
  if (threadLive) return;
  threadLive = 1;
  state = EPG_DOWNLOADING;
  if (pthread_create(&t, NULL, threadEpg, NULL) != 0) { threadLive = 0; state = EPG_FAILED; }
  else pthread_detach(t);
}

int epg_state(void) { return state; }

void epg_step(void) {
  if (pendReady) {
    pthread_mutex_lock(&lock);
    free(P.evs); free(P.arena);
    P = W;
    memset(&W, 0, sizeof W);
    loadedEm = time(NULL);
    state = pendOk ? EPG_READY : EPG_FAILED;
    pendReady = 0;
    threadLive = 0;
    pthread_mutex_unlock(&lock);
    // The coverage goes in the log so the next measurement doesn't depend on a
    // script: "+3,4 d" is the horizon the source delivered in this load.
    { time_t ji = 0, jf = 0, ag = time(NULL);
      epg_window_total(&ji, &jf);
      printf("[epg] grid published: %d channels, %d programs, %ld B of titles; "
             "covers %+.1f d to %+.1f d\n",
             P.nChannels, P.nEvs, P.arenaN,
             jf ? (double)(ji - ag) / 86400.0 : 0.0,
             jf ? (double)(jf - ag) / 86400.0 : 0.0); }
    fflush(stdout);
    return;
  }
  // Old grid and the thread stopped: tries again when the clock says the cache
  // has aged (the download decides by itself whether to reuse the file or
  // download again).
  if (state == EPG_READY && !threadLive &&
      time(NULL) - loadedEm > EPG_CACHE_SEC)
    epg_start();
}

// The grid lists channels WITHOUT a program: the real BR1 has 266 <channel> and
// only 105 with <programme> (measured on 2026-09-18). "Globo RJ" matched
// exactly "São.Paulo/SP..Globo.HD.br", which has no grid, while "Globo.br" —
// the SAME key "globo" — had 3.5 days of programming; the guide showed "AO
// VIVO" for Globo. When the rule returns an empty channel, this step looks for
// another channel with the same key that has a program; if there is none, the
// empty one stays (the mold test matches channels without a program on purpose,
// and an empty match is no worse than none). Call with the lock held.
static int withGrade(int i, const char *key2) {
  int j, c;
  if (i < 0 || P.channels[i].evN > 0 || !key2) return i;
  for (j = 0; j < P.nChannels; j++) {
    if (P.channels[j].evN <= 0) continue;
    for (c = 0; c < P.channels[j].nKeys; c++)
      if (!strcmp(key2, P.channels[j].keys[c])) return j;
  }
  return i;
}

int epg_match(const char *name_str) {
  char k1[96], k2[96], prim[48];
  int i, j, c, best = -1;
  long bestSize = 0, t;
  const char *key2 = NULL;             // the grid key that matched
  if (state != EPG_READY || !name_str || !name_str[0]) return -1;
  normKey(name_str, k1, sizeof k1, 0, NULL, 0);
  normKey(name_str, k2, sizeof k2, 1, prim, sizeof prim);
  if (!k1[0]) return -1;

  pthread_mutex_lock(&lock);
  #define RETURNS(idx, kv) do { int r_ = withGrade((idx), (kv)); \
    pthread_mutex_unlock(&lock); return r_; } while (0)
  // 1. exata
  for (i = 0; i < P.nChannels; i++)
    for (j = 0; j < P.channels[i].nKeys; j++)
      if (!strcmp(k1, P.channels[i].keys[j]) ||
          (k2[0] && !strcmp(k2, P.channels[i].keys[j])))
        RETURNS(i, P.channels[i].keys[j]);

  // 2. apelido
  for (j = 0; j < (int)(sizeof ALIAS / sizeof ALIAS[0]); j++)
    if (!strcmp(k1, ALIAS[j][0]) || (k2[0] && !strcmp(k2, ALIAS[j][0]))) {
      for (i = 0; i < P.nChannels; i++)
        for (c = 0; c < P.channels[i].nKeys; c++)
          if (!strcmp(ALIAS[j][1], P.channels[i].keys[c]))
            RETURNS(i, ALIAS[j][1]);
    }

  // 3. the grid is a prefix of the channel ("recordtvpaulista" -> "recordtv")
  t = (long)strlen(k1);
  for (i = 0; i < P.nChannels; i++)
    for (j = 0; j < P.channels[i].nKeys; j++) {
      long tc = (long)strlen(P.channels[i].keys[j]);
      if (tc >= 4 && tc < t &&
          !strncmp(k1, P.channels[i].keys[j], (size_t)tc) && tc > bestSize)
        { best = i; bestSize = tc; key2 = P.channels[i].keys[j]; }
    }
  if (best >= 0) RETURNS(best, key2);

  // 4. the channel is a prefix of ONLY ONE grid key (ambiguous doesn't match)
  { int nCand = 0;
    if (t >= 4)
      for (i = 0; i < P.nChannels; i++)
        for (j = 0; j < P.channels[i].nKeys; j++)
          if ((long)strlen(P.channels[i].keys[j]) > t &&
              !strncmp(P.channels[i].keys[j], k1, (size_t)t) && best != i) {
            best = i; nCand++; key2 = P.channels[i].keys[j];
          }
    if (nCand == 1) RETURNS(best, key2); }

  // 5. a long grid key appears WHOLE inside the channel name:
  // "TV Cidade - RecordTV" carries "recordtv" at the end. The longest key wins
  // ("recordtv" > "record"); a tie in length is only ambiguity if it is a
  // DIFFERENT key — the same key on two channels is the network duplicated in
  // the grid (Record.TV.br, SP..Record...), not two networks.
  { long bestTc = 0; int ambig = 0; const char *bestKey = NULL;
    best = -1;
    for (i = 0; i < P.nChannels; i++)
      for (j = 0; j < P.channels[i].nKeys; j++) {
        const char *kv = P.channels[i].keys[j];
        long tc = (long)strlen(kv);
        if (tc < 6 || t <= tc) continue;
        if (!strstr(k1, kv) && !(k2[0] && strstr(k2, kv))) continue;
        if (tc > bestTc) { bestTc = tc; best = i; bestKey = kv; ambig = 0; }
        else if (tc == bestTc && i != best &&
                 !(bestKey && !strcmp(bestKey, kv)))
          ambig = 1;
      }
    if (best >= 0 && !ambig) RETURNS(best, bestKey); }

  // 6. the channel's first useful token IS the whole grid key: it is the rule
  // for the regional affiliate — "SBT RJ"/"SBT Thathi Vale" inherit the grid of
  // the "sbt" network. Minimum 3 letters so a network acronym doesn't stick to
  // just anyone.
  if (prim[0] && (long)strlen(prim) >= 3)
    for (i = 0; i < P.nChannels; i++)
      for (j = 0; j < P.channels[i].nKeys; j++)
        if (!strcmp(prim, P.channels[i].keys[j]))
          RETURNS(i, P.channels[i].keys[j]);
  #undef RETURNS
  pthread_mutex_unlock(&lock);
  return -1;
}

// Copies event m of the published grid into *p, resolving the title in the
// arena. Call with the lock held.
static void pubProg(long m, EpgProg *p) {
  p->ini = P.evs[m].ini; p->end_pos = P.evs[m].end_pos; p->title_text = P.arena + P.evs[m].ttl;
}

// First event of the channel that has not yet ended at `t` (end > t), or -1.
// A channel's events are sorted by start and, in practice, do not overlap
// (the source emits a sequence), so "end > t" is monotonic and binary search
// holds. Call with the lock held.
static long pubFirstLive(int epg, time_t t) {
  long lo = P.channels[epg].evIni, hi = lo + P.channels[epg].evN - 1, m = -1;
  while (lo <= hi) {
    long mid = (lo + hi) >> 1;
    if (P.evs[mid].end_pos <= t) lo = mid + 1;
    else { m = mid; hi = mid - 1; }
  }
  return m;
}

int epg_now(int epg, time_t now, EpgProg *p) {
  long m;
  int ok = 0;
  if (epg < 0 || epg >= P.nChannels) return 0;
  pthread_mutex_lock(&lock);
  m = pubFirstLive(epg, now);
  if (m >= 0 && P.evs[m].ini <= now) { pubProg(m, p); ok = 1; }
  pthread_mutex_unlock(&lock);
  return ok;
}

int epg_next(int epg, time_t now, int k, EpgProg *p) {
  long m, top;
  int ok = 0;
  if (epg < 0 || epg >= P.nChannels || k < 0) return 0;
  pthread_mutex_lock(&lock);
  top = P.channels[epg].evIni + P.channels[epg].evN;
  m = pubFirstLive(epg, now);
  // m = program on air (or the first future one); the "next" skips what is on air
  if (m >= 0 && P.evs[m].ini <= now) m++;
  if (m >= 0) {
    m += k;
    if (m < top) { pubProg(m, p); ok = 1; }
  }
  pthread_mutex_unlock(&lock);
  return ok;
}

int epg_window(int epg, time_t *ini, time_t *end_pos) {
  int ok = 0;
  if (epg < 0 || epg >= P.nChannels) return 0;
  pthread_mutex_lock(&lock);
  if (P.channels[epg].evN > 0) {
    long a = P.channels[epg].evIni, b = a + P.channels[epg].evN - 1;
    // The last by START is almost always the last by end; if the source brings a
    // long event before a short one, `fim` comes out smaller than the real one —
    // an error on the conservative side ("covers less"), never claims coverage
    // it doesn't have.
    if (ini) *ini = P.evs[a].ini;
    if (end_pos) *end_pos = P.evs[b].end_pos;
    ok = 1;
  }
  pthread_mutex_unlock(&lock);
  return ok;
}

int epg_window_total(time_t *ini, time_t *end_pos) {
  int i, ok = 0;
  time_t a = 0, b = 0;
  pthread_mutex_lock(&lock);
  for (i = 0; i < P.nChannels; i++) {
    if (P.channels[i].evN <= 0) continue;
    { long x = P.channels[i].evIni, y = x + P.channels[i].evN - 1;
      if (!ok || P.evs[x].ini < a) a = P.evs[x].ini;
      if (!ok || P.evs[y].end_pos > b) b = P.evs[y].end_pos;
      ok = 1; }
  }
  pthread_mutex_unlock(&lock);
  if (ini) *ini = a;
  if (end_pos) *end_pos = b;
  return ok;
}

int epg_total(int epg) {
  if (epg < 0 || epg >= P.nChannels) return 0;
  return (int)P.channels[epg].evN;
}

int epg_track(int epg, time_t of, time_t until, EpgProg *out, int cap) {
  long m, top;
  int n = 0;
  if (epg < 0 || epg >= P.nChannels || until <= of) return 0;
  pthread_mutex_lock(&lock);
  top = P.channels[epg].evIni + P.channels[epg].evN;
  m = pubFirstLive(epg, of);           // first with end > de
  if (m >= 0)
    for (; m < top && P.evs[m].ini < until; m++, n++)
      if (out && n < cap) pubProg(m, &out[n]);
  pthread_mutex_unlock(&lock);
  return n;
}

// --- teste ----------------------------------------------------------------------------
void epg_test_clear(void) {
  pthread_mutex_lock(&lock);
  free(P.evs); free(P.arena); memset(&P, 0, sizeof P);
  free(W.evs); free(W.arena); memset(&W, 0, sizeof W);
  state = EPG_STOPPED; threadLive = 0; pendReady = 0;
  pthread_mutex_unlock(&lock);
}

int epg_xml_process(char *xml) {
  int n;
  epg_test_clear();
  if (!wOpen(&W)) return -1;
  n = wProcess(&W, xml);
  wClose(&W);
  pthread_mutex_lock(&lock);
  free(P.evs); free(P.arena);
  P = W; memset(&W, 0, sizeof W);
  state = EPG_READY;
  pthread_mutex_unlock(&lock);
  return n;
}
