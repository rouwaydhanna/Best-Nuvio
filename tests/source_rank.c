// THE BEST SOURCE, from names as Torrentio writes them (src/source_rank.c). Roro,
// 2026-12-25: first that it works, then the audio wanted, then the best picture and
// sound; few seeders are a warning, many are no reason.
#include "../src/lang.h"
#include "../src/source_rank.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define MAX 12
static Stream list[MAX];
static int n;
static SourceWish w;

static void film(int minutes) { n = 0; memset(&w, 0, sizeof w); w.minutes = minutes; snprintf(w.audio, sizeof w.audio, "en"); snprintf(w.original, sizeof w.original, "en"); }
static void episode(int minutes) { film(minutes); w.series = 1; }
static void add(const char *file, double gb, int seeders, const char *more) {
  static char json[4096];
  Stream *v = NULL;
  int off = !strncmp(more, "download", 8);
  if (off) more += 8;
  snprintf(json, sizeof json, "{\"streams\":[{\"name\":\"[TB%s] Torrentio\\n%s\",\"title\":\"%s\\n\xf0\x9f\x91\xa4 %d \xf0\x9f\x92\xbe %.2f GB \xe2\x9a\x99\xef\xb8\x8f 1337x\\n%s\",\"url\":\"https://x/%d%s\",\"behaviorHints\":{\"filename\":\"%s\"}}]}",
           off ? " download" : "+", strstr(file, "2160") ? "4k" : strstr(file, "720p") ? "720p" : "1080p", file, seeders, gb, more, n, strstr(file, ".mp4") ? ".mp4" : ".mkv", file);
  if (n < MAX && stream_extract(json, "Torrentio TB", &v) == 1) list[n++] = v[0]; else failures++;
  free(v);
}
static int best(void) {
  int b = -1;
  for (int i = 0; i < n; i++) if (b < 0 || source_rank(&list[i], &w) > source_rank(&list[b], &w)) b = i;
  return b;
}
static void wins(int want, const char *why, const char *what) {
  char got[200];
  int b = best(), ok;
  source_why(list, n, b, NULL, &w, got, sizeof got);
  ok = b == want && (!why || !strcmp(why, got));
  printf("  %-66s %s\n", what, ok ? "ok" : "FAILED");
  if (!ok) {
    failures++;
    printf("    got %d '%s', wanted %d '%s'\n", b, got, want, why ? why : "(any)");
    for (int i = 0; i < n; i++) printf("      %d: %ld against=%d %s\n", i, source_rank(&list[i], &w), source_against(&list[i], &w), list[i].file);
  }
}
static void held(int i, const char *want, const char *what) {
  char got[200];
  int ok;
  source_drawback(&list[i], &w, got, sizeof got);
  ok = !strcmp(got, want);
  printf("  %-66s %s\n", what, ok ? "ok" : "FAILED");
  if (!ok) { failures++; printf("    got '%s', wanted '%s'\n", got, want); }
}
#define GB "\xf0\x9f\x87\xac\xf0\x9f\x87\xa7"
#define IT "\xf0\x9f\x87\xae\xf0\x9f\x87\xb9"
#define FR "\xf0\x9f\x87\xab\xf0\x9f\x87\xb7"
#define MB / 1024.0

static MkvTrack track(int kind, const char *codec, const char *lang, const char *name) {
  MkvTrack t;
  memset(&t, 0, sizeof t);
  t.kind = kind;
  snprintf(t.codec, sizeof t.codec, "%s", codec); snprintf(t.lang, sizeof t.lang, "%s", lang); snprintf(t.name_str, sizeof t.name_str, "%s", name);
  return t;
}
static void sound(int want, const char *audio, const MkvTrack *t, int m, const char *what) {
  int got = source_has_sound(t, m, audio, w.truehd);
  printf("  %-66s %s\n", what, got == want ? "ok" : "FAILED");
  if (got != want) { failures++; printf("    got %d, wanted %d\n", got, want); }
}

static void says(const char *what, const char *got, const char *want) {
  if (strcmp(got, want)) { failures++; printf("%s: got '%s', wanted '%s'\n", what, got, want); }
}

