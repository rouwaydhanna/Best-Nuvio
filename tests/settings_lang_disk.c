// #129: SUBTITLE AND AUDIO LANGUAGE CHOSEN ON THE TV SURVIVES STARTUP.
//
// The report: "I chose English for subtitles and audio, I leave settings and it
// is not saved; the next movie does not turn on the English subtitle". The ajustes.txt
// received "legendaIdioma 3" just fine — what lost it was the READING.
// settings_dir reads the file passing each value through limits2(), which for the two
// language lines consults nValues() -> nLanguage. And nLanguage was only
// filled in by labelsOfLang(), called AFTER the read loop: at
// startup the list had "1 value", every index >= 1 was refused as out of
// range, and the subtitle went back to "Da conta" and the audio to "Original".
//
// This test writes the file as write_out() would write it, reads with settings_dir in
// a process that never opened the Settings screen (nLanguage zeroed, same as
// startup) and checks the index AND what reaches langs.c, which is what the
// player consults (lang_subtitle/lang_audio).
#include "../src/settings.c"
#include <assert.h>
#include <unistd.h>

int main(void) {
  char dir[] = "/tmp/nuvio-aj-idioma-XXXXXX";
  char path_str[700];
  FILE *f;
  int en = -1, es = -1, i;
  assert(mkdtemp(dir));
  for (i = 0; i < lang_option_n(); i++) {
    if (!strcmp(lang_option_code(i), "en")) en = i;
    if (!strcmp(lang_option_code(i), "es")) es = i;
  }
  assert(en > 1 && es > 1);
  assert(nLanguage == 0);   // the startup state: the screen never opened

  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dir);
  f = fopen(path_str, "w");
  assert(f);
  fprintf(f, "idioma 0\nlegendaIdioma %d\naudioIdioma %d\nlegendaFavoritos 1\n", en, es);
  fclose(f);

  settings_dir(dir);
  assert(value[AJ_SUB_LANGUAGE] == en);
  assert(value[AJ_AUD_LANGUAGE] == es);
  assert(!strcmp(lang_subtitle(), "en"));
  assert(!strcmp(lang_audio(), "es"));
  assert(lang_favorites_mask() == 1);
  assert(lang_subtitle_visible("pt-BR") && !lang_subtitle_visible("pt-PT"));

  // The account with another language does not undo this TV's choice (langs.c: the
  // local one wins). It is the blob of the "[settings] account languages: subtitle=\"" line in the report.
  settings_apply_blob("{\"features\":{\"player_settings\":{"
    "\"subtitle_preferred_language\":{\"type\":\"string\",\"value\":\"pt-br\"},"
    "\"preferred_audio_language\":{\"type\":\"string\",\"value\":\"\"}}}}");
  assert(value[AJ_SUB_LANGUAGE] == en);
  assert(value[AJ_AUD_LANGUAGE] == es);
  assert(!strcmp(lang_subtitle(), "en"));
  assert(!strcmp(lang_audio(), "es"));

  // OPENING THE SETTINGS SCREEN does not zero the choice (#129, the field cause):
  // checkDefaults compared the language against the table's n=2 and reset everything
  // to "Da conta" — "padrao fora da lista em 4 (\"Idioma do áudio\")".
  settings_start();
  assert(value[AJ_SUB_LANGUAGE] == en);

  // The favorites modal accumulates choices and only saves on finishing.
  favoritesIsOpen = 1;
  favoritesTemp = lang_favorites_mask();
  favoritesFocus = 2; // English, after Brazilian Portuguese
  eventFavorites(SDLK_RETURN);
  assert(lang_favorites_mask() == 1);
  favoritesFocus = lang_favorite_n() + 1;
  eventFavorites(SDLK_RETURN);
  assert(!favoritesIsOpen && lang_favorites_mask() == 3);
  assert(lang_subtitle_visible("eng") && !lang_subtitle_visible("pt-PT"));
  assert(value[AJ_AUD_LANGUAGE] == es);
  settings_start();
  assert(value[AJ_SUB_LANGUAGE] == en);

  // What stayed on disk is still the choice, for the next startup.
  { char line[96]; int foundSub = 0, foundFav = 0;
    f = fopen(path_str, "r");
    assert(f);
    while (fgets(line, sizeof line, f)) {
      int v;
      assert(strncmp(line, "idioma ", 7));   // the app's own language, until 2.27.4: ignored and gone
      if (sscanf(line, "legendaIdioma %d", &v) == 1) { assert(v == en); foundSub = 1; }
      if (sscanf(line, "legendaFavoritos %d", &v) == 1) { assert(v == 3); foundFav = 1; }
    }
    fclose(f);
    assert(foundSub && foundFav); }

  unlink(path_str);
  { char tmp[700]; snprintf(tmp, sizeof tmp, "%s/ajustes.tmp", dir); unlink(tmp); }
  rmdir(dir);
  puts("ajustes_idioma_disco: ok");
  return 0;
}
