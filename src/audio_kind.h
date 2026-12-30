// WHAT AN AUDIO TRACK IS, in the words of the controls: "Atmos 5.1", "DTS-HD 7.1".
//
// Until 2.13 every track was called Atmos: the TV writes "immersive":"none" next to each
// one, and any text there counted. Roro saw "English · Atmos 5.1" on a film and asked how
// to know that it is true (2026-12-26). Now the word stands only where the TV says ATMOS of
// the track that is playing, which it does in an event of its own (audioInfo).
//
// The names come from the TV ("dts", "ac3", "flac", and "dts_hd_ma" once it plays) and,
// better, from the file (Matroska's "A_EAC3").
#ifndef NV_AUDIO_KIND_H
#define NV_AUDIO_KIND_H
#include <stddef.h>

enum { AK_UNKNOWN, AK_AAC, AK_MP3, AK_OPUS, AK_PCM, AK_FLAC, AK_DTS, AK_DTSHD, AK_AC3, AK_EAC3, AK_AC4, AK_TRUEHD };
int  audio_kind(const char *codec);
// Can the TV's name and the file's name be about the same track?
int  audio_kind_same(const char *a, const char *b);
// "Dolby Digital 5.1", "Atmos 5.1", "TrueHD Atmos 7.1", "5.1" when the codec has no name, "" when nothing is known.
void audio_kind_text(const char *codec, int channels, int atmos, char *dst, size_t size);
#endif
