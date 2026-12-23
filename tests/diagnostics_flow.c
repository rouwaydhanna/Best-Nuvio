// THE AUTOMATIC APPLICATION FLOW against the real texture cache:
// applies -> worse retest -> restores; applies -> better retest -> keeps and
// writes; manual choice in Settings respected; profile read from disk capped by
// RAM; Back in the middle undoes. No window and no network: the passes'
// measurements are injected, and what is checked is the tex_cache state
// afterwards.
//
// Includes the .c to reach the static functions (same technique as texfila.c).
// On the Mac there's no /proc/meminfo: RAM is "unknown", which in the LG table
// gives automatic 96 MB, ceiling 160, 4 threads and hero 1920 (tv_profile.c).
#include "../src/diagnostics.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#ifdef __linux__
FILE *__real_fopen(const char *p, const char *m);
FILE *__wrap_fopen(const char *p, const char *m);
FILE *__wrap_fopen(const char *p, const char *m) { return strstr(p, "meminfo") ? NULL : __real_fopen(p, m); }
#endif

static int budget(void) { int mb = 0; tex_budget_info(&mb, NULL, NULL, NULL); return mb; }

static void reset(DiagnosticsMode mode) {
  free(d.cfgBefore);
  memset(&d, 0, sizeof d);
  d.mode = mode;
}

static PtvMeasure med(int ms, int failures) {
  PtvMeasure m;
  memset(&m, 0, sizeof m);
  m.artsMs = ms; m.failures = failures; m.ready = 10 - failures; m.worstFrameMs = 20;
  return m;
}

