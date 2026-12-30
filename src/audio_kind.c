// See audio_kind.h.
#include "audio_kind.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

int audio_kind(const char *codec) {
  // The longer names first: "eac3" has "ac3" in it, "dts_hd" has "dts".
  static const struct { const char *part; int kind; } K[] = {
    { "truehd", AK_TRUEHD }, { "mlp", AK_TRUEHD }, { "eac3", AK_EAC3 }, { "eac-3", AK_EAC3 }, { "e-ac", AK_EAC3 }, { "ec3", AK_EAC3 },
    { "ec-3", AK_EAC3 }, { "ac3+", AK_EAC3 }, { "ac3", AK_AC3 }, { "ac-3", AK_AC3 }, { "ac4", AK_AC4 }, { "ac-4", AK_AC4 },
    { "dts_hd", AK_DTSHD }, { "dts-hd", AK_DTSHD }, { "dtshd", AK_DTSHD }, { "dts/ma", AK_DTSHD }, { "dts", AK_DTS }, { "dca", AK_DTS },
    { "flac", AK_FLAC }, { "opus", AK_OPUS }, { "pcm", AK_PCM }, { "aac", AK_AAC }, { "mp4a", AK_AAC }, { "mp3", AK_MP3 }, { "mpeg", AK_MP3 } };
  char low[32];
  size_t k = 0;
  for (; codec && codec[k] && k + 1 < sizeof low; k++) low[k] = (char)tolower((unsigned char)codec[k]);
  low[k] = 0;
  for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) if (strstr(low, K[i].part)) return K[i].kind;
  return AK_UNKNOWN;
}

int audio_kind_same(const char *a, const char *b) {
  int x = audio_kind(a), y = audio_kind(b);
  if (x == AK_DTSHD) x = AK_DTS;      // the file says A_DTS of both
  if (y == AK_DTSHD) y = AK_DTS;
  if (x == AK_EAC3) x = AK_AC3;       // and a TV may say ac3 of both
  if (y == AK_EAC3) y = AK_AC3;
  return x == AK_UNKNOWN || y == AK_UNKNOWN || x == y;
}

void audio_kind_text(const char *codec, int channels, int atmos, char *dst, size_t size) {
  static const char *NAME[] = { "", "AAC", "MP3", "Opus", "PCM", "FLAC", "DTS", "DTS-HD", "Dolby Digital", "Dolby Digital+", "Dolby AC-4", "TrueHD" };
  const int kind = audio_kind(codec);
  // Atmos comes in two: in TrueHD from a Blu-ray, and in the smaller Dolby Digital+. Only the
  // first is said by name, since that is the one worth looking for.
  const char *name = !atmos ? NAME[kind] : kind == AK_TRUEHD ? "TrueHD Atmos" : "Atmos";
  const char *ch = channels == 8 ? "7.1" : channels == 6 ? "5.1" : channels == 2 ? "2.0" : channels == 1 ? "1.0" : "";
  snprintf(dst, size, "%s%s%s", name, name[0] && ch[0] ? " " : "", ch);
}
