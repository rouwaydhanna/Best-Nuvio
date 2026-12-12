#include "source_badges.h"
#include "badges.h"
#include "gfx.h"
#include "text.h"
#include "layout.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static int pos(SourceBadge *out, int n, int max, const char *txt, unsigned color, int dark) {
  if (n >= max) return n;
  snprintf(out[n].txt, sizeof out[n].txt, "%s", txt);
  out[n].r = (float)((color >> 16) & 255) / 255.0f;
  out[n].g = (float)((color >> 8) & 255) / 255.0f;
  out[n].b = (float)(color & 255) / 255.0f;
  out[n].dark = dark;
  return n + 1;
}

#define SLATE 0x3A4252u

int source_badges(const Stream *s, int line, SourceBadge *out, int max) {
  int n = 0;
  uint64_t m;
  if (!s || !out || max <= 0) return 0;
  m = s->badges;
#define HAS(id) badges_has(m, id)
  if (line == 0) {
    int dv = s->dolbyVision || HAS("v-dv") || HAS("a-atmos-dv") ||
             HAS("a-truehd-dv") || HAS("a-dd-dv");
    // MP4 keeps the accent pill the sheet has always given it (the container
    // that plays best on LG, see points() in streams.c): the caller draws it.
    if (s->height_px >= 2160) n = pos(out, n, max, "4K", 0xE8A317u, 1);
    else if (s->height_px >= 1440) n = pos(out, n, max, "1440p", 0x2F6FEDu, 0);
    else if (s->height_px >= 1080) n = pos(out, n, max, "1080p", 0x2F6FEDu, 0);
    else if (s->height_px >= 720) n = pos(out, n, max, "720p", 0x2E9E5Bu, 0);
    else if (s->height_px > 0) n = pos(out, n, max, "SD", 0x5A606Cu, 0);
    if (dv) n = pos(out, n, max, "Dolby Vision", 0x7B3FE4u, 0);
    if (HAS("v-hdr10plus")) n = pos(out, n, max, "HDR10+", 0xF08A24u, 1);
    else if (HAS("v-hdr10")) n = pos(out, n, max, "HDR10", 0xF08A24u, 1);
    else if (HAS("v-hdr")) n = pos(out, n, max, "HDR", 0xF08A24u, 1);
    if (HAS("v-imax-enhanced")) n = pos(out, n, max, "IMAX Enhanced", 0x1592D6u, 0);
    else if (HAS("v-imax")) n = pos(out, n, max, "IMAX", 0x1592D6u, 0);
    if (HAS("q-remux")) n = pos(out, n, max, "REMUX", 0xC62845u, 0);
    else if (HAS("q-bluray")) n = pos(out, n, max, "BluRay", 0x4553B8u, 0);
    if (HAS("q-webdl")) n = pos(out, n, max, "WEB-DL", 0x0F8C7Eu, 0);
    else if (HAS("q-webrip")) n = pos(out, n, max, "WEBRip", 0x0F8C7Eu, 0);
    if (HAS("q-seadex")) n = pos(out, n, max, "SeaDex", 0xD63C8Au, 0);
    if (HAS("co-av1")) n = pos(out, n, max, "AV1", SLATE, 0);
    else if (HAS("co-x265")) n = pos(out, n, max, "HEVC", SLATE, 0);
    else if (HAS("co-x264")) n = pos(out, n, max, "AVC", SLATE, 0);
  } else {
    if (HAS("a-atmos") || HAS("a-atmos-dv")) n = pos(out, n, max, "Dolby Atmos", 0x0B97B0u, 0);
    else if (s->dolbyAtmos) n = pos(out, n, max, "Dolby Atmos", 0x0B97B0u, 0);
    if (HAS("a-truehd") || HAS("a-truehd-dv")) n = pos(out, n, max, "TrueHD", 0x0B7A8Fu, 0);
    if (HAS("a-dtsx")) n = pos(out, n, max, "DTS:X", 0xC0582Au, 0);
    else if (HAS("a-dtshdma")) n = pos(out, n, max, "DTS-HD MA", 0xC0582Au, 0);
    else if (HAS("a-dtshd")) n = pos(out, n, max, "DTS-HD", 0xA44C27u, 0);
    else if (HAS("a-dts")) n = pos(out, n, max, "DTS", 0xA44C27u, 0);
    if (HAS("a-ddp")) n = pos(out, n, max, "DD+", 0x0B7A8Fu, 0);
    else if (HAS("a-dd")) n = pos(out, n, max, "DD", 0x0B7A8Fu, 0);
    else if (HAS("a-dd-dv")) n = pos(out, n, max, "DD+", 0x0B7A8Fu, 0);
    if (HAS("c-71")) n = pos(out, n, max, "7.1", SLATE, 0);
    else if (HAS("c-51")) n = pos(out, n, max, "5.1", SLATE, 0);
    if (HAS("p-netflix")) n = pos(out, n, max, "Netflix", 0xE50914u, 0);
    if (HAS("p-prime")) n = pos(out, n, max, "Prime Video", 0x00A8E1u, 1);
    if (HAS("p-appletv")) n = pos(out, n, max, "Apple TV+", 0x2B2B2Eu, 0);
    if (HAS("p-disney")) n = pos(out, n, max, "Disney+", 0x113CCFu, 0);
    if (HAS("p-max")) n = pos(out, n, max, "Max", 0x5822B4u, 0);
    if (HAS("p-hulu")) n = pos(out, n, max, "Hulu", 0x1CE783u, 1);
    if (HAS("p-peacock")) n = pos(out, n, max, "Peacock", 0x2B2B2Eu, 0);
    if (HAS("p-paramount")) n = pos(out, n, max, "Paramount+", 0x0064FFu, 0);
    if (HAS("p-crave")) n = pos(out, n, max, "Crave", 0x1A3D6Du, 0);
    if (HAS("p-crunchyroll")) n = pos(out, n, max, "Crunchyroll", 0xF47521u, 1);
  }
#undef HAS
  return n;
}

