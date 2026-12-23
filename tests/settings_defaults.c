// FACTORY DEFAULTS OF THE SETTINGS, checked against each one's comment.
//
// `value[]` in settings.c used to be POSITIONAL, and a default for an option that did
// not exist shifted all the following ones: the cards came out as pills (126 dp of
// rounding, the default of the width). It is written by name since the settings
// review. This test reads the compiled vector, before any file, and then what the
// screen does with it: the rows that show two options as one, and the rows that go
// away while they cannot do anything.
#include "../src/settings.c"
#include <assert.h>
#include <unistd.h>

static void testMigrationOfBg(void) {
  char dir[] = "/tmp/nuvio-fundo-v2-XXXXXX", path_str[256];
  FILE *f;
  assert(mkdtemp(dir));
  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dir);
  f = fopen(path_str, "w"); assert(f);
  fputs("heroFundoLocal 7\n", f); fclose(f);
  settings_dir(dir);
  assert(settings_hero_source() == HERO_ART_ANIME);
  f = fopen(path_str, "w"); assert(f);
  fputs("heroFundoLocal 6\n", f); fclose(f);
  settings_dir(dir);
  assert(settings_hero_source() == HERO_ART_AUTO);
  f = fopen(path_str, "w"); assert(f);
  fputs("heroFundoLocalV2 6\n", f); fclose(f);
  settings_dir(dir);
  assert(settings_hero_source() == HERO_ART_ANIME);
  unlink(path_str);
  rmdir(dir);
}

static int shows(int op) { return !noRow(op) && !hiddenNow(op); }

// ONE CHOICE, TWO SAVED OPTIONS: every value read back is the one written, and the
// saved options keep meaning what they meant before there was one row for them.
static void testMerged(void) {
  static const int M[] = { AJ_M_SIZE, AJ_M_CW_SHAPE, AJ_M_BADGES, AJ_M_ON_PLAY, AJ_M_HDR, AJ_M_TRAILERS };
  unsigned i;
  int v, one;
  mergedRead();
  assert(value[AJ_M_BADGES] == 1 && value[AJ_M_ON_PLAY] == 0);   // Quiet, Best source
  assert(value[AJ_M_HDR] == 2 && value[AJ_M_TRAILERS] == 3);     // Controls, Both
  for (one = 0; one < 2; one++) {
    value[AJ_ONE_ROW] = !one;
    for (i = 0; i < sizeof M / sizeof *M; i++)
      for (v = 0; v < OPTIONS[M[i]].n; v++) {
        mergedWrite(M[i], v);
        value[M[i]] = -1;
        mergedRead();
        assert(value[M[i]] == v);
      }
  }
  mergedWrite(AJ_M_ON_PLAY, 1);
  assert(!settings_source_manual() && value[AJ_SOURCE_AUTO] == 1);
  mergedWrite(AJ_M_ON_PLAY, 2);
  assert(settings_source_manual() && value[AJ_SOURCE_AUTO] == 1);   // kept for later
  mergedWrite(AJ_M_BADGES, 0);
  assert(!settings_availability());
  mergedWrite(AJ_M_HDR, 1);
  assert(settings_subtitle_hdr_smooth() && !settings_controls_hdr());
  value[AJ_ONE_ROW] = 1;
  value[AJ_WIDTH_DP] = 140;                         // a size typed before the review
  mergedRead();
  assert(value[AJ_M_SIZE] == 2 && value[AJ_WIDTH_DP] == 140);   // shown as Large, not changed
  value[AJ_WIDTH_DP] = 126; value[AJ_ONE_ROW] = 0;
  mergedWrite(AJ_M_ON_PLAY, 0); mergedWrite(AJ_M_BADGES, 1); mergedWrite(AJ_M_HDR, 2);
}

