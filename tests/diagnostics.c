// THE PER-DEVICE TABLE AND THE RESTORE RULE, with no SDL and no device.
//
// WHY IT EXISTS. The optimizer can only stay on if two things never break
// silently: (1) no profile goes past what the RAM and the platform can take —
// 300 MB of texture on a 1 GB LG and the app vanishing without a card, and
// `original` or 300 MB on Tizen have already been MEASURED worse (record 1450,
// QN85Q70 of 17/09); (2) a worse retest ALWAYS restores. Both are arithmetic in
// tv_profile.c, and that's what's exercised here, on both targets.
#include "tv_profile.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const long RAMS[] = { 0, 512, 799, 800, 1024, 1199, 1200, 1350, 1999,
                             2000, 2048, 2245, 2999, 3000, 4096, 8192 };
#define N_RAMS (int)(sizeof RAMS / sizeof *RAMS)

static void table(void) {
  PtvProfile p;
  // LG, the steps that were already in tex_cache.c (see tv_profile.c).
  assert(ptv_tex_auto_mb(PTV_LG, 0) == 96);
  assert(ptv_tex_auto_mb(PTV_LG, 624) == 48);
  assert(ptv_tex_auto_mb(PTV_LG, 1024) == 48);
  assert(ptv_tex_auto_mb(PTV_LG, 964) == 48);    // registros 1720-1774
  assert(ptv_tex_auto_mb(PTV_LG, 1350) == 128);   // agregado de 23/09 (era 96)
  assert(ptv_tex_auto_mb(PTV_LG, 1236) == 128);
  assert(ptv_tex_auto_mb(PTV_LG, 1999) == 128);
  assert(ptv_tex_auto_mb(PTV_LG, 2245) == 128);   // the C9 from the 22/09 report
  assert(ptv_tex_auto_mb(PTV_LG, 3000) == 192);
  assert(ptv_tex_ceiling_mb(PTV_LG, 1024) == 64);
  assert(ptv_tex_ceiling_mb(PTV_LG, 1350) == 160);
  assert(ptv_tex_ceiling_mb(PTV_LG, 2245) == 300);
  assert(ptv_tex_ceiling_mb(PTV_LG, 4096) == 512);
  ptv_default(PTV_LG, 2245, &p);
  assert(p.texMb == 128 && p.threadsNet == 4 && p.heroLarg == 1920);
  ptv_default(PTV_LG, 1024, &p);
  assert(p.texMb == 48 && p.threadsNet == 2 && p.heroLarg == 1280);
  // Tizen: deviceMemory; the ceiling is the automatic one itself.
  assert(ptv_tex_auto_mb(PTV_TIZEN, 0) == 96);
  assert(ptv_tex_auto_mb(PTV_TIZEN, 1024) == 64);
  assert(ptv_tex_auto_mb(PTV_TIZEN, 2048) == 96);
  assert(ptv_tex_auto_mb(PTV_TIZEN, 4096) == 128);
  ptv_default(PTV_TIZEN, 2048, &p);
  assert(p.texMb == 96 && p.threadsNet == 2 && p.heroLarg == 1280);
  ptv_default(PTV_TIZEN, 1024, &p);
  assert(p.texMb == 64 && p.threadsNet == 2 && p.heroLarg == 1280);
  puts("ok  table per device (LG MemTotal, Tizen deviceMemory)");
}

