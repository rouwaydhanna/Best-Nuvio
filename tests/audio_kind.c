// What an audio track is called (src/audio_kind.c): codecs as LG's C4 and Matroska write them.
#include "../src/audio_kind.h"
#include <stdio.h>
#include <string.h>

static int failures;
static void is(const char *codec, int channels, int atmos, const char *want) {
  char got[32];
  audio_kind_text(codec, channels, atmos, got, sizeof got);
  printf("  %-12s %d %d  %-20s %s\n", codec, channels, atmos, got, strcmp(got, want) ? "FAILED" : "ok");
  if (strcmp(got, want)) { failures++; printf("    wanted '%s'\n", want); }
}
static void same(const char *a, const char *b, int want) {
  int got = audio_kind_same(a, b);
  printf("  %-12s %-12s %d %s\n", a, b, got, got == want ? "ok" : "FAILED");
  failures += got != want;
}
int main(void) {
  is("dts", 6, 0, "DTS 5.1"); is("dts_hd_ma", 6, 0, "DTS-HD 5.1"); is("ac3", 6, 0, "Dolby Digital 5.1");
  is("A_EAC3", 6, 0, "Dolby Digital+ 5.1"); is("A_EAC3", 6, 1, "Atmos 5.1"); is("eac3", 2, 0, "Dolby Digital+ 2.0");
  is("flac", 8, 0, "FLAC 7.1"); is("aac", 2, 0, "AAC 2.0"); is("", 6, 0, "5.1"); is("", 0, 0, ""); is("weird", 0, 0, "");
  is("A_TRUEHD", 8, 0, "TrueHD 7.1"); is("truehd", 8, 1, "TrueHD Atmos 7.1");
  same("dts", "A_DTS", 1); same("dts_hd_ma", "A_DTS", 1); same("ac3", "A_EAC3", 1); same("ac3", "A_DTS", 0); same("", "A_DTS", 1);
  same("flac", "A_AC3", 0);
  printf(failures ? "%d FAILED\n" : "audio_kind: ok\n", failures);
  return failures != 0;
}
