// Table of per-device defaults and the optimizer's comparison rule. See
// tv_profile.h for why it all lives here.
//
// THE TABLE (RAM = MemTotal on LG, navigator.deviceMemory on Tizen):
//
//   device              texture  cap   net threads  hero
//   LG without MemTotal   96     160       4       1920
//   LG  < 800 MB          48      64       2       1280   webOS 3 from 2016
//   LG  < 1.2 GB          48      64       2       1280   webOS 3/4 with 1 GB
//   LG  < 2 GB           128     160       4       1920   smaller webOS 4/5
//   LG  < 3 GB (C9)      128     300       4       1920   measured on the C9
//   LG >= 3 GB           192     512       4       1920   C1/C2/C3
//   Samsung without devMem 96     96       2       1280
//   Samsung <= 1 GB       64      64       2       1280
//   Samsung 2 GB          96      96       2       1280*
//   Samsung >= 4 GB      128     128       2       1280*
//   (* 1920 only with Image quality = High, ceilingOfHero rule)
//
// WHERE EACH COLUMN CAME FROM:
// - texture/cap: the ladder that already existed in tex_cache.c (budgetMB and
//   ceilingAllowedMB), moved here WITHOUT changing numbers. The C9 report from
//   22/09 (2245 MB, high-cache build of 300 MB) confirms the 128 step: the whole
//   diagnostic session used 35 MB and 44 textures, zero pending and
//   zero hot ones evicted — 128 covers that with 3.6x of slack, and 300 stays
//   as the CAP that Quality mode can ask for, not as the default.
// - LG < 1.2 GB went down from 64/96 to 48/64 (23/09/2026, records 1720-1774,
//   MemTotal=964 MB, 36 sessions). The rss follows the full budget: sessions
//   with textures at ~25 MB stayed at rss ~125 MB, and those that filled the 64 MB
//   (63.9) stayed at rss 188-198 MB. Nine sessions from this person died
//   without saying goodbye with last=alive and rss 112-195 MB. THAT THE TV KILLED IT FOR MEMORY
//   IS A HYPOTHESIS (there is no system log); what is measured is the rss rising
//   with the textures. The fullest screen in the record used 26 MB (screen=27/26.2MB), so
//   48 still covers the screen with room to spare, and the price is re-decoding more on returning.
//   The 23/09 aggregate (tools/diag-aggregate.py) proposed 96 for this tier,
//   but only because the table's replica in the script still said 64/96; the
//   reports with a peak of 61.7/64 MB are from builds before the 48. It stays 48/64.
// - LG 1.2-2 GB went up from 96 to 128 (23/09/2026, aggregate of ~38 reports
//   diagnostico=v2): in this tier the peak reached 160 of 160 MB and there was VISIBLE
//   art evicted in 12 of 27 reports. 128 is the next step of the
//   ladder, below the 160 cap that already applied; threads and hero don't change.
// - network threads: the build creates 4 on LG and 2 on Tizen (NV_TEX_THREADS_NET). On the
//   1 GB LG, 2 stay active: each thread holds a downloaded body until the decode
//   (up to 12 MB of background), and 4 bodies in flight on a TV with ~300 MB free is the
//   path to the OOM that on webOS closes the app without warning. On Tizen the 2 stay:
//   every fetch goes through the main thread (ADD_THREADS note in addons.c), and
//   nobody measured 1 as better than 2 on Samsung.
// - hero: 1920 is the panel width (8.3 MB per art). 1280 costs 3.7 MB and
//   is Tizen's factory cap (fixed 256 MiB heap; record 1450: large backgrounds
//   took the heap to 5.7 MiB free and to Aborted(OOM)). On LG below
//   1.2 GB the hero drops to the same 1280 for the same RAM reason.
#include "tv_profile.h"
#include "layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PtvPlatform ptv_platform(void) {
#ifdef __EMSCRIPTEN__
  return PTV_TIZEN;
#else
  return PTV_LG;
#endif
}

int ptv_tex_auto_mb(PtvPlatform p, long mem) {
  if (p == PTV_TIZEN) {
    if (!mem) return NV_TEX_BUDGET_MB;
    if (mem <= 1024) return 64;
    if (mem < 4096) return 96;
    return 128;
  }
  if (!mem) return NV_TEX_BUDGET_MB;
  if (mem < 1200) return 48;
  if (mem < 3000) return 128;   // 1.2-2 GB and the C9: see the table at the top
  return 192;
}