int main(void) {
  // The tracks of the two files the C4 has played, and what could go wrong.
  MkvTrack t[4] = { track(1, "V_MPEGH/ISO/HEVC", "en", ""), track(2, "A_TRUEHD", "en", "TrueHD 7.1 Atmos"),
                    track(2, "A_DTS", "en", "DTS-HD MA 7.1"), track(2, "A_AC3", "fr", "") };
  sound(1, "en", t, 4, "TrueHD first and DTS-HD behind it: there is sound");
  sound(0, "en", t, 2, "TrueHD alone: none");
  sound(-1, "en", t, 1, "no audio track read: not known");
  t[2] = track(2, "A_AC3", "en", "Commentary by the director");
  sound(0, "en", t, 4, "TrueHD, a commentary and a French dub: not the film's sound");
  sound(1, "", t, 4, "the dub will do when any language does");
  sound(1, "fr", t, 4, "and when French is wanted");
  t[2] = track(2, "A_AC3", "und", "");
  sound(1, "en", t, 4, "a track without a language may be the one");

  // Roro's photo: an episode, 1080p only.
  episode(24);
  add("Show.S01E02.1080p.WEB-DL.6CH.x265.HEVC-PSA.mkv", 627 MB, 176, "");
  add("Show.S01E02.1080p.AMZN.WEB-DL.DD5.1.H.264-NTb.mkv", 855 MB, 226, "");
  add("Show.S01E02.1080p.WEB-DL.5.1.HEVC-X.mkv", 513 MB, 38, "");
  add("Show.S01E02.1080p.BluRay.5.1.x265.HEVC-Y.mkv", 305 MB, 14, "");
  wins(1, "Best picture and sound: WEB-DL, 4.9 Mbps, Dolby Digital 5.1", "the photo: the untouched web file with Dolby Digital");

  // Dune: Part Two on Roro's C4 (2026-12-26). The disc copy begins with TrueHD, which this
  // TV leaves out, and played its Dolby Atmos 5.1 track.
  film(166);
  add("Dune.Part.Two.2024.2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-FLUX.mkv", 29.3, 900, "");
  add("Dune.Part.Two.2024.UHD.BluRay.2160p.TrueHD.Atmos.7.1.DV.HEVC.HYBRID.REMUX-FraMeSToR.mkv", 64.3, 694, "");
  add("Dune.Part.Two.2024.2160p.BluRay.x265.10bit.HDR.DDP5.1-GRP.mkv", 18, 2400, "");
  wins(1, "Best picture: Blu-ray remux, 55 Mbps", "Dune: the disc copy wins although its name says TrueHD");
  held(1, "", "and nothing is said against it");
  list[1].mute = SOURCE_MUTE;
  wins(0, "Best picture that has sound here: WEB-DL, 25 Mbps, Dolby Atmos 5.1", "looked at, and TrueHD is all it has: the next best one");
  held(1, "No sound here: this TV can't play the only audio it has", "and it says why");
  list[1].mute = SOURCE_HEARD;
  wins(1, NULL, "looked at, and it has another track");
  // OUR OWN FILM PLAYER ON (2026-12-30): the C4 shows Dolby Vision out of an MKV and the
  // soundbar gets the TrueHD. An MP4 had 82 points for being the only one that could.
  w.vision = w.truehd = 1;
  wins(1, "Best picture and sound: Dolby Vision, Blu-ray remux, 55 Mbps, TrueHD Atmos 7.1", "with our own player it is Dolby Vision and TrueHD");
  list[1].mute = 0;
  sound(1, "en", t, 2, "and TrueHD alone is sound");
  for (int own = 0; own < 2; own++) {
    film(130);
    w.vision = w.truehd = own;
    add("Film.2024.2160p.UHD.BluRay.REMUX.DV.HDR10.HEVC.DDP7.1.Atmos-GRP.mp4", 50, 300, "");
    add("Film.2024.2160p.UHD.BluRay.REMUX.DV.HDR.HEVC.TrueHD.Atmos.7.1-GRP.mkv", 50, 120, "");
    add("Film.2024.2160p.WEB-DL.DDP5.1.Atmos.DV.H.265-GRP.mkv", 48, 900, "");
    wins(own, own ? "Best picture and sound: Dolby Vision, Blu-ray remux, 55 Mbps, TrueHD Atmos 7.1"
                  : "Best picture and sound: Dolby Vision, Blu-ray remux, 55 Mbps, Dolby Atmos 7.1",
         own ? "the disc in an MKV, before the same disc in an MP4" : "with LG's player the MP4");
    held(2, "May turn green and purple: Dolby Vision without HDR10 behind it", "Dolby Vision alone in an MKV: careful either way");
  }
  w.truehd = 0;
  wins(0, NULL, "a soundbar that doesn't take TrueHD: the better sound of the two that is heard");
  // Groundhog Day there: the big ones stopped every ten seconds, and with the running time
  // missing nothing was too heavy.
  for (int known = 1; known >= 0; known--) {
    film(known ? 101 : 0);
    add("Groundhog.Day.1993.2160p.UHD.BluRay.REMUX.HDR.HEVC.TrueHD.Atmos.7.1-GRP.mkv", 72.4, 300, "");
    add("Groundhog.Day.1993.UHD.BluRay.2160p.DV.HDR.x265.FLAC.7.1.Ita.Eng.Fre-NAHOM.mkv", 59.1, 90, GB);
    add("Groundhog.Day.1993.2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-GRP.mkv", 19.4, 200, "");
    add("Groundhog.Day.1993.2160p.BluRay.x265.HDR.TrueHD.Atmos.7.1-GRP.mkv", 31, 200, "");
    wins(3, NULL, known ? "Groundhog Day: the best one that doesn't stall" : "the same without a running time");
  }
  held(2, "", "a file of the usual size isn't too heavy without one");
  film(0);
  add("Dune.Part.Two.2024.UHD.BluRay.2160p.TrueHD.Atmos.7.1.DV.HEVC.HYBRID.REMUX-FraMeSToR.mkv", 50, 694, "");
  held(0, "", "nor is a long film's, by a guess that is a bit over");

  // Works first.
  film(120);
  add("Film.2024.2160p.UHD.BluRay.REMUX.HDR.TrueHD.7.1.Atmos.HEVC-FraMeSToR.mkv", 52, 300, "");
  add("Film.2024.2160p.WEB-DL.DDP5.1.Atmos.HDR.H.265-FLUX.mkv", 22, 60, "");
  add("Film.2024.2160p.WEBRip.DDP5.1.HDR.x265-A.mkv", 9, 1500, "");
  wins(1, "Best picture that won't stall: WEB-DL, 26 Mbps, Dolby Atmos 5.1", "62 Mbps is more than LG says the TV takes, and 1500 seeders don't matter");
  held(0, "May stall: 62 Mbps, and 60 is the most that plays well here", "and it says so");
  held(2, "", "nothing against the small one");
  add("Film.2024.2160p.UHD.BluRay.REMUX.HDR.TrueHD.7.1.Atmos.DD5.1.HEVC-B.mkv", 48, 40, "");
  wins(3, "Best picture that won't stall: Blu-ray remux, 57 Mbps", "a disc copy the TV can carry");
  add("Film.2024.2160p.UHD.BluRay.REMUX.HDR.DTS-HD.MA.5.1.HEVC-C.mkv", 48, 40, "");
  wins(3, NULL, "and it stays ahead of the same with DTS-HD");
  w.provenKbps = 65000;
  wins(0, NULL, "65 Mbps played through here: 62 is fine");
  w.speedKbps = 40000;
  wins(1, NULL, "a measured connection of 40 Mbps rules the disc copies out");
  held(4, "May stall: 57 Mbps, and 40 is the most that plays well here", "with its number");

  film(120);
  add("Film.2024.2160p.WEB-DL.DDP5.1.Atmos.HDR.H.265-FLUX.mkv", 22, 60, "download");
  add("Film.2024.1080p.WEB-DL.DDP5.1.H.264-FLUX.mkv", 6, 60, "");
  wins(1, "The only one ready to play", "ready now before 4K that has to be downloaded");
  held(0, "Has to be downloaded first", "the other one says it");

  film(100);
  add("Film.2024.1080p.BluRay.x264.10bit.Hi10P.AAC5.1-A.mkv", 9, 60, "");
  add("Film.2024.1080p.3D.HSBS.BluRay.x264.DTS-B.mkv", 12, 60, "");
  add("Film.2024.1080p.HDCAM.x264-C.mkv", 12, 60, "");
  add("Film.2024.720p.WEB-DL.AAC2.0.H.264-D.mkv", 1.4, 60, "");
  wins(3, "The only one with nothing against it", "files a TV can't show lose even to 720p");
  held(2, "Recorded in a cinema", "a cinema recording");
  held(0, "This TV can't play this kind of file", "10-bit H.264");

  // Few seeders are a warning, many no reason.
  film(120);
  add("Film.2024.1080p.WEB-DL.DDP5.1.H.264-A.mkv", 7, 900, "");
  add("Film.2024.1080p.BluRay.DD5.1.x264-B.mkv", 14, 12, "");
  add("Film.2024.1080p.BluRay.REMUX.DTS-HD.MA.5.1.AVC-C.mkv", 28, 3, "");
  wins(1, NULL, "better quality with 12 seeders over 900; not with 3");
  held(2, "Very few seeders", "three seeders");
  film(120);
  add("Film.2024.1080p.WEB-DL.DDP5.1.H.264-A.mkv", 7.1, 12, "");
  add("Film.2024.1080p.WEB-DL.DDP5.1.H.264-B.mkv", 7.0, 800, "");
  wins(1, "Close to the best picture, most seeders", "near equals: the one most people chose");
  film(120);
  add("Film.2024.1080p.WEB-DL.DDP5.1.H.264-A.mkv", 7, 50, "");
  add("Film.2024.1080p.WEB-DL.DDP5.1.H.264-A.mkv", 7, 50, "");
  wins(0, NULL, "a tie stays with the add-on's own first");

  // The language.
  film(120);
  add("Film.2024.iTALiAN.2160p.WEB-DL.DDP5.1.HDR.H.265-A.mkv", 25, 500, IT);
  add("Film.2024.ITA.ENG.1080p.WEB-DL.DDP5.1.H.264-B.mkv", 6, 40, IT);
  add("Film.2024.1080p.WEB-DL.AAC2.0.H.264-C.mkv", 5, 40, "");
  wins(1, "Best picture in your language: WEB-DL, 7.2 Mbps, Dolby Digital+ 5.1", "an Italian 4K loses; ITA.ENG has English even with one flag");
  held(0, "No English audio, going by its name", "the Italian one says so");
  film(24); snprintf(w.original, sizeof w.original, "ja"); snprintf(w.audio, sizeof w.audio, "ja");
  add("Anime.S01E01.1080p.WEB-DL.English.Dubbed.AAC2.0.H.264-A.mkv", 1.9, 90, GB);
  add("Anime.S01E01.1080p.WEB-DL.AAC2.0.H.264-B.mkv", 1.4, 90, "");
  wins(1, NULL, "original audio: the dub loses to the one that says nothing");
  snprintf(w.audio, sizeof w.audio, "en");
  add("Anime.S01E01.1080p.WEB-DL.Dual.Audio.AAC2.0.H.264-C.mkv", 1.2, 90, "");
  wins(0, NULL, "English wanted: the dub wins");
  held(1, "Doesn't say it has English audio", "a dub has to be announced");
  held(2, "", "dual audio has it");
  film(120); w.audio[0] = 0;
  add("Film.2024.iTALiAN.2160p.WEB-DL.DDP5.1.HDR.H.265-A.mkv", 25, 500, IT);
  add("Film.2024.1080p.WEB-DL.DDP5.1.H.264-B.mkv", 6, 40, "");
  wins(0, NULL, "no language wanted: none is wrong");
  film(120); snprintf(w.original, sizeof w.original, "ko"); snprintf(w.audio, sizeof w.audio, "ko");
  add("Film.2024.1080p.HC.WEB-DL.AAC2.0.H.264-A.mkv", 6, 400, "");
  add("Film.2024.1080p.WEB-DL.AAC2.0.H.264-B.mkv", 4, 40, "");
  wins(1, "The only one with nothing against it", "subtitles burned into the picture");

  // Harry Potter, 2026-12-25: 46 real sources, these five decide. The copy with two dubs in
  // front of the original is larger for its sound and played in Russian.
#define CZ "\xf0\x9f\x87\xa8\xf0\x9f\x87\xbf"
#define RU "\xf0\x9f\x87\xb7\xf0\x9f\x87\xba"
#define UA "\xf0\x9f\x87\xba\xf0\x9f\x87\xa6"
#define JP "\xf0\x9f\x87\xaf\xf0\x9f\x87\xb5"
#define DE "\xf0\x9f\x87\xa9\xf0\x9f\x87\xaa"
  for (int known = 1; known >= 0; known--) {
    episode(61); w.own = 1;
    if (!known) w.audio[0] = w.original[0] = 0;
    add("Harry.Potter.and.the.Philosophers.Stone.2026.S01E01.2160p.AMZN.WEB-DL.DV.HDR.H.265-EniaHD.mkv", 9.38, 20, "Dub (Movie Dubbing) + Dub (Ukr) + Original " GB " / " RU " / " UA);
    add("Harry Potter S01E01 2160p AMZN WEB-DL DDP5 1 Atmos DV HDR H 265-FLUX.mkv", 6.73, 738, "");
    add("Harry.Potter.and.the.Philosophers.Stone.2026.S01E01.2160p.HMAX.WEB-DL.DV.HDR.H.265-EniaHD.mkv", 4.32, 22, "Dubbed");
    add("Harry Potter S01E01 4K 2160p WEB-DL DV HDR.mkv", 6.79, 16, GB " / " CZ);
    add("Harry.Potter.S01E01.1080p.WEB.H264-CAKES.mkv", 3.88, 5773, "");
    wins(1, NULL, known ? "a dub in front isn't a better picture" : "nor when nobody knows the title's language");
  }
  held(2, "", "nothing is said against a dub then: the language isn't known");
  snprintf(w.audio, sizeof w.audio, "en"); snprintf(w.original, sizeof w.original, "en");
  held(2, "No English audio, going by its name", "and it is once the language is");
  list[1] = list[0]; n = 1;
  add("Harry.Potter.S01E01.1080p.WEB.H264-CAKES.mkv", 3.88, 5773, "");
  wins(0, NULL, "but 4K with a dub stays before 1080p without: the player picks the track");
  // A long row of flags is about the subtitles.
  episode(61);
  add("Show.S01E01.2160p.WEB-DL.DDP5.1.HDR.H.265-A.mkv", 7, 100, GB RU UA JP DE FR IT CZ);
  add("Show.S01E01.2160p.WEB-DL.DDP5.1.HDR.H.265-B.mkv", 6.5, 100, "");
  wins(0, NULL, "eight flags are subtitles, not eight dubs");
  // A dub is what is wanted: nothing is taken off for it.
  episode(61); snprintf(w.audio, sizeof w.audio, "ru");
  add("Show.S01E01.2160p.WEB-DL.DDP5.1.HDR.H.265-A.mkv", 7, 100, "");
  add("Show.S01E01.2160p.WEB-DL.DDP5.1.HDR.H.265-B.mkv", 6, 100, "Dub " GB " / " RU);
  wins(1, NULL, "with Russian wanted the dub is the one");

  // The picture.
  film(120);
  add("Film.2024.2160p.WEB-DL.DDP5.1.SDR.H.265-A.mkv", 24, 90, "");
  add("Film.2024.2160p.WEB-DL.DDP5.1.DV.H.265-B.mkv", 24, 90, "");
  add("Film.2024.2160p.WEB-DL.DDP5.1.HDR10.H.265-C.mkv", 14, 90, "");
  wins(2, "Best picture in true colors: WEB-DL, 17 Mbps, Dolby Digital+ 5.1", "HDR before SDR, and before Dolby Vision alone in an MKV");
  held(1, "May turn green and purple: Dolby Vision without HDR10 behind it", "which says why");
  add("Film.2024.2160p.WEB-DL.DDP5.1.DV.HDR.H.265-D.mp4", 14, 20, "");
  wins(3, "Best picture in true colors: Dolby Vision, WEB-DL, 17 Mbps", "an MP4 really shows Dolby Vision on LG");
  add("Film.2024.2160p.UHD.BluRay.REMUX.HDR.DTS-HD.MA.5.1.HEVC-E.mkv", 48, 20, "");
  wins(4, "Best picture: Blu-ray remux, 57 Mbps", "but not over three times the data from the disc");
  film(120);
  add("Film.2024.2160p.ATVP.WEB-DL.DDP5.1.Atmos.DV.H.265-A.mkv", 26, 900, "");
  add("Film.2024.1080p.WEB-DL.DDP5.1.H.264-B.mkv", 6, 40, "");
  wins(1, "The only one sure to have the right colors", "right colors in 1080p before green and purple in 4K");
  add("Film.2024.2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-C.mkv", 24, 30, "");
  wins(2, "Best picture in true colors: WEB-DL, 29 Mbps, Dolby Atmos 5.1", "Dolby Vision with HDR10 behind it is fine");
  held(2, "", "nothing against it");
  add("Film.2024.2160p.UHD.BluRay.REMUX.DV.DTS-HD.MA.5.1.HEVC-D.mkv", 50, 30, "");
  held(3, "", "nor against a disc copy: that always has HDR10");
  add("Film.2024.2160p.WEB-DL.DDP5.1.DV.H.265-E.mp4", 20, 30, "");
  held(4, "", "nor against an MP4: there the TV shows Dolby Vision itself");
  film(120);
  add("Film.1999.2160p.AI.Upscaled.BluRay.AAC5.1.x265-A.mkv", 9, 300, "");
  add("Film.1999.1080p.BluRay.REMUX.DD5.1.AVC-B.mkv", 26, 30, "");
  wins(1, NULL, "1080p blown up to 4K is still 1080p");
  film(120);
  add("Film.2024.1080p.BluRay.DD5.1.x264-A.mkv", 10, 60, "");
  add("Film.2024.2160p.WEB-DL.DD5.1.HDR.H.265-B.mkv", 15, 60, "");
  wins(1, "The only one in 4K", "resolution first");
  w.maxHeight = 1080;
  add("Film.2024.720p.WEB-DL.DD5.1.H.264-C.mkv", 3, 60, "");
  wins(0, "Best picture within your maximum quality: Blu-ray, 12 Mbps, Dolby Digital 5.1", "Maximum quality 1080p");
  held(1, "Above your maximum quality", "the 4K one says so");

  // A size that belongs to the whole season says nothing.
  episode(45);
  add("Show.S01.1080p.WEB-DL.DDP5.1.H.264-A.mkv", 48, 60, "");
  add("Show.S01E01.1080p.WEB-DL.DDP5.1.H.264-B.mkv", 3.2, 60, "");
  wins(1, NULL, "a season's size isn't an episode's");
  episode(45);
  add("Show.S01E01.1080p.WEB-DL.DDP5.1.H.264-A.mkv", 3.2, 60, "");
  { char got[64];
    source_why(list, n, 0, NULL, &w, got, sizeof got);
    if (got[0]) { failures++; printf("one source alone explains itself: %s\n", got); } }

  // In plain words: what speaks for the best one, and what is different about the others.
  film(120);
  add("Film.2024.2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-A.mkv", 24, 300, "");
  add("Film.2024.2160p.BluRay.REMUX.HDR.TrueHD.7.1.Atmos.HEVC-B.mkv", 78, 60, "");
  add("Film.2024.1080p.WEB-DL.AAC2.0.H.264-C.mkv", 6, 60, "");
  { char tick[4][SOURCE_TICK], got[160];
    int k = source_ticks(list, n, 0, NULL, &w, tick, 4), warn;
    says("tick 1", tick[0], "Best picture that won't stall");
    says("tick 2", tick[1], "Dolby Atmos sound");
    says("last tick", tick[k - 1], "Easy for your connection");
    source_title(&list[0], &w, got, sizeof got); says("title", got, "4K HDR");
    warn = source_difference(&list[1], &list[0], &w, got, sizeof got);
    if (!warn || strncmp(got, "May stall", 9)) { failures++; printf("too heavy is a warning, got: %s\n", got); }
    warn = source_difference(&list[2], &list[0], &w, got, sizeof got);
    if (warn) { failures++; puts("1080p is no warning"); }
    says("1080p", got, "Less sharp, no HDR, no Atmos"); }

  if (failures) { printf("source_rank: %d failure(s)\n", failures); return 1; }
  puts("source_rank: all ok");
  return 0;
}