// NO candidate, at any RAM, in any mode, goes past the ceiling.
static void bounds(void) {
  int i, plat, mode;
  for (plat = 0; plat < 2; plat++)
    for (mode = 0; mode < 2; mode++)
      for (i = 0; i < N_RAMS; i++) {
        PtvProfile c;
        long m = RAMS[i];
        ptv_candidate((PtvPlatform)plat, m, (PtvMode)mode, 0, &c);
        assert(c.texMb >= 16 && c.texMb <= ptv_tex_ceiling_mb((PtvPlatform)plat, m));
        assert(c.threadsNet >= 1 && c.threadsNet <= ptv_threads_net_max((PtvPlatform)plat));
        assert(c.heroLarg >= 1280 && c.heroLarg <= ptv_hero_max((PtvPlatform)plat, m));
        if (plat == PTV_TIZEN) {
          // Samsung never gets more texture than the measured automatic nor the
          // 300 MB of high-cache, in any mode.
          assert(c.texMb <= ptv_tex_auto_mb(PTV_TIZEN, m));
          assert(c.texMb <= 128);
          if (m < 2000) assert(c.heroLarg == 1280);
        }
        if (plat == PTV_LG && m && m < 1200)
          assert(c.texMb <= 64 && c.heroLarg == 1280 && c.threadsNet <= 2);
      }
  { PtvProfile c;
    ptv_candidate(PTV_LG, 2245, PTV_QUALITY, 0, &c);
    assert(c.texMb == 300 && c.threadsNet == 4 && c.heroLarg == 1920);
    ptv_candidate(PTV_LG, 2245, PTV_PERF, 0, &c);
    assert(c.texMb == 128 && c.threadsNet == 2 && c.heroLarg == 1280);
    // Manual choice (or high-cache): the budget stays, the rest changes.
    ptv_candidate(PTV_LG, 2245, PTV_PERF, 300, &c);
    assert(c.texMb == 300 && c.threadsNet == 2);
    // Manual above the ceiling (old profile, TV swapped) goes back to the ceiling.
    ptv_candidate(PTV_LG, 1024, PTV_QUALITY, 300, &c);
    assert(c.texMb == 64); }
  // 658 MB LG (field diagnostic): the Quality candidate raises the texture to the
  // ceiling, but the threads stay at the table's 2; and a saved profile with 4
  // threads, approved before this rule, goes back to 2 when read.
  { PtvProfile c, saved = { 64, 4, 1280 };
    ptv_candidate(PTV_LG, 658, PTV_QUALITY, 0, &c);
    assert(c.texMb == 64 && c.threadsNet == 2 && c.heroLarg == 1280);
    assert(ptv_limit(PTV_LG, 658, &saved) == 1 && saved.threadsNet == 2 && saved.texMb == 64);
    ptv_candidate(PTV_LG, 1500, PTV_QUALITY, 0, &c);
    assert(c.threadsNet == 4); }
  { PtvProfile was_read = { 999, 9, 3840 };
    assert(ptv_limit(PTV_TIZEN, 2048, &was_read) == 1);
    assert(was_read.texMb == 96 && was_read.threadsNet == 2 && was_read.heroLarg == 1920); }
  puts("ok  limites por RAM e plataforma em todo candidato");
}

static void rule(void) {
  PtvMeasure a = { 1886, 10, 0, 33, 0 }, b;
  const char *m = NULL;
  // Melhor ou igual: mantem.
  b = a; b.artsMs = 1500;
  assert(!ptv_after_worst(&a, &b, &m) && m == NULL);
  // Network noise within the slack (25% + 150 ms): keeps.
  b = a; b.artsMs = 1886 + 1886 / 4 + 150;
  assert(!ptv_after_worst(&a, &b, &m));
  // Slower than the slack: restores, with the reason.
  b.artsMs++;
  assert(ptv_after_worst(&a, &b, &m) && m && strstr(m, "lentas"));
  // One more failure: restores, no slack.
  b = a; b.failures = 1;
  assert(ptv_after_worst(&a, &b, &m) && strstr(m, "falharam"));
  // Screen art evicted: restores.
  b = a; b.dumpsHot = 1;
  assert(ptv_after_worst(&a, &b, &m) && strstr(m, "descartada"));
  // Worst frame: only counts from 50 ms and above 1.5x + 20.
  b = a; b.worstFrameMs = 49;
  assert(!ptv_after_worst(&a, &b, &m));
  b.worstFrameMs = 33 + 16 + 20 + 1;
  assert(ptv_after_worst(&a, &b, &m) && strstr(m, "quadro"));
  puts("ok  worse retest restores; better or within the margin keeps");
}

// THE VERDICT MARGIN (ptv_decide), with the numbers from the field reports
// that swapped the TV's profile every round. Measurement: { ms, ready, failures,
// worst frame, hot evictions }.
static PtvMeasure measure(int ms, int failures, int frame_, int desp) {
  PtvMeasure x = { ms, 10 - failures, failures, frame_, desp };
  return x;
}