int ptv_tex_ceiling_mb(PtvPlatform p, long mem) {
  if (p == PTV_TIZEN) return ptv_tex_auto_mb(p, mem);
  if (!mem) return 160;
  if (mem < 1200) return 64;
  if (mem < 2000) return 160;
  if (mem < 3000) return 300;
  return 512;
}

int ptv_threads_net_max(PtvPlatform p) { return p == PTV_TIZEN ? 2 : 4; }

// Threads that the RAM accepts: the LG below 1.2 GB stays at the table's 2 in
// ANY profile — default, Quality candidate or saved profile. Before, only
// the default respected this; the Quality candidate asked for ptv_threads_net_max
// (4), and 658 MB LGs approved 64 MB with 4 threads (field diagnostic,
// people 80cd1a98 and f9f204be) — the 4 bodies in flight that the table avoids.
static int threadsCeiling(PtvPlatform p, long mem) {
  if (p == PTV_LG && mem && mem < 1200) return 2;
  return ptv_threads_net_max(p);
}

// Hero cap that the RAM accepts. On Tizen 1920 only passes with 2 GB or more
// (the same line as ceilingOfHero); below that, always 1280.
int ptv_hero_max(PtvPlatform p, long mem) {
  if (p == PTV_TIZEN) return mem >= 2000 ? 1920 : 1280;
  if (mem && mem < 1200) return 1280;
  return 1920;
}

void ptv_default(PtvPlatform p, long mem, PtvProfile *out) {
  if (!out) return;
  out->texMb = ptv_tex_auto_mb(p, mem);
  out->threadsNet = threadsCeiling(p, mem);
  // Tizen's default is 1280 even with 2 GB: 1920 there is the choice of whoever set
  // quality to High, never the default (see the table at the top).
  out->heroLarg = p == PTV_TIZEN ? 1280 : ptv_hero_max(p, mem);
}

// QUALITY = the cap the RAM allows on everything. PERFORMANCE = less pressure:
// the automatic budget, half the threads (never fewer than 2 on LG; Tizen
// is already at the measured minimum) and hero at 1280.
void ptv_candidate(PtvPlatform p, long mem, PtvMode mode, int locked,
                   PtvProfile *out) {
  if (!out) return;
  if (mode == PTV_PERF) {
    ptv_default(p, mem, out);
    if (p == PTV_LG && out->threadsNet > 2) out->threadsNet = 2;
    out->heroLarg = 1280;
  } else {
    out->texMb = ptv_tex_ceiling_mb(p, mem);
    out->threadsNet = ptv_threads_net_max(p);
    out->heroLarg = ptv_hero_max(p, mem);
    // Tizen: the Quality candidate doesn't raise the hero on its own. The
    // 1920 still depends on the High choice (ceilingOfHero), and the cap here only
    // stops being the bottleneck when it exists.
  }
  if (locked > 0) out->texMb = locked;
  ptv_limit(p, mem, out);
}

int ptv_limit(PtvPlatform p, long mem, PtvProfile *pf) {
  int changed = 0, ceiling;
  if (!pf) return 0;
  ceiling = ptv_tex_ceiling_mb(p, mem);
  if (pf->texMb < 16) { pf->texMb = ptv_tex_auto_mb(p, mem); changed = 1; }
  if (pf->texMb > ceiling) { pf->texMb = ceiling; changed = 1; }
  if (pf->threadsNet < 1) { pf->threadsNet = 1; changed = 1; }
  if (pf->threadsNet > threadsCeiling(p, mem)) { pf->threadsNet = threadsCeiling(p, mem); changed = 1; }
  if (pf->heroLarg < 1280) { pf->heroLarg = 1280; changed = 1; }
  if (pf->heroLarg > ptv_hero_max(p, mem)) { pf->heroLarg = ptv_hero_max(p, mem); changed = 1; }
  return changed;
}

// THE RESTORE RULE. Both sides are the SAME sample with the disk cache
// warm (the cold pass comes before and doesn't count), so the difference that
// remains is what the profile changed: decode queue, threads and hero cap.
//
// The tolerances exist because a TV's network fluctuates and a retest is not
// a laboratory: 25% + 150 ms on the art time (the C9 sample took ~1.9 s;
// 150 ms is less than one poster), 50% + 20 ms on the worst frame and only from
// 50 ms (three frames at 60 Hz: below that there is no stutter anyone sees).
// An extra failure and evicted on-screen art have no tolerance: any one fails.
int ptv_after_worst(const PtvMeasure *a, const PtvMeasure *b, const char **reason) {
  const char *m = NULL;
  if (!a || !b) return 0;
  if (b->failures > a->failures) m = "More artwork failed after the change";
  else if (b->dumpsHot > a->dumpsHot) m = "On-screen artwork was dropped after the change";
  else if (b->artsMs > a->artsMs + a->artsMs / 4 + 150) m = "Artwork got slower after the change";
  else if (b->worstFrameMs >= 50 && b->worstFrameMs > a->worstFrameMs + a->worstFrameMs / 2 + 20)
    m = "The worst frame got worse after the change";
  if (reason) *reason = m;
  return m != NULL;
}

