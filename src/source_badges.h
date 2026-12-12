#ifndef NV_SOURCE_BADGES_H
#define NV_SOURCE_BADGES_H
// COLORED SOURCE BADGES for the Sources sheet (Roro's 1.5.43 feedback: "the
// metadata is all white text, a bit bland").
//
// Each fact about a source becomes a filled pill whose COLOR says its family,
// the way Plex/Infuse/Kodi skins and the Stremio formatters do it:
//   resolution  4K gold, 1440p/1080p blue, 720p green, SD gray
//   video       Dolby Vision purple, HDR10+/HDR10/HDR orange, IMAX sky blue
//   source      REMUX red, BluRay indigo, WEB-DL/WEBRip teal
//   audio       Dolby (Atmos, TrueHD, DD+) cyan, DTS family rust
//   service     the streaming brand's own color (Netflix red, ...)
//   seeders     health: green >= 100, lime >= 20, amber >= 5, red below
//   neutral     codec, channels, container, size: slate
// Filled pills read on BOTH the dark resting row and the light focused row,
// which is why they replace the white monochrome art in this sheet.
#include "streams.h"

typedef struct {
  char txt[32];
  float r, g, b;
  int dark;   // 1 = dark text (light fill), 0 = light text
} SourceBadge;

#define SOURCE_BADGE_MAX 12

// Row 0: container, resolution, HDR/DV, source, codec. Row 1: audio, channels,
// streaming service. Size and seeders go apart (source_badges_info) so the sheet
// can anchor them on the right.
int source_badges(const Stream *s, int line, SourceBadge *out, int max);
int source_badges_info(const Stream *s, SourceBadge *out, int max);

// Seeders an addon wrote in its text: "👤 152" (Torrentio, MediaFusion, Comet),
// "👥 12" (Jackettio), "🌱 40" (AIOStreams Prism), "Seeders: 9", "9 seeds".
// -1 when the text names none.
int source_seeders(const char *text);

// Removes from the description shown on the card what the badges already say:
// "👤 152" and "💾 11.2 GB". The app's fonts have no emoji, so these fragments
// showed as bare numbers ("152 11.2 GB"). In place; tidies the spaces left over.
void source_clear_description(char *d);

float source_badge_width(const SourceBadge *s);
// Draws left to right from x and stops before maxW; returns the width used.
float source_badges_draw(const SourceBadge *v, int n, float x, float y, float maxW, float a);
#define SOURCE_BADGE_H 32.0f
#endif
