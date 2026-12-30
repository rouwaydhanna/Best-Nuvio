// Which source is the best one. See source_rank.h.
#include "source_rank.h"
#include "badges.h"
#include "lang.h"
#include "langs.h"
#include "source_filter.h"
#include "source_notice.h"
#include "source_pref.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

// --- reading the names ---------------------------------------------------------

enum { FROM_UNKNOWN, FROM_REMUX, FROM_BLURAY, FROM_WEB, FROM_WEBRIP, FROM_TV, FROM_DVD };
enum { CODEC_UNKNOWN, CODEC_AVC, CODEC_HEVC, CODEC_AV1, CODEC_OLD };
enum { SOUND_UNKNOWN, SOUND_AAC, SOUND_DTS, SOUND_DTSHD, SOUND_DD, SOUND_DDP, SOUND_ATMOS, SOUND_TRUEHD };

enum { W_REMUX, W_BLURAY, W_WEB, W_WEBRIP, W_TV, W_DVD, W_X264, W_AVC, W_X265, W_H265, W_HEVC, W_AV1, W_OLD, W_VC1,
       W_10BIT, W_HI10, W_UPSCALED, W_3D, W_DISC, W_HDR, W_ATMOS, W_TRUEHD, W_FLAC, W_DTSHD, W_DTS, W_DDP, W_DD, W_AAC,
       W_OTHER, W_71, W_51, W_20, W_BURNED, W_DUB, W_VOST, W_MANY, W_N };

// A blank in a term is any one sign between two words: "web dl" is WEB-DL, WEB.DL and
// "WEB DL". `glued` = digits may follow at once: "DDP5.1", "TrueHD7.1".
static const struct { const char *term; unsigned char word, glued; } TERMS[] = {
  { "remux", W_REMUX, 0 }, { "bdremux", W_REMUX, 0 }, { "bluray", W_BLURAY, 0 }, { "blu ray", W_BLURAY, 0 },
  { "bdrip", W_BLURAY, 0 }, { "brrip", W_BLURAY, 0 }, { "uhdrip", W_BLURAY, 0 },
  { "web dl", W_WEB, 0 }, { "webdl", W_WEB, 0 }, { "web", W_WEB, 0 },
  { "webrip", W_WEBRIP, 0 }, { "web rip", W_WEBRIP, 0 }, { "web dlrip", W_WEBRIP, 0 }, { "webdlrip", W_WEBRIP, 0 },
  { "hdtv", W_TV, 0 }, { "hdtvrip", W_TV, 0 }, { "tvrip", W_TV, 0 }, { "pdtv", W_TV, 0 }, { "satrip", W_TV, 0 },
  { "dvdrip", W_DVD, 0 }, { "dvd", W_DVD, 0 },
  { "x264", W_X264, 0 }, { "h264", W_AVC, 0 }, { "h 264", W_AVC, 0 }, { "avc", W_AVC, 0 },
  { "x265", W_X265, 0 }, { "h265", W_H265, 0 }, { "h 265", W_H265, 0 }, { "hevc", W_HEVC, 0 },
  { "av1", W_AV1, 0 }, { "xvid", W_OLD, 0 }, { "divx", W_OLD, 0 }, { "mpeg2", W_OLD, 0 }, { "mpeg 2", W_OLD, 0 },
  { "vc1", W_VC1, 0 }, { "vc 1", W_VC1, 0 },
  { "10bit", W_10BIT, 0 }, { "10 bit", W_10BIT, 0 }, { "hi10p", W_HI10, 0 }, { "hi10", W_HI10, 0 },
  { "upscale", W_UPSCALED, 0 }, { "upscaled", W_UPSCALED, 0 }, { "aiupscale", W_UPSCALED, 0 },
  { "hsbs", W_3D, 0 }, { "h sbs", W_3D, 0 }, { "half sbs", W_3D, 0 }, { "full sbs", W_3D, 0 },
  { "hou", W_3D, 0 }, { "h ou", W_3D, 0 }, { "half ou", W_3D, 0 },
  { "bdmv", W_DISC, 0 }, { "iso", W_DISC, 0 }, { "bdiso", W_DISC, 0 }, { "complete bluray", W_DISC, 0 },
  { "complete uhd bluray", W_DISC, 0 },
  { "hdr", W_HDR, 1 }, { "hdr10p", W_HDR, 0 }, { "hdr10plus", W_HDR, 0 }, { "hlg", W_HDR, 0 },
  { "atmos", W_ATMOS, 1 }, { "truehd", W_TRUEHD, 1 }, { "true hd", W_TRUEHD, 1 }, { "flac", W_FLAC, 1 },
  { "dts hd", W_DTSHD, 0 }, { "dtshd", W_DTSHD, 0 }, { "dts ma", W_DTSHD, 0 }, { "dts x", W_DTSHD, 0 },
  { "dtsx", W_DTSHD, 0 }, { "dts", W_DTS, 1 },
  { "ddp", W_DDP, 1 }, { "ddpa", W_DDP, 1 }, { "dd+", W_DDP, 1 }, { "eac3", W_DDP, 0 }, { "e ac3", W_DDP, 0 },
  { "e ac 3", W_DDP, 0 }, { "ac3", W_DD, 0 }, { "ac 3", W_DD, 0 }, { "dd5", W_DD, 0 }, { "dd2", W_DD, 0 },
  { "dolby digital", W_DD, 0 }, { "dolby digital plus", W_DDP, 0 },
  { "aac", W_AAC, 1 }, { "opus", W_OTHER, 1 }, { "pcm", W_OTHER, 0 }, { "lpcm", W_OTHER, 1 }, { "mp3", W_OTHER, 0 },
  { "7 1", W_71, 0 }, { "8ch", W_71, 0 }, { "5 1", W_51, 0 }, { "6ch", W_51, 0 }, { "2 0", W_20, 0 }, { "2ch", W_20, 0 },
  { "korsub", W_BURNED, 0 }, { "korsubs", W_BURNED, 0 }, { "hardsub", W_BURNED, 0 }, { "hardsubs", W_BURNED, 0 },
  { "hardsubbed", W_BURNED, 0 }, { "hard subs", W_BURNED, 0 }, { "hardcoded", W_BURNED, 0 }, { "hc", W_BURNED, 0 },
  { "dub", W_DUB, 0 }, { "dubbed", W_DUB, 0 }, { "dublado", W_DUB, 0 }, { "dublada", W_DUB, 0 },
  { "dual audio", W_MANY, 0 }, { "multi audio", W_MANY, 0 }, { "vost", W_VOST, 0 }, { "vostfr", W_VOST, 0 }, { "vose", W_VOST, 0 }, { "subfrench", W_VOST, 0 }
};
#define N_TERMS (sizeof TERMS / sizeof *TERMS)