// THE MARGIN (23/09/2026). With only "didn't get worse", the same device switched
// profile every round because of network noise: an LG went from 96|4|1920 to
// 160|4|1920 with art 316 -> 297 ms (6%, 19 ms) and in the next round from
// 160|4|1920 to 96|2|1280 with 320 -> 360 ms (worse, but within the restore
// tolerance). Two other LGs did the same back and forth in consecutive rounds.
// Now, after passing ptv_after_worst, the candidate needs ONE measured
// reason to stay:
//   GAIN: art at least max(15%, 80 ms) faster WITHOUT worsening the worst
//     frame by more than one frame (17 ms, only counts from 50 ms) and without
//     art failing or being evicted more; or fewer failures; or less visible
//     art evicted. A count that drops is not timing noise.
//   MEMORY: raising the texture budget is worth it when VISIBLE art has already been
//     evicted (in the pass BEFORE or in the session). Without that, more MB buys
//     nothing: the cache fills up to any budget, and the sample's time with a
//     warm disk doesn't depend on it.
//   HERO: raising the hero cap is the very quality that Quality mode
//     asks for (full-screen art gets sharp); it doesn't need to be faster,
//     it just can't get worse — and ptv_after_worst already failed what got worse.
// LOWERING any field (less texture, fewer threads, smaller hero) only with
// GAIN: never for a difference that fits in the noise.
// The rest is noise: the previous one returns and the report says mantido_ruido.
static int gainMeasured(const PtvMeasure *a, const PtvMeasure *b) {
  int margin = a->artsMs * PTV_GAIN_PCT / 100;
  if (margin < PTV_GAIN_MIN_MS) margin = PTV_GAIN_MIN_MS;
  if (b->failures < a->failures && b->dumpsHot <= a->dumpsHot) return 1;
  if (b->dumpsHot < a->dumpsHot && b->failures <= a->failures) return 1;
  if (b->failures > a->failures || b->dumpsHot > a->dumpsHot) return 0;
  if (b->worstFrameMs >= 50 && b->worstFrameMs > a->worstFrameMs + PTV_FRAME_NOISE_MS) return 0;
  return a->artsMs - b->artsMs >= margin;
}

PtvDecision ptv_decide(const PtvProfile *pa, const PtvProfile *pc,
                       const PtvMeasure *a, const PtvMeasure *b,
                       long dumpsSession, const char **reason) {
  const char *m = NULL;
  int down, gain, pressure;
  if (reason) *reason = NULL;
  if (!pa || !pc || !a || !b) return PTV_DEC_NOISE;
  if (ptv_after_worst(a, b, reason)) return PTV_DEC_RESTORE;
  gain = gainMeasured(a, b);
  down = pc->texMb < pa->texMb || pc->threadsNet < pa->threadsNet || pc->heroLarg < pa->heroLarg;
  pressure = a->dumpsHot > 0 || dumpsSession > 0;
  if (gain) return PTV_DEC_APPLY;
  if (down) m = "Fewer resources with no clear gain in the retest";
  else if (pc->heroLarg > pa->heroLarg) return PTV_DEC_APPLY;
  else if (pc->texMb > pa->texMb && pressure) return PTV_DEC_APPLY;
  else if (pc->texMb > pa->texMb) m = "No on-screen artwork was dropped: more memory would not help";
  else m = "The candidate was not clearly faster";
  if (reason) *reason = m;
  return PTV_DEC_NOISE;
}

int ptv_serialize(const PtvProfile *pf, const char *mode, char *dst, size_t cap) {
  int n;
  if (!pf || !dst || !cap) return 0;
  n = snprintf(dst, cap, "versao=2\nmodo=%s\ntex_mb=%d\nfios_rede=%d\nheroi=%d\n",
               mode ? mode : "", pf->texMb, pf->threadsNet, pf->heroLarg);
  return n > 0 && (size_t)n < cap;
}

