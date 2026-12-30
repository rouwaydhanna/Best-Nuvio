// #92: matching TV subtitle <-> TrackEntry in an MKV with several subtitles, and
// codec probe and ordinals by the right track. The MKV comes from tests/mkv_subtitles.sh:
//   TrackNumber 1 video, 2 audio, 3 ASS "Faixa A" (eng), 4 SRT "Faixa B" (por),
//   5 ASS "Faixa C" (spa).
// LG lists these subtitles with trackNum 0, 1, 2 (MEASURED on the C9 with an Erai-raws
// de 8 legendas: 0..7 contra TrackNumber 3..10).
#include "../src/mkv.h"
#include "../src/video.h"
#include "../src/net.h"
#include "../src/data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures;
static void ok(int c, const char *o) {
  printf("  %-60s %s\n", o, c ? "ok" : "FALHOU");
  if (!c) failures++;
}
int main(int argc, char **argv) {
  MkvTrack fx[MKV_MAX_TRACKS];
  int n, idx[8], mode;
  if (argc < 2) { fprintf(stderr, "uso: %s url\n", argv[0]); return 2; }
  data_start(NULL);

  printf("[1] cabecalho do MKV de varias legendas\n");
  n = mkv_tracks(argv[1], fx, MKV_MAX_TRACKS);
  ok(n == 5, "5 TrackEntry (video, audio, 3 legendas)");
  ok(n == 5 && fx[2].number == 3 && fx[3].number == 4 && fx[4].number == 5,
     "subtitles with TrackNumber 3, 4, 5");
  ok(n == 5 && !strcmp(fx[2].codec, "S_TEXT/ASS") && !strcmp(fx[3].codec, "S_TEXT/UTF8") &&
     !strcmp(fx[4].codec, "S_TEXT/ASS"), "codecs ASS, SRT, ASS");

  // Three subtitle tracks by hand: forced, without the Language element (which in
  // Matroska means English) and with "und" written in it.
  { static const unsigned char seg[] = {
      0x1A,0x45,0xDF,0xA3, 0x80,
      0x18,0x53,0x80,0x67, 0xBF,
      0x16,0x54,0xAE,0x6B, 0xBA,
      0xAE,0x91, 0xD7,0x81,1, 0x83,0x81,17, 0x55,0xAA,0x81,1, 0x22,0xB5,0x9C,0x83,'c','z','e',
      0xAE,0x86, 0xD7,0x81,2, 0x83,0x81,17,
      0xAE,0x9D, 0xD7,0x81,3, 0x83,0x81,17, 0x55,0xAA,0x81,0, 0x22,0xB5,0x9C,0x83,'u','n','d',
                 0x53,0x6E,0x89,'S','u','b','t','i','t','l','e','s' };
    MkvTrack t[4]; int nc = 0;
    int k = mkv_tracks_of_span(seg, (long)sizeof seg, t, 4, NULL, 0, &nc);
    ok(k == 3 && t[0].forced && !t[1].forced && !t[2].forced, "FlagForced of each track");
    ok(k == 3 && !strcmp(t[0].lang, "cze") && !strcmp(t[1].lang, "eng") && !strcmp(t[2].lang, "und"),
       "no Language element is English, \"und\" stays unknown"); }

  printf("\n[2] LG trackNum (ordinal) -> TrackEntry\n");
  { int tv[3] = { 0, 1, 2 };
    mode = mkv_match_subtitles(fx, n, tv, 3, idx);
    ok(mode == MKV_MATCH_ORDINAL, "trackNum 0,1,2 casa por ORDINAL");
    ok(idx[0] == 2 && idx[1] == 3 && idx[2] == 4, "0->TrackNumber 3, 1->4, 2->5");
    ok(!strcmp(fx[idx[0]].codec, "S_TEXT/ASS") && !strcmp(fx[idx[1]].codec, "S_TEXT/UTF8"),
       "the FIRST subtitle gets the ASS badge (it was the one left without, the English of #92)"); }
  { int tv[3] = { 2, 0, 1 };     // the TV lists out of order: the ordinal counts, the position doesn't
    mode = mkv_match_subtitles(fx, n, tv, 3, idx);
    ok(mode == MKV_MATCH_ORDINAL && idx[0] == 4 && idx[1] == 2 && idx[2] == 3,
       "out-of-order list matches by value, not by position"); }
  { int tv[3] = { 3, 4, 5 };     // leitura antiga, se alguma TV entregar TrackNumber
    mode = mkv_match_subtitles(fx, n, tv, 3, idx);
    ok(mode == MKV_MATCH_NUMBER && idx[0] == 2 && idx[2] == 4, "TrackNumber 3,4,5 still matches");
  }
  { int tv[2] = { 0, 1 };        // the TV hid a track: ordinal isn't reliable
    mode = mkv_match_subtitles(fx, n, tv, 2, idx);
    ok(mode == MKV_MATCH_NOTHING && idx[0] == -1 && idx[1] == -1, "different count: matches nothing");
  }
  { int tv[3] = { 0, 0, 1 };
    ok(mkv_match_subtitles(fx, n, tv, 3, idx) == MKV_MATCH_NOTHING, "repeated ordinal: matches nothing"); }
  { int tv[3] = { 1, 2, 3 };     // neither ordinal (3 out) nor TrackNumber (1, 2 aren't subtitles)
    ok(mkv_match_subtitles(fx, n, tv, 3, idx) == MKV_MATCH_NOTHING,
       "trackNum that would fall on video/audio doesn't match"); }

  printf("\n[2b] the TV's audio list -> TrackEntry\n");
  { MkvTrack f[6] = {{0}};
    const char *none[3] = { "", "", "" };
    int at[3];
    f[0].kind = 1; f[1].kind = 2; f[2].kind = 2; f[3].kind = 17; f[4].kind = 2;
    ok(mkv_match_audio(f, 5, none, none, 3, at) && at[0] == 1 && at[1] == 2 && at[2] == 4, "in the file's order");
    ok(!mkv_match_audio(f, 5, none, none, 2, at), "another number of tracks: matches nothing"); }
  // Roro's C4, 2026-12-26: TrueHD first in the file, and the TV starts its list behind it.
  { static MkvTrack f[5] = { { .kind = 1 }, { .kind = 2, .codec = "A_TRUEHD", .lang = "en", .name_str = "TrueHD 7.1 Atmos" },
      { .kind = 2, .codec = "A_DTS", .lang = "en", .name_str = "DTS-HD MA 7.1" }, { .kind = 2, .codec = "A_AC3", .lang = "en" },
      { .kind = 2, .codec = "A_AC3", .lang = "fr" } };
    const char *codec[4] = { "dts", "ac3", "ac3", "" }, *lang[4] = { "en", "en", "fr", "" };
    int at[4];
    ok(mkv_match_audio(f, 5, codec, lang, 3, at) && at[0] == 2 && at[1] == 3 && at[2] == 4, "without the TrueHD one the TV left out");
    codec[0] = "truehd"; codec[1] = "dts"; lang[2] = "en"; lang[3] = "fr"; codec[3] = "ac3";
    ok(mkv_match_audio(f, 5, codec, lang, 4, at) && at[0] == 1 && at[3] == 4, "a TV that lists it as well"); }
  // The other film there: the file says fr, en, it and the TV it, fr, en.
  { static MkvTrack f[4] = { { .kind = 1 }, { .kind = 2, .codec = "A_AC3", .lang = "fr" }, { .kind = 2, .codec = "A_FLAC", .lang = "en" },
      { .kind = 2, .codec = "A_FLAC", .lang = "it" } };
    const char *codec[3] = { "flac", "ac3", "flac" }, *lang[3] = { "it", "fr", "en" };
    int at[3];
    ok(mkv_match_audio(f, 4, codec, lang, 3, at) && at[0] == 3 && at[1] == 1 && at[2] == 2, "in another order: by codec and language");
    lang[2] = "de";
    ok(!mkv_match_audio(f, 4, codec, lang, 3, at), "a language the file doesn't have: matches nothing"); }
  ok(mkv_name_aside("Commentary with the director") && mkv_name_aside("Audio Description") && !mkv_name_aside("DTS-HD MA 7.1") && !mkv_name_aside(""), "somebody talking about the film");
  ok(mkv_name_original("Original") && mkv_name_original("ENG (original), DDP 5.1") && mkv_name_original("\xd0\x9e\xd1\x80\xd0\xb8\xd0\xb3\xd0\xb8\xd0\xbd\xd0\xb0\xd0\xbb") &&
     mkv_name_original("\xd0\x9e\xd0\xa0\xd0\x98\xd0\x93\xd0\x98\xd0\x9d\xd0\x90\xd0\x9b"), "a track called original, in Latin or Cyrillic");
  ok(!mkv_name_original("Dub, Movie Dubbing") && !mkv_name_original("") && !mkv_name_original("Aboriginal"), "and one that isn't");

  printf("\n[3] release with 43 subtitles: switch to the app overlay\n");
  {
    MkvTrack many[45] = {{0}};
    int tv[43], pairs[43], complete=1;
    many[0].kind=1;many[0].number=1;
    many[1].kind=2;many[1].number=2;
    for(int i=0;i<43;i++) {
      many[i+2].kind=17;many[i+2].number=i+3;
      snprintf(many[i+2].codec,sizeof many[i+2].codec,"S_TEXT/UTF8");
      tv[i]=i;
    }
    ok(NV_TRACK_MAX>=43,"painel comporta todas as 43 legendas");
    ok(MKV_MAX_TRACKS>NV_TRACK_MAX,"header reserves room for video and audio");
    ok(mkv_match_subtitles(many,45,tv,32,pairs)==MKV_MATCH_NOTHING,
       "old cut at 32 blocked all ordinals");
    mode=mkv_match_subtitles(many,45,tv,43,pairs);
    for(int i=0;i<43;i++)if(pairs[i]!=i+2)complete=0;
    ok(mode==MKV_MATCH_ORDINAL&&complete,"43 legendas recebem o codec e o ordinal corretos");
  }

  printf("\n%s (%d failure%s)\n", failures ? "FALHOU" : "tudo ok", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