static int isTerm(const char *p, const char *term, int glued) {
  for (; *term; p++, term++)
    if (*term == ' ' ? !*p || *p == '\n' || isalnum((unsigned char)*p) : tolower((unsigned char)*p) != *term) return 0;
  return !isalnum((unsigned char)*p) || (glued && isdigit((unsigned char)*p));
}
// "5.1 GB" is a size, "DDP5.1" and "TrueHD 7.1" are channels.
static int channelsAt(const char *p) {
  if (p[1] != '.') return 0;
  for (p += 3; *p == ' '; p++) {}
  return strncasecmp(p, "gb", 2) && strncasecmp(p, "mb", 2) && strncasecmp(p, "gib", 3) && strncasecmp(p, "mib", 3);
}
static void readText(const char *t, unsigned char *has) {
  // Which terms begin with which character, so that a word only meets its own.
  static short first[128], next[N_TERMS];
  static volatile int ready;
  if (!ready) {
    short f[128], x[N_TERMS];
    memset(f, -1, sizeof f);
    for (int i = (int)N_TERMS - 1; i >= 0; i--) { int c = TERMS[i].term[0]; x[i] = f[c]; f[c] = (short)i; }
    memcpy(first, f, sizeof f); memcpy(next, x, sizeof x);     // the same in every thread
    ready = 1;
  }
  for (const char *p = t; *p; p++) {
    int c = tolower((unsigned char)*p), digit = isdigit((unsigned char)*p), starts;
    if (c > 127 || !isalnum(c)) continue;
    starts = p == t || !isalnum((unsigned char)p[-1]);
    // The 5 of "DDP5.1" begins a word of its own.
    if (!starts && !(digit && isalpha((unsigned char)p[-1]) && p[1] == '.')) continue;
    for (int i = first[c]; i >= 0; i = next[i]) {
      if (!isTerm(p, TERMS[i].term, TERMS[i].glued)) continue;
      if (TERMS[i].term[1] == ' ' && digit && !channelsAt(p)) continue;
      // "HC" in capitals only, like the tag.
      if (TERMS[i].word == W_BURNED && p[0] != 'H' && !strcmp(TERMS[i].term, "hc")) continue;
      has[TERMS[i].word] = 1;
    }
  }
}