int main(void) {
  char dir[] = "/tmp/nuvio-diag-fluxo-XXXXXX";
  char *cfg;
  assert(mkdtemp(dir));
  setenv("NUVIO_DADOS", dir, 1);
  assert(SDL_Init(SDL_INIT_TIMER) == 0);
  data_start(dir);
  assert(tex_start(64));
  assert(budget() == 96 && tex_threads_net() == 4 && tex_ceiling_hero() == 1920);

  // 0. OK ON THE PRESENTATION (issue #113): writes the "seen" mark. With the real
  // lock (NV_DATA_LOCK_TEST, Tizen's), the double lock aborted here.
  assert(!presentationView());
  markPresentationView();
  assert(presentationView());
  puts("ok  OK on the presentation writes the mark without locking twice");

  // 1. QUALITY, WORSE retest: the candidate (160 MB) goes out and the previous
  // one comes back.
  reset(DIAG_QUALITY);
  assert(applyCandidate() == 1);
  assert(budget() == 160 && atomic_load(&d.experiment) == 1);
  cfg = data_read("diagnostico-otimizacao.checkpoint");
  assert(cfg && strstr(cfg, "experiment_pending")); free(cfg);
  d.medBefore = med(1000, 0);
  d.medAfter = med(2000, 0);
  finishComparison();
  assert(d.app == DA_RESTORED_AUTO && d.reason);
  assert(budget() == 96 && atomic_load(&d.experiment) == 0);
  assert(!data_read("diagnostico-otimizacao.checkpoint"));
  assert(!data_read("diagnostico-otimizacao.cfg"));
  puts("ok  apply -> worse retest -> restores on its own (without writing the profile)");

  // 1b. PERFORMANCE, retest a bit better but WITHIN THE NOISE (100 ms of 1000,
  // the margin is 15%): the previous one comes back and nothing goes to disk.
  // It was the profile back-and-forth in the 23/09 reports.
  reset(DIAG_PERF);
  assert(applyCandidate() == 1);
  assert(tex_threads_net() == 2 && tex_ceiling_hero() == 1280);
  d.medBefore = med(1000, 0);
  d.medAfter = med(900, 0);
  finishComparison();
  assert(d.app == DA_NOISE && d.reason);
  assert(!strcmp(appName(d.app), "mantido_ruido"));
  assert(tex_threads_net() == 4 && tex_ceiling_hero() == 1920 && budget() == 96);
  assert(atomic_load(&d.experiment) == 0);
  assert(!data_read("diagnostico-otimizacao.checkpoint"));
  assert(!data_read("diagnostico-otimizacao.cfg"));
  puts("ok  retest within noise: the previous one comes back, nothing written (mantido_ruido)");

  // 2. PERFORMANCE, CLEARLY better retest: it stays, and goes to disk.
  reset(DIAG_PERF);
  assert(applyCandidate() == 1);
  assert(tex_threads_net() == 2 && tex_ceiling_hero() == 1280 && budget() == 96);
  d.medBefore = med(1000, 0);
  d.medAfter = med(800, 0);
  finishComparison();
  assert(d.app == DA_KEPT);
  assert(tex_threads_net() == 2 && tex_ceiling_hero() == 1280);
  cfg = data_read("diagnostico-otimizacao.cfg");
  assert(cfg && strstr(cfg, "fios_rede=2") && strstr(cfg, "heroi=1280")); free(cfg);
  puts("ok  apply -> better retest -> keeps and writes the profile");

  // 3. Restore previous (button): goes back to what was valid and deletes the
  // profile.
  restoreManual();
  assert(d.app == DA_RESTORED_MANUAL);
  assert(tex_threads_net() == 4 && tex_ceiling_hero() == 1920);
  assert(!data_read("diagnostico-otimizacao.cfg"));
  puts("ok  restoring the previous undoes the kept profile");

  // 4. One more failure in the retest rejects it even if faster.
  reset(DIAG_PERF);
  assert(applyCandidate() == 1);
  d.medBefore = med(1000, 0);
  d.medAfter = med(500, 1);
  finishComparison();
  assert(d.app == DA_RESTORED_AUTO && tex_threads_net() == 4);
  puts("ok  one more failure in the retest restores");

  // 5. Back in the middle: the experiment goes out, only once.
  reset(DIAG_QUALITY);
  assert(applyCandidate() == 1 && budget() == 160);
  assert(undoExperiment() == 1 && budget() == 96);
  assert(undoExperiment() == 0);
  puts("ok  cancelar no meio desfaz o candidato");

  // 6. MANUAL CHOICE in Settings (300 requested, 160 is the ceiling without
  // MemTotal): the candidate doesn't touch the budget, only the rest.
  tex_set_budget_mb(300);
  assert(budget() == 160);
  reset(DIAG_PERF);
  assert(applyCandidate() == 1);
  assert(budget() == 160 && tex_threads_net() == 2);
  assert(undoExperiment() == 1);
  tex_set_budget_mb(0);
  assert(budget() == 96);
  puts("ok  memory chosen in Settings isn't touched by the optimizer");

  // 7. A candidate equal to what's in effect applies nothing.
  reset(DIAG_QUALITY);
  tex_set_budget_auto_mb(160);
  assert(applyCandidate() == 0 && d.app == DA_SAME);
  tex_set_budget_auto_mb(0);
  puts("ok  candidate equal to the current profile: nothing applied");

  // 8. STARTUP: a disk profile above the ceiling (TV swapped, old file) is
  // capped; a pending checkpoint (interrupted experiment) is discarded.
  data_write("diagnostico-otimizacao.cfg", "versao=2\nmodo=qualidade\ntex_mb=999\nfios_rede=9\nheroi=3840\n");
  data_write("diagnostico-otimizacao.checkpoint", "versao=2\nestado=experiment_pending\n");
  diagnostics_recover_checkpoint();
  assert(budget() == 160 && tex_threads_net() == 4 && tex_ceiling_hero() == 1920);
  assert(!data_read("diagnostico-otimizacao.checkpoint"));
  puts("ok  disk profile limited by RAM; interrupted experiment discarded");

  // 9. HIGHLIGHT SUGGESTION: the worse retest undoes the setting swap.
  reset(DIAG_QUALITY);
  settings_set_highlight(3, 1);          // TMDB, outra arte ligada
  d.sugState = DS_TESTING;
  d.sugSourceBefore = 3; d.sugDifBefore = 1;
  settings_set_highlight(2, 1);          // what the suggestion applied
  d.sugA = med(1000, 0);
  d.sugB = med(3000, 0);
  finishSuggestion();
  assert(d.sugState == DS_UNDONE && settings_hero_source() == 3 && settings_hero_art_different());
  d.sugState = DS_TESTING;
  settings_set_highlight(0, 0);
  d.sugA = med(3000, 0);
  d.sugB = med(1000, 0);
  finishSuggestion();
  assert(d.sugState == DS_KEPT && settings_hero_source() == 0 && !settings_hero_art_different());
  puts("ok  sugestao do destaque: pior desfaz, melhor mantem");

  // 10. PER REQUEST IN THE REPORT: the C9 case (24/09) — two Apple arts of
  // ~1.4 s and a blown 6 s deadline. The sum (8718) stays in download_ms; the
  // average of the successful ones and the worst request come separately.
  reset(DIAG_QUALITY);
  memset(d.source2, 0, sizeof d.source2);
  d.source2[PTV_SOURCE_APPLE].ok = 2;
  d.source2[PTV_SOURCE_APPLE].failures = 1;
  d.source2[PTV_SOURCE_APPLE].downloadMs = 8718;
  d.source2[PTV_SOURCE_APPLE].downloadOkMs = 2718;
  d.source2[PTV_SOURCE_APPLE].downloadWorstMs = 6000;
  buildReport();
  assert(strstr(d.report, "arte_fonte=apple|ok=2|falhas=1|resolve_ms=0|download_ms=8718|"));
  assert(strstr(d.report, "|download_medio_ms=1359|download_pior_ms=6000\narte_fonte=fanart"));
  assert(strstr(d.report, "arte_fonte=fanart|ok=0|falhas=0|") &&
         strstr(strstr(d.report, "arte_fonte=fanart"), "download_medio_ms=-1|download_pior_ms=0\n"));
  puts("ok  report: average and worst request per source, besides the sum");

  tex_end();
  { char cmd[128]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir); if (system(cmd)) {} }
  return 0;
}