// A ROW THAT CANNOT DO ANYTHING IS NOT THERE.
static void testHidden(void) {
  int i, s, n, showing = 0;
  value[AJ_ONE_ROW] = 0; value[AJ_THREE_PLACES] = 0;
  screenRefresh();
  assert(!shows(AJ_HERO) && !shows(AJ_EXPAND) && !shows(AJ_BAR_RIGHT) && !shows(AJ_MENU_DISCOVER));
  assert(!shows(AJ_SIMKL) && !shows(AJ_SEND_AUTO) && !shows(AJ_TK_LAST));
  value[AJ_ONE_ROW] = 1; value[AJ_THREE_PLACES] = 1;
  assert(shows(AJ_HERO) && shows(AJ_EXPAND) && shows(AJ_TRAILER_POSTER) && shows(AJ_BAR_RIGHT));
  value[AJ_EXPAND] = 1;
  assert(!shows(AJ_EXPAND_DELAY) && !shows(AJ_TRAILER_POSTER));
  value[AJ_EXPAND] = 0;
  value[AJ_PROT_DELAY] = 0;
  assert(shows(AJ_PROT_DELAY) && !shows(AJ_PROT_SEE) && !shows(AJ_PROT_CLOCK));
  value[AJ_PROT_DELAY] = 3; value[AJ_ONE_ROW] = 0; value[AJ_THREE_PLACES] = 0;
  // Every page starts on a row that shows, and no heading is left alone.
  screenRefresh();
  for (s = 0; s < nSections; s++) {
    assert(focusable(firstDaSection(s)));
    for (i = secIni[s] + 1, n = 0; i < secEnd(s); i++) {
      if (SCREEN[i].kind == IT_OPC) { n += shown[i]; showing += shown[i]; }
      else { int j = i + 1, any = 0;
             while (j < secEnd(s) && SCREEN[j].kind == IT_OPC) any |= shown[j++];
             assert(shown[i] == any); }
    }
    assert(n > 0);
  }
  printf("  %d rows show in the 2.0 look, with no account linked\n", showing);
}

// Who had "Show Continue Watching" off keeps the row off, once, in Edit Home rows.
static void testContinueWatchingOff(void) {
  value[AJ_CW_ON] = 1;
  assert(settings_cw_was_off() == 1);
  assert(settings_cw_was_off() == 0 && is_on(AJ_CW_ON));
  settings_apply_blob("{\"features\":{\"layout_settings\":{"
                      "\"continue_watching_enabled\":{\"type\":\"boolean\",\"value\":false}}}}");
  assert(settings_cw_was_off() == 0);
}

int main(void) {
  // Home: layout and highlight art.
  assert(value[AJ_HERO_BG] == 0);          // Automatico
  assert(value[AJ_HERO_ART_DIF] == 1);       // Off: same photo as the card
  assert(value[AJ_HERO_TRAILER] == 0);
  // The range that used to be off by one.
  assert(value[AJ_RAIL] == 0);                // recolhida
  assert(value[AJ_RAIL_MODERN] == 1);        // desligada
  assert(value[AJ_RAIL_BLUR] == 0);
  assert(value[AJ_LABELS] == 1);             // rotulos desligados
  assert(value[AJ_CW_ON] == 0);
  assert(value[AJ_DET_VEIL] == 100);
  // Trailer source (trailer_source.h): starts as Automatic, and local to this device,
  // and the key does not collide with anything from the account.
  assert(value[AJ_TRAILER_SOURCE] == 0);
  assert(OPTIONS[AJ_TRAILER_SOURCE].n == 3);   // no YouTube outside Samsung
  assert(!strcmp(KEY[AJ_TRAILER_SOURCE], "trailerFonteLocal"));
  assert(!strcmp(KEY[AJ_TRAILER_ASPECT], "trailerAspecto"));
  assert(!strcmp(KEY[AJ_EXPAND], "focusedPosterBackdropExpandEnabled"));
  assert(onlyOfThisDevice(AJ_TRAILER_SOURCE));
  assert(value[AJ_EXPAND] == 0);
  assert(value[AJ_EXPAND_DELAY] == 3);
  assert(value[AJ_PROF] == 1);                // profundidade desligada
  assert(value[AJ_WIDTH_DP] == 126);
  assert(value[AJ_RADIUS_DP] == 12);            // normal corner, not a pill
  assert(value[AJ_QUALITY_IMG] == 1);       // Padrao
  assert(value[AJ_LANG] == 1);              // English (release publico)
  assert(value[AJ_ANIM] == 0);                // animacoes completas
  assert(value[AJ_RESOLUTION] == 0);           // 1080p
  assert(value[AJ_THEME] == 0);
  // After the theme the vector was already right; the "+" saves to Trakt.
  assert(value[AJ_SAVED_DEST] == 1);
  // The source list follows the indices stored in heroFundoLocalV2.
  assert(OPTIONS[AJ_HERO_BG].n == HERO_ART_N_CHOICES);
  assert(!strcmp(V_HERO_SOURCE[HERO_ART_TRAKT], "Trakt"));
  assert(!strcmp(V_HERO_SOURCE[HERO_ART_APPLE], "Apple TV"));
  assert(!strcmp(V_HERO_SOURCE[HERO_ART_ANIME], "Anime (Kitsu / AniList)"));
  assert(!strcmp(KEY[AJ_HERO_BG], "heroFundoLocalV2"));
  assert(value[AJ_DIAGNOSTICS] == 0);
  testMigrationOfBg();
  testMerged();
  testHidden();
  testContinueWatchingOff();
  puts("ajustes_padroes: ok");
  return 0;
}