void source_facts(Stream *s) {
  unsigned char has[W_N] = { 0 };
  SourceFacts *f = &s->facts;
  char lang[SOURCE_LANGS_MAX][6];
  int many = 0, n, hevc;
  memset(f, 0, sizeof *f);
  readText(s->label2, has);
  readText(s->description, has);
  if (strncmp(s->title_text, s->description, strlen(s->title_text))) readText(s->title_text, has);
  readText(s->file, has);
  f->from = has[W_REMUX] ? FROM_REMUX : has[W_BLURAY] ? FROM_BLURAY : has[W_WEBRIP] ? FROM_WEBRIP
          : has[W_WEB] ? FROM_WEB : has[W_TV] ? FROM_TV : has[W_DVD] ? FROM_DVD : FROM_UNKNOWN;
  hevc = has[W_X265] || has[W_H265] || has[W_HEVC];
  f->codec = has[W_AV1] ? CODEC_AV1 : hevc ? CODEC_HEVC : has[W_X264] || has[W_AVC] ? CODEC_AVC
           : has[W_OLD] || has[W_VC1] ? CODEC_OLD : CODEC_UNKNOWN;
  // A streaming service delivers H.264 or H.265. "x264" and "x265" are the names of
  // programs: somebody compressed the file again. "HEVC" alone leaves it open.
  if (f->from == FROM_WEB || f->from == FROM_WEBRIP)
    f->again = has[W_X264] || has[W_X265] || f->from == FROM_WEBRIP ? 2 : has[W_HEVC] && !has[W_H265] ? 1 : 0;
  f->hdr = has[W_HDR];
  f->upscaled = has[W_UPSCALED];
  f->channels = has[W_71] ? 8 : has[W_51] ? 6 : has[W_20] ? 2 : 0;
  // Atmos travels in Dolby Digital+ on streaming services and in TrueHD on a disc.
  f->sound = has[W_ATMOS] && (has[W_DDP] || (f->from != FROM_REMUX && !has[W_TRUEHD])) ? SOUND_ATMOS
           : has[W_DDP] ? SOUND_DDP : has[W_DD] ? SOUND_DD : has[W_DTSHD] ? SOUND_DTSHD : has[W_DTS] ? SOUND_DTS
           : has[W_AAC] || has[W_OTHER] ? SOUND_AAC : SOUND_UNKNOWN;
  // WHAT THIS TV CAN'T PLAY. LG's list for webOS 24 (webostv.developer.lge.com, "AV
  // Format") has no TrueHD, no FLAC in a film and no VC-1 in an MKV; 10-bit H.264 is
  // not a format any TV decodes. 3D copies show two pictures side by side.
  //
  // TRUEHD IS NOT AGAINST A SOURCE. The TV has no decoder for it, but it leaves that track
  // out of its list and starts the next one by itself, and a disc copy nearly always has
  // one: Roro's C4 (webOS 24, 2026-12-26) played Groundhog Day's DTS-HD and Dune's Atmos
  // 5.1 from files that begin with TrueHD. So the name says `truehd`, the sound counts as
  // the Dolby Digital track that comes along, and whether there is one is looked up in the
  // file itself before it plays (stream_first_good), which sets `mute`. With our own film
  // player on it does count, and as the best there is (kindOfSound).
  // FLAC, missing from LG's list, was in the TV's own list there and brought no error.
  f->truehd = has[W_TRUEHD] || (has[W_ATMOS] && f->from == FROM_REMUX && !has[W_DDP]);
  f->unplayable = has[W_3D] || has[W_DISC] || has[W_HI10] || (has[W_10BIT] && f->codec == CODEC_AVC) ||
                  (has[W_VC1] && f->codec == CODEC_OLD);
  f->cam = (unsigned char)source_is_cam(s);
  f->burned = has[W_BURNED];
  n = source_languages_all(s, lang, SOURCE_LANGS_MAX, &many);
  for (int i = 0; i < n && i < SOURCE_FACTS_LANGS; i++) snprintf(f->langs[f->nLangs++], sizeof f->langs[0], "%.3s", lang[i]);
  f->many = many != 0 || has[W_MANY];
  f->dub = has[W_DUB];
  f->subbed = has[W_VOST];
}

// --- comparing -----------------------------------------------------------------

static int bandOf(const Stream *s) {
  int h = s->height_px;
  return h >= 2160 ? (s->facts.upscaled ? 2 : 4) : h >= 1440 ? 3 : h >= 1080 ? 2 : h >= 720 ? 1 : 0;
}
// WITH LG'S PLAYER DOLBY VISION ONLY COUNTS IN AN MP4. Measured on an LG C9 (webOS 4.10):
// an MKV announced as Dolby Vision played as HDR10 ("THE TV DOWNGRADED to HDR10"). webOS
// triggers native Dolby Vision on MP4 and falls to HDR10 on MKV.
//
// With ours it counts in both: Roro's C4 (2026-12-30) showed its Dolby Vision logo for a
// Blu-ray remux of 55 Mbps, while the list still put an MP4 in front of it for the
// difference that was gone.
static int visionOf(const Stream *s, const SourceWish *w) { return s->dolbyVision && (s->mp4 || w->vision); }
static int hdrOf(const Stream *s) { return s->facts.hdr || s->dolbyVision || badges_source_hdr(s->badges) != NULL; }
// GREEN AND PURPLE. Behind Dolby Vision a disc always has HDR10 to fall back to. A
// streaming service's file has it only when its name says HDR as well: without it
// (profile 5) the picture is stored in colors only a Dolby Vision decoder understands,
// and an MKV doesn't reach that one. Roro has seen it happen on the C4 (2026-12-25).
// Our own player should show it right, but no such file has been tried on a TV yet, and when
// it gives one back LG's takes it: so this stays against it, on or off.
static int colorsOff(const Stream *s) {
  const SourceFacts *f = &s->facts;
  return s->dolbyVision && !s->mp4 && !f->hdr && !badges_source_hdr(s->badges) &&
         f->from != FROM_REMUX && f->from != FROM_BLURAY;
}

