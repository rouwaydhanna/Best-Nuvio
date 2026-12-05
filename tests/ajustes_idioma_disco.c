// #129: SUBTITLE AND AUDIO LANGUAGE CHOSEN ON THE TV SURVIVES STARTUP.
//
// The report: "I chose English for subtitles and audio, I leave settings and it
// is not saved; the next movie does not turn on the English subtitle". The ajustes.txt
// received "legendaIdioma 3" just fine — what lost it was the READING.
// ajustes_dir reads the file passing each value through limita(), which for the two
// language lines consults nValores() -> nLingua. And nLingua was only
// filled in by rotulosDeIdioma(), called AFTER the read loop: at
// startup the list had "1 value", every index >= 1 was refused as out of
// range, and the subtitle went back to "Da conta" and the audio to "Original".
//
// This test writes the file as gravar() would write it, reads with ajustes_dir in
// a process that never opened the Settings screen (nLingua zeroed, same as
// startup) and checks the index AND what reaches linguas.c, which is what the
// player consults (ling_legenda/ling_audio).
#include "../src/ajustes.c"
#include <assert.h>
#include <unistd.h>

int main(void) {
  char dir[] = "/tmp/nuvio-aj-idioma-XXXXXX";
  char caminho[700];
  FILE *f;
  int en = -1, es = -1, i;
  assert(mkdtemp(dir));
  for (i = 0; i < ling_opcao_n(); i++) {
    if (!strcmp(ling_opcao_codigo(i), "en")) en = i;
    if (!strcmp(ling_opcao_codigo(i), "es")) es = i;
  }
  assert(en > 1 && es > 1);
  assert(nLingua == 0);   // the startup state: the screen never opened

  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
  f = fopen(caminho, "w");
  assert(f);
  fprintf(f, "legendaIdioma %d\naudioIdioma %d\nlegendaFavoritos 1\n", en, es);
  fclose(f);

  ajustes_dir(dir);
  assert(valor[AJ_LEG_LINGUA] == en);
  assert(valor[AJ_AUD_LINGUA] == es);
  assert(!strcmp(ling_legenda(), "en"));
  assert(!strcmp(ling_audio(), "es"));
  assert(ling_favoritos_mascara() == 1);
  assert(ling_legenda_visivel("pt-BR") && !ling_legenda_visivel("pt-PT"));

  // The account with another language does not undo this TV's choice (linguas.c: the
  // local one wins). It is the blob of the "[ajustes] idiomas da conta" line in the report.
  ajustes_aplicar_blob("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":{\"type\":\"string\",\"value\":\"pt-br\"},"
    "\"preferred_audio_language\":{\"type\":\"string\",\"value\":\"\"}}}}");
  assert(valor[AJ_LEG_LINGUA] == en);
  assert(valor[AJ_AUD_LINGUA] == es);
  assert(!strcmp(ling_legenda(), "en"));
  assert(!strcmp(ling_audio(), "es"));

  // OPENING THE SETTINGS SCREEN does not zero the choice (#129, the field cause):
  // conferirPadroes compared the language against the table's n=2 and reset everything
  // to "Da conta" — "padrao fora da lista em 4 (\"Idioma do áudio\")".
  ajustes_iniciar();
  assert(valor[AJ_LEG_LINGUA] == en);

  // The favorites modal accumulates choices and only saves on finishing.
  favoritosAberto = 1;
  favoritosTemp = ling_favoritos_mascara();
  favoritosFoco = 2; // English, after Brazilian Portuguese
  eventoFavoritos(SDLK_RETURN);
  assert(ling_favoritos_mascara() == 1);
  favoritosFoco = ling_favorito_n() + 1;
  eventoFavoritos(SDLK_RETURN);
  assert(!favoritosAberto && ling_favoritos_mascara() == 3);
  assert(ling_legenda_visivel("eng") && !ling_legenda_visivel("pt-PT"));
  assert(valor[AJ_AUD_LINGUA] == es);
  ajustes_iniciar();
  assert(valor[AJ_LEG_LINGUA] == en);

  // What stayed on disk is still the choice, for the next startup.
  { char linha[96]; int achouLeg = 0, achouFav = 0;
    f = fopen(caminho, "r");
    assert(f);
    while (fgets(linha, sizeof linha, f)) {
      int v;
      if (sscanf(linha, "legendaIdioma %d", &v) == 1) { assert(v == en); achouLeg = 1; }
      if (sscanf(linha, "legendaFavoritos %d", &v) == 1) { assert(v == 3); achouFav = 1; }
    }
    fclose(f);
    assert(achouLeg && achouFav); }

  unlink(caminho);
  { char tmp[700]; snprintf(tmp, sizeof tmp, "%s/ajustes.tmp", dir); unlink(tmp); }
  rmdir(dir);
  puts("ajustes_idioma_disco: ok");
  return 0;
}
