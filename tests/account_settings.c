// Does the account blob reach the settings with the right MEANING?
//
// This is the test that matters most in this area, because the defect here is
// SILENT: an inverted mapping gives no error, doesn't crash, doesn't show up in
// the log — the person just thinks the TV "came with other options". Each case
// below was checked against the literal value the web app writes.
//
// Two cases are deliberately treacherous:
//   - the web's `true` becomes INDEX 0 ("On"), not 1;
//   - `collapseSidebar: true` becomes "Collapsed", which is also index 0.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>   // mkdtemp
#include "settings.h"
#include "live_color.h"

static int failures;
static void check(const char *o_that, int got, int expected) {
  int ok = got == expected;
  printf("  %-46s %s (got %d, expected %d)\n", o_that, ok ? "ok    " : "FALHOU", got, expected);
  if (!ok) failures++;
}

int main(void) {
  // Blob with EVERY value opposite to the factory default, so that any option
  // not applied shows up as a failure instead of coinciding.
  // REAL FORMAT, measured against the account on the TV: version + features,
  // snake_case key, value wrapped in {"type","value"}. The old test used a flat
  // camelCase map — it passed, and the app applied NOTHING on the device.
  // A test that doesn't use the server's format proves nothing.
  static const char *BLOB =
    "{\"version\":1,\"features\":{\"layout_settings\":{"
    "\"modern_landscape_posters_enabled\":{\"type\":\"boolean\",\"value\":true},"
    "\"modern_hero_full_screen_backdrop_enabled\":{\"type\":\"boolean\",\"value\":false},"
    "\"collapse_sidebar\":{\"type\":\"boolean\",\"value\":true},"
    "\"modern_sidebar\":{\"type\":\"boolean\",\"value\":false},"
    "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":false},"
    "\"discover_location\":{\"type\":\"string\",\"value\":\"IN_SIDEBAR\"},"
    "\"poster_labels_enabled\":{\"type\":\"boolean\",\"value\":false},"
    "\"hide_unreleased_content\":{\"type\":\"boolean\",\"value\":true},"
    "\"home_imdb_ratings_visibility\":{\"type\":\"string\",\"value\":\"HIDE_ALL\"},"
    "\"continue_watching_card_style\":{\"type\":\"string\",\"value\":\"POSTER\"},"
    "\"continue_watching_sort_mode\":{\"type\":\"string\",\"value\":\"streaming_style\"},"
    "\"blur_unwatched_episodes\":{\"type\":\"boolean\",\"value\":true},"
    "\"focused_poster_backdrop_expand_delay_seconds\":{\"type\":\"int\",\"value\":4},"
    "\"card_depth_enabled\":{\"type\":\"boolean\",\"value\":false},"
    "\"poster_card_width_dp\":{\"type\":\"int\",\"value\":150},"
    "\"poster_card_corner_radius_dp\":{\"type\":\"int\",\"value\":12},"
    "\"chave_que_este_app_nao_conhece\":{\"type\":\"string\",\"value\":\"x\"}"
    "}}}";

  printf("applying the account blob...\n");
  settings_apply_blob(BLOB);

  printf("\nbooleanos (true do web = LIGADO):\n");
  check("modernLandscapePostersEnabled:true -> ligado", settings_posters_landscape(), 1);
  check("modernHeroFullScreenBackdropEnabled:false",    settings_hero_full(), 0);
  check("modernSidebar:false -> desligado",             settings_rail_modern(), 0);
  // The one-row look has no Home without its big picture: the account's value is kept
  // (and goes back up as it came), but only the older layouts follow it.
  check("heroSectionEnabled:false, one row at a time",  settings_hero_on(), 1);
  { char *up = NULL;
    settings_merge_blob("{\"features\":{\"layout_settings\":{\"hero_section_enabled\":"
                        "{\"type\":\"boolean\",\"value\":true}}}}", &up);
    check("...and still false for the account",
          up && strstr(up, "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":false}") != NULL, 1);
    free(up); }
  check("posterLabelsEnabled:false",                    settings_labels_poster(), 0);
  check("hideUnreleasedContent:true",                   settings_hide_not_released(), 1);
  check("blurUnwatchedEpisodes:true",                   settings_blur_not_watched(), 1);
  check("cardDepthEnabled:false",                       settings_depth(), 0);

  printf("\ncollapseSidebar:true = \"Recolhida\" (indice 0):\n");
  check("rail recolhida",                               settings_rail_collapsed(), 1);

  printf("\nenums de texto:\n");
  check("discoverLocation \"in_sidebar\" -> 1",         settings_local_discover(), 1);
  check("homeImdbRatingsVisibility \"HIDE_ALL\"",       settings_ratings_home(), 0);
  check("continueWatchingCardStyle \"poster\" -> 2",    settings_cw_style(), 2);
  check("continueWatchingSortMode \"streaming_style\"", settings_cw_order(), 1);

  printf("\nnumeros:\n");
  check("focusedPosterBackdropExpandDelaySeconds 4",
          (int)(settings_expand_poster_delay() + 0.5f), 4);
  check("posterCardWidthDp 150",                        settings_width_poster_dp(), 150);
  check("posterCardCornerRadiusDp 12",                  settings_radius_poster_dp(), 12);

  // Second round: a text value this app does NOT know (new web version, new
  // option). The option must STAY AS IT IS. Falling back to a default here
  // would invent a preference the person never set — and they'd see the TV
  // change by itself without touching anything.
  printf("\nunknown value doesn't invent a preference:\n");
  { int beforeDiscover = settings_local_discover();
    int beforeStyle    = settings_cw_style();
    settings_apply_blob(
      "{\"features\":{\"layout_settings\":{"
      "\"discover_location\":{\"type\":\"string\",\"value\":\"modo_que_nao_existe\"},"
      "\"continue_watching_card_style\":{\"type\":\"string\",\"value\":\"3d\"}}}}");
    check("discoverLocation invalido -> mantido", settings_local_discover(), beforeDiscover);
    check("cardStyle invalido -> mantido",        settings_cw_style(), beforeStyle); }

  // And a missing key doesn't change anything either: a one-option blob can't
  // zero the other 39.
  printf("\nmissing key doesn't touch the rest:\n");
  { int before = settings_width_poster_dp();
    settings_apply_blob("{\"features\":{\"layout_settings\":{"
                         "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":true}}}}");
    check("largura preservada por blob parcial", settings_width_poster_dp(), before);
    check("the key that came was applied",       settings_hero_on(), 1); }

  // --- THE WAY BACK (#85) ---------------------------------------------------
  //
  // The defect these cases fence in is the worst of this area: a malformed
  // settings push gives no error, it ERASES from the account what only the web
  // app uses. Each case below is one of settings_merge_blob's locks.
  printf("\ncostura de subida (#85):\n");
  { static const char *BASE =
      "{\"version\":1,\"features\":{\"layout_settings\":{"
      "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":false},"
      "\"poster_card_width_dp\":{\"type\":\"int\",\"value\":150},"
      "\"continue_watching_card_style\":{\"type\":\"string\",\"value\":\"POSTER\"},"
      "\"chave_que_este_app_nao_conhece\":{\"type\":\"string\",\"value\":\"x\"}"
      "},\"outra_feature\":{\"coisa_do_web\":{\"type\":\"int\",\"value\":7}}}}";
    char *out2 = NULL;
    int n;
    // Local state differs from the base in the three known keys.
    settings_apply_blob("{\"features\":{\"layout_settings\":{"
      "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":true},"
      "\"poster_card_width_dp\":{\"type\":\"int\",\"value\":132},"
      "\"continue_watching_card_style\":{\"type\":\"string\",\"value\":\"WIDE\"}}}}");
    n = settings_merge_blob(BASE, &out2);
    check("tres chaves reescritas", n, 3);
    if (out2) {
      check("booleano local sobe",
              strstr(out2, "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":true}") != NULL, 1);
      check("numero local sobe",
              strstr(out2, "\"poster_card_width_dp\":{\"type\":\"int\",\"value\":132}") != NULL, 1);
      // SERVER CASING: the base stored "POSTER" in uppercase, so the new value
      // also goes out in uppercase — the web stores these enums that way.
      check("enum goes up in the case the account used",
              strstr(out2, "\"value\":\"WIDE\"") != NULL, 1);
      // WHAT THIS APP DOESN'T KNOW STAYS INTACT. It's the lock that keeps the TV
      // from erasing from the account the preferences only the web app has.
      check("chave desconhecida preservada",
              strstr(out2, "\"chave_que_este_app_nao_conhece\":{\"type\":\"string\",\"value\":\"x\"}") != NULL, 1);
      check("feature inteira desconhecida preservada",
              strstr(out2, "\"coisa_do_web\":{\"type\":\"int\",\"value\":7}") != NULL, 1);
      // AND NOTHING IS INVENTED: a key the account doesn't have doesn't appear in
    // the blob.
      check("key missing in the account isn't created",
              strstr(out2, "card_depth_enabled") == NULL, 1);
      free(out2);
    } else failures++;

    // Second stitch, now with local EQUAL to the base: nothing to send. Acts as a
    // brake on sync — a cycle with no real difference doesn't generate a push.
    out2 = NULL;
    n = settings_merge_blob(
      "{\"features\":{\"layout_settings\":{"
      "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":true}}}}", &out2);
    check("no difference -> nothing to upload", n, 0);
    check("and no output allocated", out2 == NULL, 1);

    // Empty/absent blob: without a base there is no stitch (lock 1 of
    // pushSettings).
    check("no base -> 0", settings_merge_blob(NULL, &out2), 0);
    check("base vazia -> 0", settings_merge_blob("", &out2), 0);

    // DEVICE SETTING DOESN'T GO UP, even if the account has the key: the living
    // room TV and the bedroom one don't have the same RAM or the same screen.
    out2 = NULL;
    n = settings_merge_blob(
      "{\"features\":{\"layout_settings\":{"
      "\"resolucao_ui\":{\"type\":\"int\",\"value\":0},"
      "\"texturas_mb\":{\"type\":\"int\",\"value\":0}}}}", &out2);
    check("device setting stays local", n, 0);
    free(out2); }

  // --- DYNAMIC THEME (live color) -------------------------------------------
  //
  // "Immersive dynamic" only exists on this TV. The two locks:
  // the account doesn't undo the local choice (the blob always carries one of
  // the web's twelve themes), and the upload doesn't touch selected_theme —
  // neither with a value the web doesn't know, nor with the default, which would
  // erase the theme chosen there.
  printf("\ntema dinamico e local:\n");
  { char dir[] = "/tmp/nuvio-conta-tema.XXXXXX", cam[200];
    static const char *ACCOUNT_JADE =
      "{\"version\":1,\"features\":{\"theme_settings\":{"
      "\"selected_theme\":{\"type\":\"string\",\"value\":\"JADE\"}}}}";
    char *out2 = NULL;
    FILE *f;
    int n;
    if (!mkdtemp(dir)) { failures++; goto end_pos; }
    snprintf(cam, sizeof cam, "%s/ajustes.txt", dir);
    f = fopen(cam, "w");
    fputs("selected_theme 13\nfonteAppLocal 2\n", f); fclose(f); // Open Sans local
    settings_dir(dir);
    check("local = Dinâmica imersiva", settings_color_live(), LIVE_COLOR_IMMERSIVE);
    check("local font = Open Sans", settings_source_app(), 2);
    settings_apply_blob(ACCOUNT_JADE);
    check("the account's JADE doesn't undo dynamic", settings_color_live(), LIVE_COLOR_IMMERSIVE);
    check("account blob doesn't undo the local font", settings_source_app(), 2);
    n = settings_merge_blob(ACCOUNT_JADE, &out2);
    check("dynamic isn't uploaded (nothing to stitch)", n, 0);
    check("and the account's JADE stays", out2 == NULL, 1);
    free(out2); out2 = NULL;
    // The four dynamic indexes from earlier versions become the single visible
    // dynamic option, including index 12 which used to be a plain one.
    { int old;
      for (old = 12; old <= 15; old++) {
        char line[40], name_str[80];
        f = fopen(cam, "w");
        snprintf(line, sizeof line, "selected_theme %d\n", old);
        fputs(line, f); fclose(f);
        settings_dir(dir);
        snprintf(name_str, sizeof name_str, "tema dinamico antigo %d migra", old);
        check(name_str, settings_color_live(), LIVE_COLOR_IMMERSIVE);
      }
    }
    // FIXED theme here: the account sends again, and the upload counts again.
    f = fopen(cam, "w");
    fputs("selected_theme 2\n", f); fclose(f);         // Oceano
    settings_dir(dir);
    check("local = tema fixo", settings_color_live(), 0);
    settings_apply_blob(ACCOUNT_JADE);
    { float r, g, b; settings_accent(&r, &g, &b);
      check("with a fixed theme, the account's JADE is applied",
              (int)(r * 255 + .5f) == 0x7b && (int)(g * 255 + .5f) == 0xf0, 1); }
    n = settings_merge_blob(
      "{\"features\":{\"theme_settings\":{"
      "\"selected_theme\":{\"type\":\"string\",\"value\":\"OCEAN\"}}}}", &out2);
    check("tema fixo sobe", n, 1);
    check("...as JADE", out2 && strstr(out2, "\"value\":\"JADE\"") != NULL, 1);
    free(out2);
    snprintf(cam, sizeof cam, "rm -rf '%s'", dir);
    if (system(cam)) {}
  }
end_pos:

  printf("\n%s\n", failures ? "HAS FAILURES" : "ALL SETTINGS ARRIVED CORRECTLY");
  return failures ? 1 : 0;
}