int source_has_sound(const MkvTrack *fx, int n, const char *audio, int truehd) {
  int any = 0;
  for (int k = 0; k < n; k++) {
    const MkvTrack *f = &fx[k];
    if (f->kind != 2) continue;
    any = 1;
    if ((mkv_truehd(f) && !truehd) || mkv_name_aside(f->name_str)) continue;
    // A track that names no language may well be the one.
    if (!audio || !audio[0] || !strcmp(audio, "none") || f->assumed || !f->lang[0] || !strcmp(f->lang, "und") ||
        lang_match(f->lang, audio)) return 1;
  }
  return any ? 0 : -1;
}

int source_kbps(const Stream *s, const SourceWish *w) {
  double kbps;
  if (s->sizeMB <= 0 || w->minutes <= 0) return 0;
  kbps = s->sizeMB * 8388.608 / (w->minutes * 60.0);
  // No film or episode has this much: it is the size of the whole season.
  if (kbps > (s->height_px >= 2160 ? 130000 : s->height_px >= 1080 ? 60000 : 30000)) return 0;
  return (int)kbps;
}

// What LG says the TV takes: 60 Mbps in 4K, 40 below (webOS 24, "AV Format").
// Roro's C4 agrees (2026-12-26): 55 Mbps played, 102 stopped every ten seconds. A heavier
// one that did play through raises it (`provenKbps`), one that kept stopping lowers it.
//
// WITHOUT A RUNNING TIME the usual one is taken, and it has to be a good deal too much: a
// long film is not heavy. That day nobody had said how long Groundhog Day runs, so nothing
// was ever too heavy, and 60 GB for 101 minutes came out as the best.
static int tooHeavy(const Stream *s, const SourceWish *w, int *limit) {
  SourceWish guess = *w;
  int max = s->height_px >= 2160 ? 60000 : 40000;
  if (w->provenKbps > max) max = w->provenKbps;
  if (w->speedKbps > 0 && w->speedKbps < max) max = w->speedKbps;
  if (limit) *limit = max;
  if (w->minutes > 0) return source_kbps(s, w) > max;
  guess.minutes = w->series ? 45 : 110;
  return source_kbps(s, &guess) > max + max / 4;
}

// 1 = names it, 0 = says nothing about it, -1 = names others.
static int speaks(const SourceFacts *f, const SourceWish *w) {
  int own = w->original[0] && lang_match(w->audio, w->original);
  for (int i = 0; i < f->nLangs; i++) if (lang_match(f->langs[i], w->audio)) return 1;
  if (f->many) return 1;
  if (f->subbed) return 0;
  return f->nLangs || (f->dub && own) ? -1 : 0;
}

int source_against(const Stream *s, const SourceWish *w) {
  const SourceFacts *f = &s->facts;
  int bad = 0;
  if (s->hasSeeders && s->seeders < SOURCE_RANK_FEW) bad |= SOURCE_NOT_SEEDED;
  if (f->burned) bad |= SOURCE_NOT_CLEAN;
  if (tooHeavy(s, w, NULL)) bad |= SOURCE_NOT_LIGHT;
  if (w->audio[0] && strcmp(w->audio, "none")) {
    int k = speaks(f, w);
    if (k < 0) bad |= SOURCE_NOT_LANGUAGE;
    // A name without a language is in the title's own: only a dub has to be announced.
    else if (!k && w->original[0] && !lang_match(w->audio, w->original)) bad |= SOURCE_NOT_SURE;
  }
  if (s->mute == SOURCE_MUTE) bad |= SOURCE_NOT_HEARD;
  if (colorsOff(s)) bad |= SOURCE_NOT_COLORED;
  if (s->outsideCache) bad |= SOURCE_NOT_READY;
  if (s->trouble && s->trouble != NOTICE_LOADING) bad |= SOURCE_NOT_OPENED;
  if (f->unplayable || f->cam) bad |= SOURCE_NOT_PLAYABLE;
  if (w->maxHeight && s->height_px > w->maxHeight) bad |= SOURCE_NOT_WANTED;
  return bad;
}