static int field(const char *txt, const char *key2, int *v) {
  const char *p = txt;
  size_t n = strlen(key2);
  while (p && *p) {
    if (!strncmp(p, key2, n) && p[n] == '=') { *v = atoi(p + n + 1); return 1; }
    p = strchr(p, '\n');
    if (p) p++;
  }
  return 0;
}

int ptv_read(const char *txt, PtvProfile *pf) {
  int version = 0;
  if (!txt || !pf) return 0;
  // Version 1 only stored the mode and the budget from BEFORE: it doesn't say what was
  // approved, so it doesn't count as a profile.
  if (!field(txt, "versao", &version) || version != 2) return 0;
  return field(txt, "tex_mb", &pf->texMb) && field(txt, "fios_rede", &pf->threadsNet) &&
         field(txt, "heroi", &pf->heroLarg);
}

const char *ptv_source_name(int f) {
  switch (f) {
    case PTV_SOURCE_CATALOG: return "catalog";
    case PTV_SOURCE_METAHUB: return "metahub";
    case PTV_SOURCE_TMDB: return "tmdb";
    case PTV_SOURCE_TRAKT: return "trakt";
    case PTV_SOURCE_APPLE: return "apple";
    case PTV_SOURCE_FANART: return "fanart";
    case PTV_SOURCE_ANIME: return "anime";
    case PTV_SOURCE_TMDB_OTHER: return "tmdb_outro";
    case PTV_SOURCE_LOGO: return "logo";
    default: return "?";
  }
}

const char *ptv_source_label(int f) {
  switch (f) {
    case PTV_SOURCE_CATALOG: return "Catalog";
    case PTV_SOURCE_METAHUB: return "Metahub";
    case PTV_SOURCE_TMDB: return "TMDB";
    case PTV_SOURCE_TRAKT: return "Trakt";
    case PTV_SOURCE_APPLE: return "Apple TV";
    case PTV_SOURCE_FANART: return "fanart.tv";
    case PTV_SOURCE_ANIME: return "Anime";
    case PTV_SOURCE_TMDB_OTHER: return "TMDB other backdrop";
    case PTV_SOURCE_LOGO: return "Logo";
    default: return "?";
  }
}

int ptv_source_ms(const PtvSource *f) {
  if (!f || f->ok <= 0) return -1;
  return (f->resolveMs + f->downloadMs) / f->ok;
}

int ptv_source_da_url(const char *u) {
  if (!u) return 0;
  if (strstr(u, "images.metahub.space")) return PTV_SOURCE_METAHUB;
  if (strstr(u, "nuvio.invalid/arte/tmdbalt/")) return PTV_SOURCE_TMDB_OTHER;
  if (strstr(u, "image.tmdb.org") || strstr(u, "nuvio.invalid/arte/tmdb/")) return PTV_SOURCE_TMDB;
  if (strstr(u, "trakt.tv") || strstr(u, "nuvio.invalid/arte/trakt/")) return PTV_SOURCE_TRAKT;
  if (strstr(u, "mzstatic.com") || strstr(u, "nuvio.invalid/arte/apple/")) return PTV_SOURCE_APPLE;
  if (strstr(u, "fanart.tv") || strstr(u, "nuvio.invalid/arte/fanart/")) return PTV_SOURCE_FANART;
  if (strstr(u, "kitsu.") || strstr(u, "anilist.co") || strstr(u, "nuvio.invalid/arte/anime/"))
    return PTV_SOURCE_ANIME;
  return PTV_SOURCE_CATALOG;
}

int ptv_setting_da_source(int f, int different) {
  if (f < 1 || f > PTV_SOURCE_BG_MAX) return -1;
  if (f == PTV_SOURCE_FANART) return -1;
  if (f == PTV_SOURCE_ANIME) return 6;
  // With another art, "TMDB" is already the other backdrop; TMDB's default has no
  // setting value that reaches it. Without another art it's the opposite.
  if (f == PTV_SOURCE_TMDB_OTHER) return different ? PTV_SOURCE_TMDB : -1;
  if (f == PTV_SOURCE_TMDB && different) return -1;
  return f;
}

static int slow(const PtvSource *f, int h, int b) {
  int mh = ptv_source_ms(&f[h]), mb = ptv_source_ms(&f[b]);
  if (mb < 0) return 0;                  // base without a measurement: nothing to compare
  if (mh < 0) return f[h].failures > 0;    // the highlight's only failed
  return mh > 2 * mb && mh > 800;
}

