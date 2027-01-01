// The words of the player's source cards, from what Torrentio and AIOStreams write
// (src/source_card.c). Run by tests/source_card.sh.
#include "../src/langs.h"
#include "../src/source_card.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void is(const char *got, const char *want, const char *what) {
  int ok = !strcmp(got, want);
  printf("  %-56s %s\n", what, ok ? "ok" : "FAILED");
  if (!ok) { printf("    got '%s', wanted '%s'\n", got, want); failures++; }
}
static SourceCard card(const char *name, const char *title, const char *file) {
  static char json[4096];
  Stream *v = NULL;
  SourceCard c;
  memset(&c, 0, sizeof c);
  snprintf(json, sizeof json, "{\"streams\":[{\"name\":\"%s\",\"title\":\"%s\",\"url\":\"https://x/y\",\"behaviorHints\":{\"filename\":\"%s\"}}]}", name, title, file);
  if (stream_extract(json, "Torrentio TB", &v) == 1) source_card(v, &c); else failures++;
  free(v);
  return c;
}
#define GB "\xf0\x9f\x87\xac\xf0\x9f\x87\xa7"
#define IT "\xf0\x9f\x87\xae\xf0\x9f\x87\xb9"
#define FR "\xf0\x9f\x87\xab\xf0\x9f\x87\xb7"
#define PEOPLE "\xf0\x9f\x91\xa4 "
#define DISK " \xf0\x9f\x92\xbe "

int main(void) {
  char g[24];
  SourceCard c = card("[TB+] Torrentio\\n4k DV | HDR", "Film.2024.2160p\\n" PEOPLE "152" DISK "18.4 GB\\n" GB " / " IT,
                      "Film.2024.2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-FLUX.mkv");
  is(c.size, "18.4 GB", "size");
  is(c.picture, "Dolby Vision, WEB-DL, FLUX", "light, where it is from, who made it");
  is(c.sound, "Dolby Atmos 5.1, English, Italian", "format, channels and the flags' languages");
  is(c.soundShort, "Dolby Atmos 5.1, English +1", "the same in less room");
  is(c.people, "152 seeders", "seeders");
  is(c.addon, "Torrentio TB", "the add-on");
  c = card("[TB+] Torrentio\\n4k", "x\\n" PEOPLE "1\\n" FR " / " GB " / " IT, "Film.2024.2160p.UHD.BluRay.REMUX.HDR10+.TrueHD.7.1-A.mkv");
  is(c.picture, "HDR10+, Blu-ray remux, A", "a remux");
  is(c.sound, "Dolby TrueHD 7.1, French +2", "three languages: the first and how many more");
  is(c.people, "1 seeder", "one seeder");
  lang_local_audio("en");
  c = card("[TB+] Torrentio\\n4k", "x\\n" FR " / " GB " / " IT, "Film.2024.2160p.mkv");
  is(c.sound, "English +2", "the language the person listens to stands first");
  lang_local_audio("");
  c = card("[TB download] Torrentio\\n4k", "x\\n" PEOPLE "640", "Film.2024.2160p.BluRay.DTS-HD.MA.5.1.x265-GRP.mkv");
  is(c.people, "Not cached yet, 640 seeders", "what has to be downloaded first says so, and who has it");
  is(c.seeds, "640 seeders", "the number alone, for the list");
  is(c.sound, "DTS-HD MA 5.1", "DTS");
  c = card("Torrentio", "x", "The.French.Dispatch.2021.1080p.WEB.h264.mkv");
  is(c.sound, "", "a word of the title is not a language");
  is(c.picture, "Web", "just 'web'");
  c = card("Torrentio", "x", "The.Italian.Job.1969.FRENCH.1080p.BluRay.x264-LOST.mkv");
  is(c.sound, "French", "a word after the year is");
  c = card("Torrentio", "x", "Show.S02E05.ITA.ENG.1080p.WEBRip.x265-MeM.mkv");
  is(c.sound, "English, Italian", "and behind the episode, abbreviated");
  c = card("Torrentio", "Film 2024 MULTi 1080p", "Film.2024.MULTi.1080p.WEB-DL-X.mkv");
  is(c.sound, "Several languages", "multi, without saying which");
  c = card("Addon", "Film", "");
  is(c.picture, "", "nothing known: nothing said");
  is(c.people, "", "no seeders named: not 0");
  is(c.seeds, "", "nor in the list");

  source_card_group("Spider-Man.mkv", g, sizeof g);                       is(g, "", "the dash of a title");
  source_card_group("Film.2024.1080p.WEB-DL.mkv", g, sizeof g);           is(g, "", "the dash of WEB-DL");
  source_card_group("Film.2024.1080p.DTS-HD.mkv", g, sizeof g);           is(g, "", "the dash of DTS-HD");
  source_card_group("Film.2024.1080p.WEB-DL.x264-NTb[TGx].mkv", g, sizeof g); is(g, "NTb", "behind it the tag of who shared it");
  source_card_group("Show - S01E02 - 1080p - The Name.mkv", g, sizeof g); is(g, "", "an episode's name");
  { char l[] = "HDR, WEB-DL, FLUX";
    if (!source_card_shorten(l) || strcmp(l, "HDR, WEB-DL")) failures++;
    source_card_shorten(l);
    if (source_card_shorten(l) || strcmp(l, "HDR")) failures++; }
  printf("%s\n", failures ? "FAILED" : "PASS");
  return failures != 0;
}