static void margin(void) {
  const PtvProfile q96 = { 96, 4, 1920 }, q160 = { 160, 4, 1920 };
  const PtvProfile d96 = { 96, 2, 1280 }, d160 = { 160, 2, 1280 };
  const PtvProfile s96_1920 = { 96, 2, 1920 }, s96_1280 = { 96, 2, 1280 };
  PtvMeasure a, b;
  const char *m = NULL;

  // LG, round A: 96|4|1920 -> 160|4|1920, arts 316 -> 297 ms (6%, 19 ms).
  // With no visible art evicted, more memory isn't justified: stays at 96.
  a = measure(316, 0, 33, 0); b = measure(297, 0, 33, 0);
  assert(ptv_decide(&q96, &q160, &a, &b, 0, &m) == PTV_DEC_NOISE);
  assert(m && strstr(m, "memory"));
  // The same with visible art evicted in the session (or in the pass BEFORE): goes up.
  assert(ptv_decide(&q96, &q160, &a, &b, 3, &m) == PTV_DEC_APPLY && m == NULL);
  a.dumpsHot = 1; b.dumpsHot = 1;
  assert(ptv_decide(&q96, &q160, &a, &b, 0, &m) == PTV_DEC_APPLY);

  // LG, round B: 160|4|1920 -> 96|2|1280, arts 320 -> 360 ms. Doesn't pass the
  // restore slack (25% + 150), but dropping threads and hero requires a GAIN.
  a = measure(320, 0, 33, 0); b = measure(360, 0, 33, 0);
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_NOISE);
  assert(m && strstr(m, "Menos recursos"));
  // Even FASTER, but within the margin (max(15%, 80 ms)): doesn't go down.
  b = measure(250, 0, 33, 0);   // -70 ms
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_NOISE);

  // Another LG (1236 MB): 96|4|1920 -> 96|2|1280 -> 160|4|1920 in consecutive
  // rounds. With arts in the noise band, the first drop doesn't happen.
  a = measure(1100, 0, 40, 0); b = measure(1010, 0, 40, 0);    // -90 ms, 8%
  assert(ptv_decide(&q96, &d96, &a, &b, 0, &m) == PTV_DEC_NOISE);

  // Another LG: 160|2|1280 -> 160|4|1920 -> 160|2|1280. Raising the hero is what
  // Quality asks for: it stays if it didn't get worse. The RETURN to 2
  // threads/1280 within the noise is what no longer happens.
  a = measure(900, 0, 33, 0); b = measure(950, 0, 33, 0);
  assert(ptv_decide(&d160, &q160, &a, &b, 0, &m) == PTV_DEC_APPLY);
  a = measure(950, 0, 33, 0); b = measure(900, 0, 33, 0);
  assert(ptv_decide(&q160, &d160, &a, &b, 0, &m) == PTV_DEC_NOISE);
  // Either order works: with the profile already at 160|4|1920, the next Quality
  // round gives ja_no_perfil (equal candidate, doesn't even get here) and the
  // Performance one has to really win.

  // GANHO CLARO: desce e fica. 1000 -> 800 ms (20%, 200 ms), quadro igual.
  a = measure(1000, 0, 33, 0); b = measure(800, 0, 33, 0);
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_APPLY && m == NULL);
  // At the edge: exactly 15% (150 ms) passes; 149 doesn't.
  b.artsMs = 850;
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_APPLY);
  b.artsMs = 851;
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_NOISE);
  // Short sample: the 80 ms floor holds (15% of 300 = 45 isn't enough).
  a = measure(300, 0, 20, 0); b = measure(230, 0, 20, 0);
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_NOISE);
  b.artsMs = 220;
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_APPLY);
  // Faster, but the worst frame went up by more than a frame (and goes past
  // 50 ms): doesn't count as a gain.
  a = measure(1000, 0, 40, 0); b = measure(700, 0, 58, 0);
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_NOISE);
  b.worstFrameMs = 57;
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_APPLY);
  // A count that drops is a gain without a time margin: one fewer failure.
  a = measure(1000, 1, 33, 0); b = measure(1000, 0, 33, 0);
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_APPLY);
  // ... e menos arte visivel despejada.
  a = measure(1000, 0, 33, 2); b = measure(1000, 0, 33, 0);
  assert(ptv_decide(&q160, &d96, &a, &b, 0, &m) == PTV_DEC_APPLY);
  // Only more threads, no gain: noise.
  { const PtvProfile f2 = { 128, 2, 1920 }, f4 = { 128, 4, 1920 };
    a = measure(1000, 0, 33, 0); b = measure(980, 0, 33, 0);
    assert(ptv_decide(&f2, &f4, &a, &b, 0, &m) == PTV_DEC_NOISE);
    assert(m && strstr(m, "claramente")); }

  // SAMSUNG 2 GB: 96|2|1280 -> 96|2|1920, arts 3845 -> 5632 ms. Got worse beyond
  // the slack: restores, with ptv_after_worst's reason.
  a = measure(3845, 0, 60, 0); b = measure(5632, 0, 60, 0);
  assert(ptv_decide(&s96_1280, &s96_1920, &a, &b, 0, &m) == PTV_DEC_RESTORE);
  assert(m && strstr(m, "lentas"));
  // One more failure or one more evicted art restores even with the hero going up.
  a = measure(1000, 0, 33, 0); b = measure(700, 1, 33, 0);
  assert(ptv_decide(&q96, &q160, &a, &b, 5, &m) == PTV_DEC_RESTORE);
  puts("ok  margin: noise doesn't change profile, clear gain changes, worse restores");
}