int ptv_suggest_highlight(const PtvSource f[PTV_N_SOURCES], int hero, int card,
                         int setting, int different, PtvSuggestion *o) {
  int k, best = -1;
  if (!o) return 0;
  memset(o, 0, sizeof *o);
  if (!f || hero < 1 || hero > PTV_SOURCE_BG_MAX || card < 1 || card > PTV_SOURCE_BG_MAX) return 0;
  if (different) {
    int same = hero == card || f[hero].equal > 0;
    int slowly = !same && slow(f, hero, card);
    if (!same && !slowly) return 0;
    for (k = 1; k <= PTV_SOURCE_BG_MAX; k++) {
      int aj = ptv_setting_da_source(k, 1);
      if (k == card || k == hero || aj < 0 || aj == setting) continue;
      if (ptv_source_ms(&f[k]) < 0 || f[k].equal > 0 || slow(f, k, card)) continue;
      if (best < 0 || ptv_source_ms(&f[k]) < ptv_source_ms(&f[best])) best = k;
    }
    o->base = card;
    o->reason = same ? PTV_REASON_SAME : PTV_REASON_SLOW;
    if (best > 0) { o->source2 = ptv_setting_da_source(best, 1); o->different = 1; o->target = best; }
    else if (slowly) { o->source2 = setting; o->different = 0; o->target = card; }
    else return 0;       // same as the card and no real other one: nothing to propose
  } else {
    if (setting <= 0) return 0;
    for (k = 1; k <= PTV_SOURCE_BG_MAX; k++) {
      int aj = ptv_setting_da_source(k, 0);
      if (aj < 0 || aj == setting || ptv_source_ms(&f[k]) < 0) continue;
      if (best < 0 || ptv_source_ms(&f[k]) < ptv_source_ms(&f[best])) best = k;
    }
    if (best < 0 || best == hero || !slow(f, hero, best)) return 0;
    o->base = best; o->source2 = ptv_setting_da_source(best, 0); o->different = 0; o->target = best;
    o->reason = PTV_REASON_SLOW;
  }
  o->active = 1;
  o->slow = hero;
  o->msSlow = ptv_source_ms(&f[hero]);
  o->msBase = ptv_source_ms(&f[o->base]);
  return 1;
}

static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned le16(const unsigned char *p) { return (unsigned)p[1] << 8 | p[0]; }
static unsigned le24(const unsigned char *p) { return (unsigned)p[2] << 16 | (unsigned)p[1] << 8 | p[0]; }

int ptv_dimensions(const unsigned char *b, long n, int *w, int *h) {
  if (!b || !w || !h) return 0;
  *w = *h = 0;
  if (n >= 24 && !memcmp(b, "\x89PNG\r\n\x1a\n", 8)) {
    *w = (int)(be16(b + 16) << 16 | be16(b + 18));
    *h = (int)(be16(b + 20) << 16 | be16(b + 22));
    return 1;
  }
  if (n >= 10 && (!memcmp(b, "GIF87a", 6) || !memcmp(b, "GIF89a", 6))) {
    *w = (int)le16(b + 6); *h = (int)le16(b + 8);
    return 1;
  }
  if (n >= 30 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4)) {
    if (!memcmp(b + 12, "VP8 ", 4)) {
      *w = (int)(le16(b + 26) & 0x3fff); *h = (int)(le16(b + 28) & 0x3fff); return 1;
    }
    if (!memcmp(b + 12, "VP8L", 4) && n >= 25) {
      unsigned long v = (unsigned long)b[21] | (unsigned long)b[22] << 8 |
                        (unsigned long)b[23] << 16 | (unsigned long)b[24] << 24;
      *w = (int)(v & 0x3fff) + 1; *h = (int)((v >> 14) & 0x3fff) + 1; return 1;
    }
    if (!memcmp(b + 12, "VP8X", 4)) {
      *w = (int)le24(b + 24) + 1; *h = (int)le24(b + 27) + 1; return 1;
    }
    return 0;
  }
  if (n >= 4 && b[0] == 0xFF && b[1] == 0xD8) {
    long i = 2;
    while (i + 9 < n) {
      unsigned m, len;
      if (b[i] != 0xFF) { i++; continue; }
      m = b[i + 1];
      if (m == 0xFF) { i++; continue; }
      if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
      len = be16(b + i + 2);
      if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
        *h = (int)be16(b + i + 5); *w = (int)be16(b + i + 7);
        return 1;
      }
      if (len < 2) return 0;
      i += 2 + len;
    }
  }
  return 0;
}