static int pictureOf(const Stream *s, const SourceWish *w) {
  // What a file of this kind usually has, less a third for not saying it.
  static const int USUAL[5][3] = { { 1200, 800, 600 }, { 4000, 2200, 1000 }, { 16000, 4500, 2000 },
                                   { 22000, 7000, 4000 }, { 38000, 11000, 7000 } };
  static const int FROM[] = { [FROM_UNKNOWN] = -10, [FROM_REMUX] = 60, [FROM_BLURAY] = 25, [FROM_WEB] = 0,
                              [FROM_WEBRIP] = 0, [FROM_TV] = -50, [FROM_DVD] = -60 };
  // HEVC needs about two thirds of what H.264 does for the same picture, AV1 a bit less.
  static const double WORTH[] = { [CODEC_UNKNOWN] = 1.0, [CODEC_AVC] = 1.0, [CODEC_HEVC] = 1.5, [CODEC_AV1] = 1.7, [CODEC_OLD] = .6 };
  const SourceFacts *f = &s->facts;
  SourceWish guess = *w;
  int band = bandOf(s), codec = f->codec, p;
  double kbps;
  if (guess.minutes <= 0) guess.minutes = w->series ? 45 : 110;
  kbps = source_kbps(s, &guess);
  if (codec == CODEC_UNKNOWN && s->height_px >= 2160) codec = CODEC_HEVC;
  if (kbps < 100) kbps = USUAL[band][f->from == FROM_REMUX ? 0 : f->from == FROM_BLURAY || (f->from == FROM_WEB && !f->again) ? 1 : 2];
  p = (int)(100.0 * log2(kbps * WORTH[codec] / 50.0) + .5) + FROM[f->from] - (f->again == 2 ? 25 : f->again ? 10 : 0);
  if (visionOf(s, w)) p += 70;
  if (hdrOf(s) && band < 4) p += 60;
  // LG names AV1 for 4K, but not inside an MKV or MP4.
  if (codec == CODEC_AV1 && s->height_px >= 2160) p -= 50;
  return p > 0 ? p : 0;
}
static int kindOfSound(const Stream *s, const SourceWish *w) {
  const SourceFacts *f = &s->facts;
  if (w->truehd && f->truehd && !s->mp4) return SOUND_TRUEHD;
  return f->sound == SOUND_UNKNOWN && s->dolbyAtmos && !f->truehd ? SOUND_ATMOS : f->sound;
}
static int soundOf(const Stream *s, const SourceWish *w) {
  static const int WORTH[] = { [SOUND_UNKNOWN] = 0, [SOUND_AAC] = 0, [SOUND_DTS] = 6, [SOUND_DTSHD] = 8, [SOUND_DD] = 10,
                               [SOUND_DDP] = 14, [SOUND_ATMOS] = 22 };
  const SourceFacts *f = &s->facts;
  int kind = kindOfSound(s, w);
  // Nothing is left out of it. Over Dolby Digital+ with Atmos by a little when it has no
  // Atmos itself, and by more when it has.
  if (kind == SOUND_TRUEHD) return s->dolbyAtmos ? 40 : 34;
  if (kind == SOUND_UNKNOWN && f->truehd) return WORTH[SOUND_DD] + 10;   // the 5.1 track beside it
  return WORTH[kind] + (f->channels >= 6 || kind == SOUND_ATMOS ? 10 : f->channels == 2 ? -5 : 0);
}
static int peopleOf(const Stream *s) {
  int p;
  if (!s->hasSeeders) return 12;
  p = (int)(3.0 * log2(1.0 + (s->seeders > 0 ? s->seeders : 0)) + .5);
  return p > 24 ? 24 : p;
}

// OTHER LANGUAGES IN THE SAME FILE, when the title's own is wanted. Harry Potter S01E01
// (2026-12-25): the Rutracker copy, two dubs in front of the original, 9.4 GB, came out
// ahead of the same picture without them, 6.7 GB. Not a reason to go down a resolution,
// the player switches to the original: it only stops the extra sound from passing for a
// better picture, and a file that opens on a dub from winning a near tie.
static int othersIn(const Stream *s, const SourceWish *w) {
  const SourceFacts *f = &s->facts;
  int other = 0;
  if (!w->own && !(w->original[0] && lang_match(w->audio, w->original))) return 0;
  // A long row of flags is what the subtitles are in, not the sound.
  if (f->nLangs < 6) for (int i = 0; i < f->nLangs; i++) other += w->audio[0] ? !lang_match(f->langs[i], w->audio) : i > 0;
  return f->dub ? 80 : other || f->many ? 40 : 0;
}

