// The words of a source card. See source_card.h.
#define _GNU_SOURCE   // strcasestr
#include "source_card.h"
#include "badges.h"
#include "lang.h"
#include "langs.h"
#include "source_pref.h"
#include "source_notice.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static void add(char *list, size_t size, const char *part) {
  size_t k = strlen(list);
  if (part && part[0] && k + strlen(part) + 3 < size) snprintf(list + k, size - k, "%s%s", k ? ", " : "", part);
}

int source_card_shorten(char *list) {
  char *c = strrchr(list, ',');
  if (!c) return 0;
  *c = 0;
  return 1;
}

void source_card_group(const char *file, char *dst, unsigned size) {
  static const char *EXT[] = { ".mkv", ".mp4", ".avi", ".m4v", ".ts", ".m2ts" };
  static const char *RES[] = { "2160", "1080", "720", "576", "480" };
  char s[512];
  char *dash, *p;
  int known = 0, letter = 0;
  dst[0] = 0;
  snprintf(s, sizeof s, "%.*s", (int)strcspn(file ? file : "", "\n"), file ? file : "");
  for (p = s + strlen(s); p > s && p[-1] == ' ';) *--p = 0;
  for (size_t i = 0; i < sizeof EXT / sizeof *EXT; i++) {
    size_t k = strlen(EXT[i]), n = strlen(s);
    if (n > k && !strcasecmp(s + n - k, EXT[i])) { s[n - k] = 0; break; }
  }
  // Who shared it adds its own tag at the end: "-FLUX[TGx]".
  if ((p = strrchr(s, '[')) != NULL && p > s && s[strlen(s) - 1] == ']') *p = 0;
  dash = strrchr(s, '-');
  if (!dash || !dash[1] || strlen(dash + 1) > 14) return;
  // Only behind the picture's size: in "Spider-Man" the dash belongs to the title.
  for (size_t i = 0; i < sizeof RES / sizeof *RES; i++) {
    p = strstr(s, RES[i]);
    if (p && p < dash) known = 1;
  }
  if (!known) return;
  for (p = dash + 1; *p; p++) {
    if (!isalnum((unsigned char)*p) && *p != '_') return;
    if (isalpha((unsigned char)*p)) letter = 1;
  }
  // The dash of "WEB-DL", "Blu-ray" and "DTS-HD" is not one either.
  if (!letter || !strcasecmp(dash + 1, "DL") || !strcasecmp(dash + 1, "Rip") || !strcasecmp(dash + 1, "Ray") ||
      !strcasecmp(dash + 1, "HD") || !strcasecmp(dash + 1, "MA") || !strcasecmp(dash + 1, "X")) return;
  snprintf(dst, size, "%s", dash + 1);
}

static void sound(const Stream *s, SourceCard *c) {
  uint64_t m = s->badges;
  char lang[SOURCE_LANGS_MAX][6], first[40], part[80];
#define HAS(id) badges_has(m, id)
  const char *ch = HAS("c-71") ? " 7.1" : HAS("c-51") ? " 5.1" : "";
  const char *f = s->dolbyAtmos || HAS("a-atmos") || HAS("a-atmos-dv") ? "Dolby Atmos"
                : HAS("a-truehd") || HAS("a-truehd-dv") ? "Dolby TrueHD"
                : HAS("a-dtsx") ? "DTS:X" : HAS("a-dtshdma") ? "DTS-HD MA" : HAS("a-dtshd") ? "DTS-HD" : HAS("a-dts") ? "DTS"
                : HAS("a-ddp") ? "Dolby Digital+" : HAS("a-dd") || HAS("a-dd-dv") ? "Dolby Digital" : "";
#undef HAS
  int many = 0, n = source_languages(s, lang, SOURCE_LANGS_MAX, &many), at = 0;
  snprintf(part, sizeof part, "%s%s", f, f[0] ? ch : ch[0] ? ch + 1 : "");
  add(c->sound, sizeof c->sound, part);
  add(c->soundShort, sizeof c->soundShort, part);
  // The language the person listens to stands first, then the title's own.
  for (int i = n - 1; i >= 0; i--) if (lang_original()[0] && lang_match(lang[i], lang_original())) at = i;
  for (int i = n - 1; i >= 0; i--) if (lang_audio()[0] && lang_match(lang[i], lang_audio())) at = i;
  if (n) {
    snprintf(first, sizeof first, "%s", i18n(lang_name(lang[at])));
    if (n > 1) snprintf(part, sizeof part, "%s +%d", first, n - 1); else snprintf(part, sizeof part, "%s", first);
    add(c->soundShort, sizeof c->soundShort, part);
    add(c->sound, sizeof c->sound, n > 2 ? part : first);
    if (n == 2) add(c->sound, sizeof c->sound, i18n(lang_name(lang[!at])));
  } else if (many) {
    add(c->sound, sizeof c->sound, i18n(many == 2 ? "Dual audio" : "Several languages"));
    snprintf(c->soundShort, sizeof c->soundShort, "%s", c->sound);
  }
}

