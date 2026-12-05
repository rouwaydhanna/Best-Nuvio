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
#include "ajustes.h"
#include "corviva.h"

static int falhas;
static void confere(const char *o_que, int obtido, int esperado) {
  int ok = obtido == esperado;
  printf("  %-46s %s (obtido %d, esperado %d)\n", o_que, ok ? "ok    " : "FALHOU", obtido, esperado);
  if (!ok) falhas++;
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
    "\"continue_watching_enabled\":{\"type\":\"boolean\",\"value\":false},"
    "\"continue_watching_card_style\":{\"type\":\"string\",\"value\":\"POSTER\"},"
    "\"continue_watching_sort_mode\":{\"type\":\"string\",\"value\":\"streaming_style\"},"
    "\"blur_unwatched_episodes\":{\"type\":\"boolean\",\"value\":true},"
    "\"detail_page_trailer_button_enabled\":{\"type\":\"boolean\",\"value\":false},"
    "\"focused_poster_backdrop_expand_delay_seconds\":{\"type\":\"int\",\"value\":4},"
    "\"card_depth_enabled\":{\"type\":\"boolean\",\"value\":false},"
    "\"card_depth_edge_strength\":{\"type\":\"int\",\"value\":80},"
    "\"poster_card_width_dp\":{\"type\":\"int\",\"value\":150},"
    "\"poster_card_corner_radius_dp\":{\"type\":\"int\",\"value\":12},"
    "\"chave_que_este_app_nao_conhece\":{\"type\":\"string\",\"value\":\"x\"}"
    "}}}";

  printf("aplicando blob da conta...\n");
  ajustes_aplicar_blob(BLOB);

  printf("\nbooleanos (true do web = LIGADO):\n");
  confere("modernLandscapePostersEnabled:true -> ligado", ajustes_posteres_deitados(), 1);
  confere("modernHeroFullScreenBackdropEnabled:false",    ajustes_hero_cheio(), 0);
  confere("modernSidebar:false -> desligado",             ajustes_rail_moderna(), 0);
  confere("heroSectionEnabled:false -> desligado",        ajustes_hero_ligado(), 0);
  confere("posterLabelsEnabled:false",                    ajustes_rotulos_poster(), 0);
  confere("hideUnreleasedContent:true",                   ajustes_ocultar_nao_lancados(), 1);
  confere("continueWatchingEnabled:false",                ajustes_cw_ligado(), 0);
  confere("blurUnwatchedEpisodes:true",                   ajustes_desfocar_nao_assistidos(), 1);
  confere("detailPageTrailerButtonEnabled:false",         ajustes_botao_trailer(), 0);
  confere("cardDepthEnabled:false",                       ajustes_profundidade(), 0);

  printf("\ncollapseSidebar:true = \"Recolhida\" (indice 0):\n");
  confere("rail recolhida",                               ajustes_rail_recolhida(), 1);

  printf("\nenums de texto:\n");
  confere("discoverLocation \"in_sidebar\" -> 1",         ajustes_local_descobrir(), 1);
  confere("homeImdbRatingsVisibility \"HIDE_ALL\"",       ajustes_notas_home(), 0);
  confere("continueWatchingCardStyle \"poster\" -> 2",    ajustes_cw_estilo(), 2);
  confere("continueWatchingSortMode \"streaming_style\"", ajustes_cw_ordem(), 1);

  printf("\nnumeros:\n");
  confere("focusedPosterBackdropExpandDelaySeconds 4",
          (int)(ajustes_expandir_poster_atraso() + 0.5f), 4);
  confere("cardDepthEdgeStrength 80 -> 0.80",
          (int)(ajustes_profundidade_borda() * 100.0f + 0.5f), 80);
  confere("posterCardWidthDp 150",                        ajustes_largura_poster_dp(), 150);
  confere("posterCardCornerRadiusDp 12",                  ajustes_raio_poster_dp(), 12);

  // Second round: a text value this app does NOT know (new web version, new
  // option). The option must STAY AS IT IS. Falling back to a default here
  // would invent a preference the person never set — and they'd see the TV
  // change by itself without touching anything.
  printf("\nvalor desconhecido nao inventa preferencia:\n");
  { int antesDescobrir = ajustes_local_descobrir();
    int antesEstilo    = ajustes_cw_estilo();
    ajustes_aplicar_blob(
      "{\"features\":{\"layout_settings\":{"
      "\"discover_location\":{\"type\":\"string\",\"value\":\"modo_que_nao_existe\"},"
      "\"continue_watching_card_style\":{\"type\":\"string\",\"value\":\"3d\"}}}}");
    confere("discoverLocation invalido -> mantido", ajustes_local_descobrir(), antesDescobrir);
    confere("cardStyle invalido -> mantido",        ajustes_cw_estilo(), antesEstilo); }

  // And a missing key doesn't change anything either: a one-option blob can't
  // zero the other 39.
  printf("\nchave ausente nao mexe no resto:\n");
  { int antes = ajustes_largura_poster_dp();
    ajustes_aplicar_blob("{\"features\":{\"layout_settings\":{"
                         "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":true}}}}");
    confere("largura preservada por blob parcial", ajustes_largura_poster_dp(), antes);
    confere("a chave que veio foi aplicada",       ajustes_hero_ligado(), 1); }

  // --- THE WAY BACK (#85) ---------------------------------------------------
  //
  // The defect these cases fence in is the worst of this area: a malformed
  // settings push gives no error, it ERASES from the account what only the web
  // app uses. Each case below is one of ajustes_mesclar_blob's locks.
  printf("\ncostura de subida (#85):\n");
  { static const char *BASE =
      "{\"version\":1,\"features\":{\"layout_settings\":{"
      "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":false},"
      "\"poster_card_width_dp\":{\"type\":\"int\",\"value\":150},"
      "\"continue_watching_card_style\":{\"type\":\"string\",\"value\":\"POSTER\"},"
      "\"chave_que_este_app_nao_conhece\":{\"type\":\"string\",\"value\":\"x\"}"
      "},\"outra_feature\":{\"coisa_do_web\":{\"type\":\"int\",\"value\":7}}}}";
    char *saida = NULL;
    int n;
    // Estado local diferente da base nas tres chaves conhecidas.
    ajustes_aplicar_blob("{\"features\":{\"layout_settings\":{"
      "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":true},"
      "\"poster_card_width_dp\":{\"type\":\"int\",\"value\":132},"
      "\"continue_watching_card_style\":{\"type\":\"string\",\"value\":\"WIDE\"}}}}");
    n = ajustes_mesclar_blob(BASE, &saida);
    confere("tres chaves reescritas", n, 3);
    if (saida) {
      confere("booleano local sobe",
              strstr(saida, "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":true}") != NULL, 1);
      confere("numero local sobe",
              strstr(saida, "\"poster_card_width_dp\":{\"type\":\"int\",\"value\":132}") != NULL, 1);
      // SERVER CASING: the base stored "POSTER" in uppercase, so the new value
      // also goes out in uppercase — the web stores these enums that way.
      confere("enum sobe na caixa que a conta usava",
              strstr(saida, "\"value\":\"WIDE\"") != NULL, 1);
      // WHAT THIS APP DOESN'T KNOW STAYS INTACT. It's the lock that keeps the TV
      // from erasing from the account the preferences only the web app has.
      confere("chave desconhecida preservada",
              strstr(saida, "\"chave_que_este_app_nao_conhece\":{\"type\":\"string\",\"value\":\"x\"}") != NULL, 1);
      confere("feature inteira desconhecida preservada",
              strstr(saida, "\"coisa_do_web\":{\"type\":\"int\",\"value\":7}") != NULL, 1);
      // AND NOTHING IS INVENTED: a key the account doesn't have doesn't appear in
    // the blob.
      confere("chave ausente na conta nao e criada",
              strstr(saida, "card_depth_enabled") == NULL, 1);
      free(saida);
    } else falhas++;

    // Second stitch, now with local EQUAL to the base: nothing to send. Acts as a
    // brake on sync — a cycle with no real difference doesn't generate a push.
    saida = NULL;
    n = ajustes_mesclar_blob(
      "{\"features\":{\"layout_settings\":{"
      "\"hero_section_enabled\":{\"type\":\"boolean\",\"value\":true}}}}", &saida);
    confere("sem diferenca -> nada a subir", n, 0);
    confere("e sem saida alocada", saida == NULL, 1);

    // Empty/absent blob: without a base there is no stitch (lock 1 of
    // empurrarAjustes).
    confere("sem base -> 0", ajustes_mesclar_blob(NULL, &saida), 0);
    confere("base vazia -> 0", ajustes_mesclar_blob("", &saida), 0);

    // DEVICE SETTING DOESN'T GO UP, even if the account has the key: the living
    // room TV and the bedroom one don't have the same RAM or the same screen.
    saida = NULL;
    n = ajustes_mesclar_blob(
      "{\"features\":{\"layout_settings\":{"
      "\"resolucao_ui\":{\"type\":\"int\",\"value\":0},"
      "\"texturas_mb\":{\"type\":\"int\",\"value\":0}}}}", &saida);
    confere("ajuste de aparelho fica local", n, 0);
    free(saida); }

  // --- DYNAMIC THEME (live color) -------------------------------------------
  //
  // "Immersive dynamic" only exists on this TV. The two locks:
  // the account doesn't undo the local choice (the blob always carries one of
  // the web's twelve themes), and the upload doesn't touch selected_theme —
  // neither with a value the web doesn't know, nor with the default, which would
  // erase the theme chosen there.
  printf("\ntema dinamico e local:\n");
  { char dir[] = "/tmp/nuvio-conta-tema.XXXXXX", cam[200];
    static const char *CONTA_JADE =
      "{\"version\":1,\"features\":{\"theme_settings\":{"
      "\"selected_theme\":{\"type\":\"string\",\"value\":\"JADE\"}}}}";
    char *saida = NULL;
    FILE *f;
    int n;
    if (!mkdtemp(dir)) { falhas++; goto fim; }
    snprintf(cam, sizeof cam, "%s/ajustes.txt", dir);
    f = fopen(cam, "w");
    fputs("selected_theme 13\nfonteAppLocal 2\n", f); fclose(f); // Open Sans local
    ajustes_dir(dir);
    confere("local = Dinâmica imersiva", ajustes_cor_viva(), CORVIVA_IMERSIVA);
    confere("fonte local = Open Sans", ajustes_fonte_app(), 2);
    ajustes_aplicar_blob(CONTA_JADE);
    confere("JADE da conta nao desfaz o dinamico", ajustes_cor_viva(), CORVIVA_IMERSIVA);
    confere("blob da conta nao desfaz fonte local", ajustes_fonte_app(), 2);
    n = ajustes_mesclar_blob(CONTA_JADE, &saida);
    confere("dinamico nao sobe (nada a costurar)", n, 0);
    confere("e o JADE da conta fica", saida == NULL, 1);
    free(saida); saida = NULL;
    // The four dynamic indexes from earlier versions become the single visible
    // dynamic option, including index 12 which used to be a plain one.
    { int antigo;
      for (antigo = 12; antigo <= 15; antigo++) {
        char linha[40], nome[80];
        f = fopen(cam, "w");
        snprintf(linha, sizeof linha, "selected_theme %d\n", antigo);
        fputs(linha, f); fclose(f);
        ajustes_dir(dir);
        snprintf(nome, sizeof nome, "tema dinamico antigo %d migra", antigo);
        confere(nome, ajustes_cor_viva(), CORVIVA_IMERSIVA);
      }
    }
    // FIXED theme here: the account sends again, and the upload counts again.
    f = fopen(cam, "w");
    fputs("selected_theme 2\n", f); fclose(f);         // Oceano
    ajustes_dir(dir);
    confere("local = tema fixo", ajustes_cor_viva(), 0);
    ajustes_aplicar_blob(CONTA_JADE);
    { float r, g, b; ajustes_acento(&r, &g, &b);
      confere("com tema fixo, o JADE da conta e aplicado",
              (int)(r * 255 + .5f) == 0x7b && (int)(g * 255 + .5f) == 0xf0, 1); }
    n = ajustes_mesclar_blob(
      "{\"features\":{\"theme_settings\":{"
      "\"selected_theme\":{\"type\":\"string\",\"value\":\"OCEAN\"}}}}", &saida);
    confere("tema fixo sobe", n, 1);
    confere("...como JADE", saida && strstr(saida, "\"value\":\"JADE\"") != NULL, 1);
    free(saida);
    snprintf(cam, sizeof cam, "rm -rf '%s'", dir);
    if (system(cam)) {}
  }
fim:

  printf("\n%s\n", falhas ? "TEM FALHA" : "TODOS OS AJUSTES CHEGARAM CERTOS");
  return falhas ? 1 : 0;
}