long source_rank(const Stream *s, const SourceWish *w) {
  int band = bandOf(s), q = pictureOf(s, w) + soundOf(s, w) + peopleOf(s) - othersIn(s, w);
  // On LG an MP4 also stutters least: enough to decide between near equals. Not where the
  // MKVs worth choosing go to a player of our own.
#ifndef __EMSCRIPTEN__
  if (s->mp4 && !w->vision) q += 12;
#endif
  return (2047 - source_against(s, w)) * 100000L + (band * 2 + (band == 4 && hdrOf(s))) * 10000L + (q < 0 ? 0 : q > 9999 ? 9999 : q);
}

// --- in words ------------------------------------------------------------------

static const char *nameBand(int height) {
  return height >= 2160 ? "4K" : height >= 1440 ? "1440p" : height >= 1080 ? "1080p" : height >= 720 ? "720p" : "SD";
}
static void nameSound(const Stream *s, const SourceWish *w, char *dst, size_t size) {
  static const char *NAME[] = { "", "", "DTS", "DTS-HD", "Dolby Digital", "Dolby Digital+", "Dolby Atmos", "TrueHD" };
  const SourceFacts *f = &s->facts;
  int kind = kindOfSound(s, w);
  // The 7.1 of the name is the TrueHD track's; which channels the other one has it doesn't say.
  const char *ch = f->truehd && kind != SOUND_TRUEHD ? "" : f->channels == 8 ? "7.1" : f->channels == 6 ? "5.1" : "";
  snprintf(dst, size, "%s%s%s%s", NAME[kind], kind == SOUND_TRUEHD && s->dolbyAtmos ? " Atmos" : "", NAME[kind][0] && ch[0] ? " " : "", ch);
}
static void add(char *dst, size_t size, const char *between, const char *part) {
  size_t k = strlen(dst);
  if (part[0] && k < size) snprintf(dst + k, size - k, "%s%s", k ? between : "", part);
}
static void namePicture(const Stream *s, const SourceWish *w, char *dst, size_t size) {
  static const char *NAME[] = { "", "Blu-ray remux", "Blu-ray", "WEB-DL", "WEBRip", "HDTV", "DVD" };
  int kbps = source_kbps(s, w);
  char rate[32] = "";
  dst[0] = 0;
  if (visionOf(s, w)) add(dst, size, ", ", "Dolby Vision");
  add(dst, size, ", ", NAME[s->facts.from]);
  if (kbps >= 9500) snprintf(rate, sizeof rate, "%d Mbps", (kbps + 500) / 1000);
  else if (kbps > 0) snprintf(rate, sizeof rate, "%.1f Mbps", kbps / 1000.0);
  add(dst, size, ", ", rate);
}

// "Blu-ray remux, 55 Mbps".
void source_kind_text(const Stream *s, const SourceWish *w, char *dst, size_t size) { namePicture(s, w, dst, size); }

// Resolution, and in 4K HDR before SDR: what has to be equal before quality is compared.
static int levelOf(const Stream *s) { int band = bandOf(s); return band * 2 + (band == 4 && hdrOf(s)); }

