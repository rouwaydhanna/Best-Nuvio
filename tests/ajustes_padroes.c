// FACTORY DEFAULTS OF THE SETTINGS, checked against each one's comment.
//
// `valor[]` in ajustes.c is POSITIONAL. In 876742e a default for
// an option that does not exist in the enum ("resetar foco ao iniciar") went into it and each default
// from AJ_RAIL to AJ_RESOLUCAO started falling on the next option — it only reappeared
// as a visible defect on 22/09, when a capture ran without ajustes.txt and
// the cards came out as pills (126 dp rounding, the WIDTH default).
// This test reads the already-compiled vector, before any file, and checks the
// range that misaligned the most plus the two new options of the highlight art.
#include "../src/ajustes.c"
#include <assert.h>
#include <unistd.h>

static void testarMigracaoDoFundo(void) {
  char dir[] = "/tmp/nuvio-fundo-v2-XXXXXX", caminho[256];
  FILE *f;
  assert(mkdtemp(dir));
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
  f = fopen(caminho, "w"); assert(f);
  fputs("heroFundoLocal 7\n", f); fclose(f);
  ajustes_dir(dir);
  assert(ajustes_hero_fonte() == ARTEHERO_ANIME);
  f = fopen(caminho, "w"); assert(f);
  fputs("heroFundoLocal 6\n", f); fclose(f);
  ajustes_dir(dir);
  assert(ajustes_hero_fonte() == ARTEHERO_AUTO);
  f = fopen(caminho, "w"); assert(f);
  fputs("heroFundoLocalV2 6\n", f); fclose(f);
  ajustes_dir(dir);
  assert(ajustes_hero_fonte() == ARTEHERO_ANIME);
  unlink(caminho);
  rmdir(dir);
}

int main(void) {
  // Home: layout and highlight art.
  assert(valor[AJ_HERO_FUNDO] == 0);          // Automatico
  assert(valor[AJ_HERO_ARTE_DIF] == 1);       // Off: same photo as the card
  assert(valor[AJ_HERO_TRAILER] == 0);
  // The range that used to be off by one.
  assert(valor[AJ_RAIL] == 0);                // recolhida
  assert(valor[AJ_RAIL_MODERNA] == 1);        // desligada
  assert(valor[AJ_RAIL_BLUR] == 0);
  assert(valor[AJ_ROTULOS] == 1);             // rotulos desligados
  assert(valor[AJ_CW_LIGADO] == 0);
  assert(valor[AJ_DET_VEU] == 100);
  // Trailer source (trailerfonte.h): starts as Automatic, and local to this device,
  // and the key does not collide with anything from the account.
  assert(valor[AJ_TRAILER_FONTE] == 0);
  assert(OPCOES[AJ_TRAILER_FONTE].n == 4);
  assert(!strcmp(CHAVE[AJ_TRAILER_FONTE], "trailerFonteLocal"));
  assert(!strcmp(CHAVE[AJ_TRAILER_ASPECTO], "trailerAspecto"));
  assert(!strcmp(CHAVE[AJ_TRAILER_FONTE + 1], "focusedPosterBackdropExpandEnabled"));
  assert(somenteDesteAparelho(AJ_TRAILER_FONTE));
  assert(valor[AJ_EXPANDIR] == 0);
  assert(valor[AJ_EXPANDIR_ATRASO] == 3);
  assert(valor[AJ_PROF] == 1);                // profundidade desligada
  assert(valor[AJ_PROF_BORDA] == 28);         // cardDepthEdgeStrength
  assert(valor[AJ_PROF_BRILHO] == 10);        // cardDepthSheenStrength
  assert(valor[AJ_LARGURA_DP] == 126);
  assert(valor[AJ_RAIO_DP] == 12);            // canto normal, nao pilula
  assert(valor[AJ_QUALIDADE_IMG] == 1);       // Padrao
  assert(valor[AJ_IDIOMA] == 1);              // English (release publico)
  assert(valor[AJ_ANIM] == 0);                // animacoes completas
  assert(valor[AJ_RESOLUCAO] == 0);           // 1080p
  assert(valor[AJ_TEMA] == 0);
  // After the theme the vector was already right; the "+" saves to Trakt.
  assert(valor[AJ_SALVOS_DEST] == 1);
  // The source list follows the indices stored in heroFundoLocalV2.
  assert(OPCOES[AJ_HERO_FUNDO].n == ARTEHERO_N_ESCOLHAS);
  assert(!strcmp(V_HERO_FONTE[ARTEHERO_TRAKT], "Trakt"));
  assert(!strcmp(V_HERO_FONTE[ARTEHERO_APPLE], "Apple TV"));
  assert(!strcmp(V_HERO_FONTE[ARTEHERO_ANIME], "Anime (Kitsu / AniList)"));
  assert(!strcmp(CHAVE[AJ_HERO_FUNDO], "heroFundoLocalV2"));
  assert(!strcmp(CHAVE[AJ_DIAGNOSTICO - 1], "mdblist_show_mal"));
  assert(valor[AJ_DIAGNOSTICO] == 0);
  assert(valor[AJ_MDB_MAL] == 0);
  testarMigracaoDoFundo();
  puts("ajustes_padroes: ok");
  return 0;
}