static void persistence(void) {
  PtvProfile p = { 300, 4, 1920 }, q;
  char buf[200];
  assert(ptv_serialize(&p, "qualidade", buf, sizeof buf));
  memset(&q, 0, sizeof q);
  assert(ptv_read(buf, &q) && !memcmp(&p, &q, sizeof p));
  // The version 1 .cfg doesn't say what was approved: doesn't count as a profile.
  assert(!ptv_read("versao=1\nmodo=qualidade\nantes_mb=128\n", &q));
  puts("ok  approved profile writes and reads; version 1 ignored");
}

static void suggestion(void) {
  PtvSource f[PTV_N_SOURCES];
  PtvSuggestion s;
  memset(f, 0, sizeof f);
  // THE OWNER'S CASE (22/09): other art on, highlight on TMDB (virtual: /find +
  // download) much slower than the card's catalog.
  f[PTV_SOURCE_CATALOG] = (PtvSource){ 3, 0, 0, 1200, 2500000, 1920, 1080, 0 };  // 400 ms
  f[PTV_SOURCE_METAHUB]  = (PtvSource){ 3, 0, 0, 1350, 2500000, 1920, 1080, 0 };  // 450 ms
  f[PTV_SOURCE_TMDB]     = (PtvSource){ 3, 0, 2400, 3300, 900000, 1280, 720, 0 }; // 1900 ms
  f[PTV_SOURCE_TRAKT]    = (PtvSource){ 2, 1, 3000, 2000, 600000, 1280, 720, 0 }; // 2500 ms
  assert(ptv_suggest_highlight(f, PTV_SOURCE_TMDB, PTV_SOURCE_CATALOG, 0, 1, &s));
  // Trakt is slow too; Metahub isn't: stays a different art, via Metahub.
  assert(s.source2 == PTV_SOURCE_METAHUB && s.different == 1);
  assert(s.slow == PTV_SOURCE_TMDB && s.msSlow == 1900 && s.msBase == 400);
  // With no other fast one: turn off "Destaque com outra arte".
  f[PTV_SOURCE_METAHUB].downloadMs = 9000;
  assert(ptv_suggest_highlight(f, PTV_SOURCE_TMDB, PTV_SOURCE_CATALOG, 3, 1, &s));
  assert(s.different == 0 && s.source2 == 3);
  // Slower but under 800 ms per art: not "clearly" (nothing).
  f[PTV_SOURCE_TMDB] = (PtvSource){ 3, 0, 600, 1500, 0, 0, 0, 0 };  // 700 ms > 2x400
  assert(!ptv_suggest_highlight(f, PTV_SOURCE_TMDB, PTV_SOURCE_CATALOG, 0, 1, &s));
  // Only failed where the card answered: counts as slow.
  f[PTV_SOURCE_TMDB] = (PtvSource){ 0, 3, 900, 0, 0, 0, 0, 0 };
  assert(ptv_suggest_highlight(f, PTV_SOURCE_TMDB, PTV_SOURCE_CATALOG, 3, 1, &s));
  // Same art in both, chosen source slow: switches to the fastest one.
  f[PTV_SOURCE_TMDB] = (PtvSource){ 3, 0, 2400, 3300, 0, 0, 0, 0 };
  assert(ptv_suggest_highlight(f, PTV_SOURCE_TMDB, PTV_SOURCE_TMDB, 3, 0, &s));
  assert(s.source2 == PTV_SOURCE_CATALOG && s.different == 0);
  // Automatic with the same art: nothing to propose.
  assert(!ptv_suggest_highlight(f, PTV_SOURCE_CATALOG, PTV_SOURCE_CATALOG, 0, 0, &s));
  assert(ptv_source_da_url("https://nuvio.invalid/arte/tmdb/w1280/tt1") == PTV_SOURCE_TMDB);
  assert(ptv_source_da_url("https://images.metahub.space/background/medium/tt1/img") == PTV_SOURCE_METAHUB);
  assert(ptv_source_da_url("https://walter.trakt.tv/images/x.jpg") == PTV_SOURCE_TRAKT);
  assert(ptv_source_da_url("https://nuvio.invalid/arte/tmdbalt/w1280/tt1/m2") == PTV_SOURCE_TMDB_OTHER);
  assert(ptv_source_da_url("https://nuvio.invalid/arte/apple/1920/tt1/m/2024/X") == PTV_SOURCE_APPLE);
  assert(ptv_source_da_url("https://is1-ssl.mzstatic.com/image/thumb/X/1920x1080.jpg") == PTV_SOURCE_APPLE);
  assert(ptv_source_da_url("https://nuvio.invalid/arte/anime/large/kitsu:1/s/0/") == PTV_SOURCE_ANIME);
  assert(ptv_source_da_url("https://assets.fanart.tv/fanart/movies/1/moviebackground/a.jpg") == PTV_SOURCE_FANART);
  puts("ok  spotlight source suggestion (2x and > 800 ms per art)");

  // REPORT 1669 (C9, 22/09), with the 23/09 sources: highlight on Metahub with
  // other art on. Metahub downloaded the SAME bytes as the catalog (1763947 in
  // both) — equal = 3 — and the suggestion back then was "alvo:metahub" with the
  // setting ALREADY on Metahub. Now: the highlight's is equal to the card, so it
  // proposes the fastest REALLY different one (Apple), never Metahub.
  memset(f, 0, sizeof f);
  f[PTV_SOURCE_CATALOG]   = (PtvSource){ 3, 0, 0, 903, 1763947, 1920, 1080, 0 };   // 301 ms
  f[PTV_SOURCE_METAHUB]    = (PtvSource){ 3, 0, 0, 923, 1763947, 1920, 1080, 3 };   // 307 ms, = card
  f[PTV_SOURCE_TMDB]       = (PtvSource){ 3, 0, 1939, 3348, 502709, 1280, 720, 1 }; // 1762 ms
  f[PTV_SOURCE_TRAKT]      = (PtvSource){ 3, 0, 1314, 1109, 297678, 1280, 720, 0 }; // 807 ms
  f[PTV_SOURCE_APPLE]      = (PtvSource){ 3, 0, 1350, 810, 900000, 1920, 1080, 0 }; // 720 ms
  f[PTV_SOURCE_TMDB_OTHER] = (PtvSource){ 3, 0, 1950, 3400, 510000, 1280, 720, 0 }; // 1783 ms
  assert(ptv_suggest_highlight(f, PTV_SOURCE_METAHUB, PTV_SOURCE_CATALOG, 2, 1, &s));
  assert(s.reason == PTV_REASON_SAME && s.different == 1);
  assert(s.source2 == PTV_SOURCE_APPLE && s.target == PTV_SOURCE_APPLE);
  // Already on Apple: never proposes what the setting already has; Apple is
  // neither equal nor slow against the card (720 < 2x301? no: 720 < 800) ->
  // nothing to propose.
  assert(!ptv_suggest_highlight(f, PTV_SOURCE_APPLE, PTV_SOURCE_CATALOG, 5, 1, &s));
  // On TMDB with other art (= TMDB's other one, 1783 ms, slow): the fastest
  // different and not slow one is Apple; Metahub (equal) and Trakt (807 > 2x301
  // and > 800 = slow) stay out.
  assert(ptv_suggest_highlight(f, PTV_SOURCE_TMDB_OTHER, PTV_SOURCE_CATALOG, 3, 1, &s));
  assert(s.reason == PTV_REASON_SLOW && s.source2 == PTV_SOURCE_APPLE);
  // Without Apple: no different one is fast -> turn off other art.
  f[PTV_SOURCE_APPLE] = (PtvSource){ 0 };
  assert(ptv_suggest_highlight(f, PTV_SOURCE_TMDB_OTHER, PTV_SOURCE_CATALOG, 3, 1, &s));
  assert(s.different == 0 && s.source2 == 3);
  // Equal to the card and no real other one: proposes nothing (turning off
  // wouldn't change the picture).
  assert(!ptv_suggest_highlight(f, PTV_SOURCE_METAHUB, PTV_SOURCE_CATALOG, 2, 1, &s));
  // TMDB's other one has no setting value without other art; the default has none
  // with it.
  assert(ptv_setting_da_source(PTV_SOURCE_TMDB_OTHER, 1) == PTV_SOURCE_TMDB);
  assert(ptv_setting_da_source(PTV_SOURCE_TMDB_OTHER, 0) == -1);
  assert(ptv_setting_da_source(PTV_SOURCE_TMDB, 1) == -1);
  assert(ptv_setting_da_source(PTV_SOURCE_FANART, 0) == -1);
  assert(ptv_setting_da_source(PTV_SOURCE_ANIME, 0) == 6);
  assert(ptv_setting_da_source(PTV_SOURCE_LOGO, 0) == -1);
  // Without other art, on Metahub (fast): never proposes Metahub itself.
  f[PTV_SOURCE_METAHUB].equal = 0;
  assert(!ptv_suggest_highlight(f, PTV_SOURCE_METAHUB, PTV_SOURCE_METAHUB, 2, 0, &s));
  puts("ok  sugestao nunca repete o ajuste nem a foto do card (relatorio 1669)");
}