void source_why(const Stream *list, int n, int best, const unsigned char *out, const SourceWish *w, char *dst, size_t size) {
  const Stream *b;
  const char *lead;
  // `equal` = nothing more against them; `beside` = of those, with the same resolution.
  // `better` = a better picture that lost for what is against it, `because` = all of them.
  int against, level, picture, sound, others = 0, equal = 0, beside = 0, sameSize = 0, better = 0, because = -1, all = -1;
  int topPicture = 0, topSound = 0, topPeople = 0, second = -1;
  char name[64], shown[160] = "";
  if (!size) return;
  dst[0] = 0;
  if (best < 0 || best >= n) return;
  b = &list[best];
  against = source_against(b, w); level = levelOf(b); picture = pictureOf(b, w); sound = soundOf(b, w);
  for (int i = 0; i < n; i++) {
    const Stream *s = &list[i];
    int bad, p;
    if (i == best || (out && out[i])) continue;
    others++;
    bad = source_against(s, w); p = pictureOf(s, w);
    if (bandOf(s) == bandOf(b)) sameSize++;
    if (bad != against) {
      all &= bad & ~against;
      if (levelOf(s) > level || (levelOf(s) == level && p > picture)) { better++; because &= bad & ~against; }
      continue;
    }
    equal++;
    if (levelOf(s) != level) continue;
    beside++;
    if (second < 0 || source_rank(s, w) > source_rank(&list[second], w)) second = i;
    if (p > topPicture) topPicture = p;
    if (soundOf(s, w) > topSound) topSound = soundOf(s, w);
    if (peopleOf(s) > topPeople) topPeople = peopleOf(s);
  }
  if (!others) return;
  if (!equal) {
    snprintf(dst, size, "%s", i18n(all & (SOURCE_NOT_READY | SOURCE_NOT_OPENED) ? "The only one ready to play"
                                 : all & SOURCE_NOT_COLORED ? "The only one sure to have the right colors"
                                 : all & SOURCE_NOT_HEARD ? "The only one with sound this TV can play"
                                 : "The only one with nothing against it"));
    return;
  }
  if (!beside && !better) {
    snprintf(dst, size, i18n("The only one in %s"), !sameSize ? nameBand(b->height_px) : visionOf(b, w) ? "Dolby Vision" : "HDR");
    return;
  }
  nameSound(b, w, name, sizeof name);
  if (picture < topPicture) {
    if (sound > topSound && name[0]) snprintf(dst, size, i18n("Close to the best picture, best sound: %s"), name);
    else snprintf(dst, size, "%s", i18n(b->hasSeeders && peopleOf(b) > topPeople &&
                  picture + sound <= pictureOf(&list[second], w) + soundOf(&list[second], w)
                  ? "Close to the best picture, most seeders" : "Close to the best picture"));
    return;
  }
  lead = !better ? (sound > topSound && name[0] ? "Best picture and sound" : "Best picture")
       : because & SOURCE_NOT_WANTED ? "Best picture within your maximum quality"
       : because & (SOURCE_NOT_READY | SOURCE_NOT_OPENED) ? "Best picture that is ready now"
       : because & SOURCE_NOT_COLORED ? "Best picture in true colors"
       : because & SOURCE_NOT_HEARD ? "Best picture that has sound here"
       : because & (SOURCE_NOT_LANGUAGE | SOURCE_NOT_SURE) ? "Best picture in your language"
       : because & SOURCE_NOT_LIGHT ? "Best picture that won't stall"
       : "Best picture without a catch";
  namePicture(b, w, shown, sizeof shown);
  if (sound > topSound) add(shown, sizeof shown, ", ", name);
  snprintf(dst, size, "%s%s%s", i18n(lead), shown[0] ? ": " : "", shown);
}

void source_drawback(const Stream *s, const SourceWish *w, char *dst, size_t size) {
  int bad = source_against(s, w), limit = 0;
  const char *lang = i18n(lang_name(w->audio));
  if (!size) return;
  dst[0] = 0;
  if (bad & SOURCE_NOT_WANTED) snprintf(dst, size, "%s", i18n("Above your maximum quality"));
  else if (bad & SOURCE_NOT_PLAYABLE)
    snprintf(dst, size, "%s", i18n(s->facts.cam ? "Recorded in a cinema" : "This TV can't play this kind of file"));
  else if (bad & SOURCE_NOT_OPENED)
    snprintf(dst, size, "%s", i18n(s->trouble == NOTICE_OTHER ? "Played only a short notice last time"
                                                               : "The add-on couldn't open it last time"));
  else if (bad & SOURCE_NOT_READY) snprintf(dst, size, "%s", i18n("Has to be downloaded first"));
  else if (bad & SOURCE_NOT_COLORED) snprintf(dst, size, "%s", i18n("May turn green and purple: Dolby Vision without HDR10 behind it"));
  else if (bad & SOURCE_NOT_HEARD)
    snprintf(dst, size, "%s", i18n("No sound here: this TV can't play the only audio it has"));
  else if (bad & SOURCE_NOT_LANGUAGE) snprintf(dst, size, i18n("No %s audio, going by its name"), lang);
  else if (bad & SOURCE_NOT_SURE) snprintf(dst, size, i18n("Doesn't say it has %s audio"), lang);
  else if (bad & SOURCE_NOT_LIGHT) {
    int kbps = source_kbps(s, w);
    tooHeavy(s, w, &limit);
    snprintf(dst, size, i18n("May stall: %d Mbps, and %d is the most that plays well here"), (kbps + 500) / 1000, (limit + 500) / 1000);
  } else if (bad & SOURCE_NOT_CLEAN) snprintf(dst, size, "%s", i18n("Has subtitles burned into the picture"));
  else if (bad & SOURCE_NOT_SEEDED) snprintf(dst, size, "%s", i18n("Very few seeders"));
}

// --- in plain words, for the list ----------------------------------------------

int source_limit_kbps(const Stream *s, const SourceWish *w) { int most; (void)tooHeavy(s, w, &most); return most; }

void source_title(const Stream *s, const SourceWish *w, char *dst, size_t size) {
  if (s->height_px <= 0) { snprintf(dst, size, "%s", i18n("Unknown quality")); return; }
  // Dolby Vision that LG would play as HDR10 is called what it looks like.
  snprintf(dst, size, "%s%s", nameBand(s->height_px), visionOf(s, w) ? " Dolby Vision" : hdrOf(s) ? " HDR" : "");
}

