// Exercises the sheet's real grouping, without opening a window or using the network.
#include "../src/tracks.c"
#include <assert.h>

static Subtitle external[5];
static int nExternal = 5, filter = 1;
static Stream source2;

const char *i18n(const char *s) { return s; }
int video_n_subtitle(void) { return 2; }
int video_subtitle_current(void) { return -1; }
int subtitle_engine_selected(void) { return -1; }
unsigned addons_subtitles_version(void) {return 1;}
int addons_n_subtitles(void) { return nExternal; }
const Subtitle *addons_subtitle(int i) { return i >= 0 && i < nExternal ? &external[i] : NULL; }
int stream_current(void) { return 0; }
const Stream *stream_item(int i) { return i == 0 ? &source2 : NULL; }
double video_fps_current(void) { return 23.976; }
const char *lang_subtitle(void) { return "pt-br"; }
const char *lang_subtitle2(void) { return "en"; }
const char *lang_group_code(const char *c) {
  if (!strcasecmp(c, "pob") || !strcasecmp(c, "pt-br")) return "pt-br";
  if (!strcasecmp(c, "eng") || !strcasecmp(c, "en")) return "en";
  return c;
}
const char *lang_name(const char *c) { return c; }
int lang_match(const char *c, const char *p) {
  return !strcasecmp(lang_group_code(c), lang_group_code(p));
}
int lang_subtitle_visible(const char *c) { return !filter || strcasecmp(c, "fr") != 0; }

int main(void) {
  const char *langs[] = { "fr", "eng", "pob", "und", "en" };
  for (int i = 0; i < nExternal; i++)
    snprintf(external[i].lang, sizeof external[i].lang, "%s", langs[i]);
  snprintf(external[1].id,sizeof external[1].id,"%s","translate_12852296_to_eng");
  snprintf(external[4].id,sizeof external[4].id,"%s","12853151");
  buildGroups();
  assert(trackDaOption(3,0)==6 && trackDaOption(3,1)==3); // Enhanced sorts subtitle IDs
  assert(nGroups == 5);
  assert(!strcmp(groups[0].name_str, "None"));
  assert(!strcmp(groups[1].name_str, "Embedded") && groups[1].total == 2);
  assert(!strcmp(groups[2].code, "pt-br") && trackDaOption(2, 0) == 4);
  assert(!strcmp(groups[3].code, "en") && groups[3].total == 2);
  assert(trackDaOption(1, 0) == 0 && trackDaOption(1, 1) == 1);
  assert(groupDaTrack(0) == 1 && groupDaTrack(2) == 0);
  snprintf(source2.file, sizeof source2.file,
           "The.Example.S01E03.1080p.WEB-DL.x265.mkv");
  snprintf(external[1].file, sizeof external[1].file,
           "The.Example.S01E03.1080p.WEB-DL.x265.eng.srt");
  snprintf(external[2].file, sizeof external[2].file,
           "The.Example.S01E03.1080p.WEB-DL.x265.pt-BR.srt");
  snprintf(external[4].file, sizeof external[4].file,
           "The.Example.S01E03.1080p.WEB-DL.x265.en.srt");
  external[4].fps = 23.976;
  assert(bestSubtitleGroup(2) == 4); // portuguese: one matching subtitle
  assert(bestSubtitleGroup(3) == 6); // ingles: FPS confirmado desempata
  assert(bestSubtitleGroup(1) == -1); // embedded tracks get no badge
  // An active external subtitle stays visible even outside the filter.
  subExternal = 2; // primeira externa: frances
  buildGroups();
  assert(nGroups == 6 && !strcmp(groups[4].code, "fr"));
  assert(groupDaTrack(subExternal) == 4 && trackDaOption(4, 0) == 2);
  focusLang = 3;
  filter = 0;
  buildGroups();
  assert(!strcmp(groups[focusLang].code, "en"));
  assert(!strcmp(groups[nGroups-1].code, "und"));
  puts("faixas_grupos: ok");
  return 0;
}