static void dimensions(void) {
  static const unsigned char png[24] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n',
    0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0x07, 0x80, 0, 0, 0x04, 0x38 };
  static const unsigned char jpg[] = { 0xFF, 0xD8, 0xFF, 0xE0, 0, 4, 0, 0,
    0xFF, 0xC0, 0, 17, 8, 0x02, 0xD0, 0x05, 0x00, 3, 0, 0, 0, 0 };
  static const unsigned char gif[10] = { 'G', 'I', 'F', '8', '9', 'a', 0x2C, 0x01, 0xC2, 0x01 };
  unsigned char webp[30] = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P', 'V', 'P', '8', 'X' };
  int w, h;
  assert(ptv_dimensions(png, sizeof png, &w, &h) && w == 1920 && h == 1080);
  assert(ptv_dimensions(jpg, sizeof jpg, &w, &h) && w == 1280 && h == 720);
  assert(ptv_dimensions(gif, sizeof gif, &w, &h) && w == 300 && h == 450);
  webp[24] = 0x7F; webp[25] = 0x07; webp[27] = 0x37; webp[28] = 0x04;   // 1920x1080
  assert(ptv_dimensions(webp, sizeof webp, &w, &h) && w == 1920 && h == 1080);
  assert(!ptv_dimensions((const unsigned char *)"<html>", 6, &w, &h));
  puts("ok  dimensions from the header (PNG, JPEG, GIF, WebP)");
}

int main(void) {
  table();
  bounds();
  rule();
  margin();
  persistence();
  suggestion();
  dimensions();
  return 0;
}