static int kbpsOrGuess(const Stream *s, const SourceWish *w) {
  SourceWish g = *w;
  if (g.minutes <= 0) g.minutes = w->series ? 45 : 110;
  return source_kbps(s, &g);
}
static int hasAtmos(const Stream *s, const SourceWish *w) {
  int k = kindOfSound(s, w);
  return k == SOUND_ATMOS || (k == SOUND_TRUEHD && s->dolbyAtmos);
}
// 2 = Atmos, 1 = surround, 0 = stereo, -1 = the name doesn't say.
static int roomOf(const Stream *s, const SourceWish *w) {
  const SourceFacts *f = &s->facts;
  if (hasAtmos(s, w)) return 2;
  if (f->channels >= 6 || kindOfSound(s, w) >= SOUND_DTS) return 1;
  return f->channels == 2 || f->channels == 1 ? 0 : -1;
}

int source_ticks(const Stream *list, int n, int best, const unsigned char *out, const SourceWish *w, char (*dst)[SOURCE_TICK], int max) {
  const Stream *b;
  char why[160], *cut;
  int k = 0, room, kbps, most, bad;
  if (best < 0 || best >= n || max < 1) return 0;
  b = &list[best];
  bad = source_against(b, w);
  source_why(list, n, best, out, w, why, sizeof why);
  if ((cut = strstr(why, ": ")) != NULL) *cut = 0;      // the details are the other lines
  if (!why[0]) snprintf(why, sizeof why, "%s", i18n("The only one there is"));
  snprintf(dst[k++], SOURCE_TICK, "%.*s", SOURCE_TICK - 1, why);
  room = roomOf(b, w);
  if (k < max && room > 0) snprintf(dst[k++], SOURCE_TICK, "%s", i18n(room == 2 ? "Dolby Atmos sound" : "Surround sound"));
  if (k < max && w->audio[0] && strcmp(w->audio, "none") && !(bad & (SOURCE_NOT_LANGUAGE | SOURCE_NOT_SURE)) && b->facts.nLangs)
    snprintf(dst[k++], SOURCE_TICK, i18n("In %s"), i18n(lang_name(w->audio)));
  kbps = kbpsOrGuess(b, w);
  most = source_limit_kbps(b, w);
  if (k < max && kbps > 0 && !(bad & SOURCE_NOT_LIGHT))
    snprintf(dst[k++], SOURCE_TICK, "%s", i18n(kbps * 10 <= most * 8 ? "Easy for your connection" : "Just light enough for your connection"));
  return k;
}

int source_difference(const Stream *s, const Stream *best, const SourceWish *w, char *dst, size_t size) {
  char part[96];
  int a, b, warn;
  if (!size) return 0;
  source_drawback(s, w, dst, size);
  warn = dst[0] != 0;
  if (warn || !best || s == best) return warn;
  // The picture: fewer lines, then the light in it, then how much data it gets.
  if (bandOf(s) < bandOf(best)) add(dst, size, ", ", i18n("Less sharp"));
  else if (bandOf(s) > bandOf(best)) add(dst, size, ", ", i18n("Sharper"));
  if (hdrOf(best) && !hdrOf(s)) add(dst, size, ", ", i18n("no HDR"));
  else if (visionOf(best, w) && !visionOf(s, w)) add(dst, size, ", ", i18n("no Dolby Vision"));
  if (bandOf(s) == bandOf(best)) {
    a = kbpsOrGuess(s, w); b = kbpsOrGuess(best, w);
    if (a > 0 && b > 0 && a * 10 >= b * 14) add(dst, size, ", ", i18n("a richer picture"));
    else if (a > 0 && b > 0 && a * 14 <= b * 10) add(dst, size, ", ", i18n("softer in dark scenes"));
  }
  a = roomOf(s, w); b = roomOf(best, w);
  if (a >= 0 && b > a) add(dst, size, ", ", i18n(b == 2 ? "no Atmos" : "stereo sound"));
  else if (a == 2 && b < 2) add(dst, size, ", ", i18n("with Atmos"));
  if (othersIn(s, w) && !othersIn(best, w)) {
    int i, two = -1;
    for (i = 0; i < s->facts.nLangs; i++) if (!w->audio[0] || !lang_match(s->facts.langs[i], w->audio)) { two = i; break; }
    if (s->facts.nLangs <= 2 && two >= 0) snprintf(part, sizeof part, i18n("also in %s"), i18n(lang_name(s->facts.langs[two])));
    else snprintf(part, sizeof part, "%s", i18n("in several languages"));
    add(dst, size, ", ", part);
  }
  if (!dst[0]) snprintf(dst, size, "%s", i18n("Nearly the same as the best one"));
  // The parts are written to stand anywhere in the line: the first one begins it.
  if (dst[0] >= 'a' && dst[0] <= 'z') dst[0] = (char)(dst[0] - 32);
  return 0;
}