int source_badges_info(const Stream *s, SourceBadge *out, int max) {
  int n = 0;
  char t[32];
  if (!s || !out || max <= 0) return 0;
  if (s->sizeMB > 0) {
    if (s->sizeMB >= 1024) snprintf(t, sizeof t, "%.1f GB", s->sizeMB / 1024.0);
    else snprintf(t, sizeof t, "%ld MB", s->sizeMB);
    n = pos(out, n, max, t, SLATE, 0);
  }
  if (s->hasSeeders) {
    unsigned color = s->seeders >= 100 ? 0x2E9E5Bu : s->seeders >= 20 ? 0x8BC34Au
                 : s->seeders >= 5 ? 0xF2A93Bu : 0xD64545u;
    int dark = s->seeders >= 5 && s->seeders < 100;
    snprintf(t, sizeof t, s->seeders == 1 ? "%d seeder" : "%d seeders", s->seeders);
    n = pos(out, n, max, t, color, dark);
  }
  return n;
}

// --- seeders -----------------------------------------------------------------
// --- description cleanup -----------------------------------------------------
static size_t numberEm(const char *p) {
  const char *q = p;
  while (*q == ' ' || *q == ':') q++;
  if (!strncmp(q, "\xef\xb8\x8f", 3)) { q += 3; while (*q == ' ') q++; }
  if (!isdigit((unsigned char)*q)) return 0;
  while (isdigit((unsigned char)*q) || ((*q == ',' || *q == '.') && isdigit((unsigned char)q[1]))) q++;
  return (size_t)(q - p);
}
void source_clear_description(char *d) {
  static const char *people[] = { "\xf0\x9f\x91\xa4", "\xf0\x9f\x91\xa5", "\xf0\x9f\x8c\xb1" };
  static const char *disk = "\xf0\x9f\x92\xbe";   // 💾
  char *p, *w;
  size_t i;
  if (!d) return;
  for (i = 0; i < 3; i++)
    while ((p = strstr(d, people[i]))) {
      size_t k = numberEm(p + 4);
      memmove(p, p + 4 + k, strlen(p + 4 + k) + 1);
    }
  while ((p = strstr(d, disk))) {
    size_t k = numberEm(p + 4);
    if (k) {
      const char *u = p + 4 + k;
      while (*u == ' ') u++;
      if (!strncasecmp(u, "GB", 2) || !strncasecmp(u, "MB", 2) || !strncasecmp(u, "TB", 2)) {
        u += 2;
        if (*u == 'i' || *u == 'I') u++;   // GiB
        k = (size_t)(u - (p + 4));
      }
    }
    memmove(p, p + 4 + k, strlen(p + 4 + k) + 1);
  }
  // Spaces: no runs, none at the start or end of a line.
  for (p = w = d; *p; p++) {
    if (*p == ' ' && (w == d || w[-1] == ' ' || w[-1] == '\n')) continue;
    if (*p == '\n') while (w > d && w[-1] == ' ') w--;
    *w++ = *p;
  }
  while (w > d && (w[-1] == ' ' || w[-1] == '\n')) w--;
  *w = 0;
}

// --- drawing -----------------------------------------------------------------
#define PADX 13.0f
float source_badge_width(const SourceBadge *s) {
  TxtLine l = txt_line(TXT_COND_MINI, s->txt, 0, 0, 0, 255);
  return (float)l.w + PADX * 2.0f;
}

float source_badges_draw(const SourceBadge *v, int n, float x, float y, float maxW, float a) {
  float x0 = x;
  int i;
  for (i = 0; i < n; i++) {
    int c = v[i].dark ? 18 : 250;
    TxtLine l = txt_line(TXT_COND_MINI, v[i].txt, c, c, c, 255);
    float w = (float)l.w + PADX * 2.0f;
    if (x + w > x0 + maxW) break;
    gfx_color((GfxRect){ x, y, w, SOURCE_BADGE_H }, NV_RADIUS_PILL, v[i].r, v[i].g, v[i].b, a);
    txt_draw_alpha(l, x + PADX, y + (SOURCE_BADGE_H - (float)l.h) * 0.5f, a);
    x += w + 8.0f;
  }
  return x > x0 ? x - x0 - 8.0f : 0.0f;
}
