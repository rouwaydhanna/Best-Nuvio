// FACTORY DEFAULTS OF THE SETTINGS, checked against each one's comment.
//
// `valor[]` in settings.c is POSITIONAL. In 876742e a default for
// an option that does not exist in the enum ("resetar foco ao iniciar") went into it and each default
// from AJ_RAIL to AJ_RESOLUTION started falling on the next option — it only reappeared
// as a visible defect on 22/09, when a capture ran without ajustes.txt and
// the cards came out as pills (126 dp rounding, the WIDTH default).
// This test reads the already-compiled vector, before any file, and checks the
// range that misaligned the most plus the two new options of the highlight art.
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
  assert(OPTIONS[AJ_TRAILER_SOURCE].n == 4);
  assert(!strcmp(KEY[AJ_TRAILER_SOURCE], "trailerFonteLocal"));
  assert(!strcmp(KEY[AJ_TRAILER_ASPECT], "trailerAspecto"));
  assert(!strcmp(KEY[AJ_TRAILER_SOURCE + 1], "focusedPosterBackdropExpandEnabled"));
  assert(onlyOfThisDevice(AJ_TRAILER_SOURCE));
  assert(value[AJ_EXPAND] == 0);
  assert(value[AJ_EXPAND_DELAY] == 3);
  assert(value[AJ_PROF] == 1);                // profundidade desligada
  assert(value[AJ_PROF_BORDER] == 28);         // cardDepthEdgeStrength
  assert(value[AJ_PROF_GLOW] == 10);        // cardDepthSheenStrength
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
  assert(!strcmp(KEY[AJ_DIAGNOSTICS - 1], "mdblist_show_mal"));
  assert(value[AJ_DIAGNOSTICS] == 0);
  assert(value[AJ_MDB_BADLY] == 0);
  testMigrationOfBg();
  puts("ajustes_padroes: ok");
  return 0;
}