void source_card(const Stream *s, SourceCard *c) {
  char group[24];
  const char *name = s->file[0] ? s->file : s->title_text[0] ? s->title_text : s->description;
  uint64_t m = s->badges;
  const char *hdr = s->dolbyVision ? "Dolby Vision" : badges_has(m, "v-hdr10plus") ? "HDR10+"
                  : badges_has(m, "v-hdr10") ? "HDR10" : badges_has(m, "v-hdr") ? "HDR" : "";
  memset(c, 0, sizeof *c);
  if (s->sizeMB >= 1024) snprintf(c->size, sizeof c->size, "%.1f GB", s->sizeMB / 1024.0);
  else if (s->sizeMB > 0) snprintf(c->size, sizeof c->size, "%ld MB", s->sizeMB);
  add(c->picture, sizeof c->picture, hdr);
  add(c->picture, sizeof c->picture, badges_has(m, "q-remux") ? "Blu-ray remux" : badges_has(m, "q-bluray") ? "Blu-ray"
      : badges_has(m, "q-webdl") ? "WEB-DL" : badges_has(m, "q-webrip") ? "WEBRip"
      : strcasestr(name, ".web.") || strcasestr(name, " web ") ? "Web" : strcasestr(name, "hdtv") ? "HDTV" : "");
  source_card_group(name, group, sizeof group);
  add(c->picture, sizeof c->picture, group);
  sound(s, c);
  if (s->hasSeeders) {
    snprintf(c->seeds, sizeof c->seeds, s->seeders == 1 ? i18n("%d seeder") : i18n("%d seeders"), s->seeders);
    c->seedsHealth = s->seeders >= 100 ? 0x4CC97E : s->seeders >= 20 ? 0xA5D65C : s->seeders >= 5 ? 0xF2A93B : 0xE86A5E;
  }
  if (s->trouble && s->trouble != NOTICE_LOADING) {
    snprintf(c->people, sizeof c->people, "%s", i18n("Didn't open before")); c->health = 0xE86A5E;
  } else if (s->outsideCache) { snprintf(c->people, sizeof c->people, "%s", i18n("Not cached yet")); c->health = 0xF2A93B; }
  else c->health = c->seedsHealth;
  snprintf(c->state, sizeof c->state, "%.39s", c->people);
  // What has to be downloaded first is where the number matters most.
  add(c->people, sizeof c->people, c->seeds);
  snprintf(c->addon, sizeof c->addon, "%.47s", s->provider[0] ? s->provider : s->addonName);
}

const SourceCard *source_card_of(int i) {
  static SourceCard kept[48];
  static int of[48];                 // the index + 1, 0 = free
  static unsigned gen;
  const Stream *s = stream_item(i);
  int k = i >= 0 ? i % 48 : 0;
  unsigned now = stream_shown_gen();
  if (gen != now) { gen = now; memset(of, 0, sizeof of); }
  if (!s) { memset(&kept[k], 0, sizeof kept[k]); of[k] = 0; }
  else if (of[k] != i + 1) { source_card(s, &kept[k]); of[k] = i + 1; }
  return &kept[k];
}
