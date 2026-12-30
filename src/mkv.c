#define _GNU_SOURCE 1          // strcasestr
#include "mkv.h"
#include "net.h"
#include "audio_kind.h"
#include "langs.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <strings.h>
#include <ctype.h>

// How much of the file to download. The Tracks element comes right after SeekHead and
// Info, before the first Cluster — in practice within the first 200 KB.
//
// 320 KB and not 2 MB. The 2 MB was "generous slack" for remuxes with embedded cover art
// before Tracks, and it cost dearly at the only moment this read
// happens: WITH THE VIDEO ALREADY PLAYING, over the same connection and from the same server.
// MEASURED on the owner's TV — the read finished at 45.9 s and the buffer ran
// dry 1.6 s later, dropping to 2.8 s and taking 9 s to recover.
//
// The case the 2 MB covered (cover art before Tracks) is rare; the cost was paid on
// EVERY playback. Losing the language on such a file is better than stuttering
// the video on all of them.

// --- EBML: variable-size integers --------------------------------------
//
// The first byte says, by the position of the highest 1 bit, how many bytes the number
// takes. In the ID that bit IS PART of the value (that is why IDs are written as
// 0x1A45DFA3); in the SIZE it is masked and dropped. Swapping the two is the
// classic mistake of whoever writes this for the first time, and the symptom is the whole
// tree coming out shifted.
static int widthOf(unsigned char b) {
  int i;
  for (i = 0; i < 8; i++) if (b & (0x80 >> i)) return i + 1;
  return 0;                       // byte 0x00: invalido em EBML
}

// Reads an ID (keeping the marker bit). 0 is the end or invalid data.
static unsigned long readId(const unsigned char *p, long left2, int *used) {
  int w, i;
  unsigned long v;
  if (left2 < 1) return 0;
  w = widthOf(p[0]);
  if (w < 1 || w > 4 || left2 < w) return 0;
  v = 0;
  for (i = 0; i < w; i++) v = (v << 8) | p[i];
  *used = w;
  return v;
}

// Reads a SIZE (removing the marker bit). Returns -1 on invalid and -2 on the
// "unknown" size (all data bits set to 1), which Segment uses in a
// live-streamed file — there the read continues INSIDE the element instead of
// jumping over it.
static long readSize(const unsigned char *p, long left2, int *used) {
  int w, i;
  unsigned long v;
  int allOne = 1;
  if (left2 < 1) return -1;
  w = widthOf(p[0]);
  if (w < 1 || w > 8 || left2 < w) return -1;
  v = p[0] & (0xFF >> w);
  if ((unsigned char)(p[0] & (0xFF >> w)) != (unsigned char)(0xFF >> w)) allOne = 0;
  for (i = 1; i < w; i++) {
    if (p[i] != 0xFF) allOne = 0;
    v = (v << 8) | p[i];
  }
  *used = w;
  if (allOne) return -2;
  return (long)v;
}

static unsigned long readUint(const unsigned char *p, long n) {
  unsigned long v = 0;
  long i;
  if (n < 1 || n > 8) return 0;
  for (i = 0; i < n; i++) v = (v << 8) | p[i];
  return v;
}

static void readText(const unsigned char *p, long n, char *dst, size_t size) {
  size_t k = (size_t)n;
  if (k > size - 1) k = size - 1;
  memcpy(dst, p, k);
  dst[k] = 0;
  // Matroska pads strings with NUL on the right; cutting here prevents the
  // rest of the field from turning into garbage on screen.
  { size_t i; for (i = 0; i < k; i++) if (dst[i] == 0) { dst[i] = 0; break; } }
}

// --- ids that matter ------------------------------------------------------
#define ID_SEGMENT     0x18538067UL
#define ID_TRACKS      0x1654AE6BUL
#define ID_TRACKENTRY  0xAEUL
#define ID_TRACKNUMBER 0xD7UL
#define ID_TRACKTYPE   0x83UL
#define ID_LANGUAGE    0x22B59CUL     // Language (ISO 639-2), o classico
#define ID_LANG_BCP47  0x22B59DUL     // LanguageBCP47 ("pt-BR"), newer
#define ID_NAME        0x536EUL
#define ID_CODECID     0x86UL
#define ID_FORCED      0x55AAUL       // FlagForced
#define ID_ORIGINAL    0x55AEUL       // FlagOriginal

int mkv_truehd(const MkvTrack *f) { return f && (!strcmp(f->codec, "A_TRUEHD") || !strcmp(f->codec, "A_MLP")); }

// One to one, each with a codec and a language that can be the same.
static int audioFits(const MkvTrack *f, const char *codec, const char *lang) {
  int told = lang && lang[0] && strcmp(lang, "und") && f->lang[0] && !f->assumed && strcmp(f->lang, "und");
  return audio_kind_same(f->codec, codec) && (!told || lang_match(f->lang, lang));
}
int mkv_match_audio(const MkvTrack *fx, int n, const char *const *codec, const char *const *lang, int nTv, int *idx) {
  int at[MKV_MAX_TRACKS], used[MKV_MAX_TRACKS];
  // The TV leaves TrueHD out, or lists it (other models may play it).
  for (int left = 0; left < 2; left++) {
    int m = 0, i, k;
    for (k = 0; k < n && k < MKV_MAX_TRACKS; k++) if (fx[k].kind == 2 && !(left && mkv_truehd(&fx[k]))) at[m++] = k;
    if (m != nTv || !m) continue;
    for (i = 0; i < m && audioFits(&fx[at[i]], codec[i], lang[i]); i++) idx[i] = at[i];
    if (i == m) return 1;
    // Another order (the C4 listed fr, en, it as it, fr, en): each takes the first that fits.
    memset(used, 0, sizeof used);
    for (i = 0; i < m; i++) {
      for (k = 0; k < m && (used[k] || !audioFits(&fx[at[k]], codec[i], lang[i])); k++) {}
      if (k == m) break;
      used[k] = 1; idx[i] = at[k];
    }
    if (i == m) return 1;
  }
  return 0;
}

int mkv_name_aside(const char *name) {
  return name && (strcasestr(name, "comment") || strcasestr(name, "coment") || strcasestr(name, "kommentar") ||
                  strcasestr(name, "descri") || strcasestr(name, "isolated"));
}

int mkv_name_original(const char *name) {
  // Cyrillic has no strcasecmp: the two ways it is written.
  static const char *const cyr[] = { "\xd1\x80\xd0\xb8\xd0\xb3\xd0\xb8\xd0\xbd\xd0\xb0\xd0\xbb",       // "ригинал"
                                     "\xd0\xa0\xd0\x98\xd0\x93\xd0\x98\xd0\x9d\xd0\x90\xd0\x9b" };     // "РИГИНАЛ"
  for (const char *p = name; p && *p; p++)
    if (!strncasecmp(p, "original", 8) && (p == name || !isalpha((unsigned char)p[-1]))) return 1;
  return name && (strstr(name, cyr[0]) || strstr(name, cyr[1]));
}

// Reads the TrackEntry elements inside an already-located Tracks.
static int readTracks(const unsigned char *p, long n, MkvTrack *out2, int max) {
  long o = 0;
  int found = 0;
  while (o < n && found < max) {
    int ui = 0, ut = 0;
    unsigned long id = readId(p + o, n - o, &ui);
    long size;
    if (!id) break;
    size = readSize(p + o + ui, n - o - ui, &ut);
    if (size < 0) break;
    o += ui + ut;
    if (o + size > n) break;
    if (id == ID_TRACKENTRY) {
      MkvTrack f;
      long q = 0;
      int saysLang = 0;
      memset(&f, 0, sizeof f);
      while (q < size) {
        int vi = 0, vt = 0;
        unsigned long fid = readId(p + o + q, size - q, &vi);
        long ftam;
        if (!fid) break;
        ftam = readSize(p + o + q + vi, size - q - vi, &vt);
        if (ftam < 0) break;
        q += vi + vt;
        if (q + ftam > size) break;
        { const unsigned char *v = p + o + q;
          if (fid == ID_TRACKNUMBER) f.number = (int)readUint(v, ftam);
          else if (fid == ID_TRACKTYPE) f.kind = (int)readUint(v, ftam);
          else if (fid == ID_LANGUAGE || fid == ID_LANG_BCP47) {
            // BCP47 beats ISO 639-2 when both exist: "pt-BR" says
            // more than "por", and it is what the owner wants to see in the list.
            saysLang = 1;
            if (fid == ID_LANG_BCP47 || !f.lang[0])
              readText(v, ftam, f.lang, sizeof f.lang);
          }
          else if (fid == ID_NAME)    readText(v, ftam, f.name_str,  sizeof f.name_str);
          else if (fid == ID_FORCED)  f.forced = readUint(v, ftam) != 0;
          else if (fid == ID_ORIGINAL) f.original = readUint(v, ftam) != 0;
          else if (fid == ID_CODECID) readText(v, ftam, f.codec, sizeof f.codec); }
        q += ftam;
      }
      // Writers may leave out an element that holds its default, and the default
      // of Language is English: players and ffmpeg read it so.
      if (!saysLang && f.kind != 1) { snprintf(f.lang, sizeof f.lang, "eng"); f.assumed = 1; }
      if (f.number > 0) out2[found++] = f;
    }
    o += size;
  }
  return found;
}

// --- capitulos ---------------------------------------------------------------
#define ID_CHAPTERS    0x1043A770UL
#define ID_EDITION     0x45B9UL
#define ID_CHAPATOM    0xB6UL
#define ID_CHAPSTART   0x91UL
#define ID_CHAPDISPLAY 0x80UL
#define ID_CHAPSTRING  0x85UL

// ChapterTimeStart is in ABSOLUTE NANOSECONDS, and not in units of
// TimecodeScale — it is the format's exception, and swapping the two would give a number a thousand
// times wrong without looking wrong (a 105 min movie would become 105 ms).
static int readChapters(const unsigned char *p, long n, MkvCap *out2, int max) {
  long o = 0;
  int found = 0;
  while (o < n && found < max) {
    int ui = 0, ut = 0;
    unsigned long id = readId(p + o, n - o, &ui);
    long size;
    if (!id) break;
    size = readSize(p + o + ui, n - o - ui, &ut);
    if (size < 0) break;
    o += ui + ut;
    if (o + size > n) break;
    if (id == ID_EDITION) {
      // An edition contains the atoms; descend without skipping.
      found += readChapters(p + o, size, out2 + found, max - found);
    } else if (id == ID_CHAPATOM) {
      MkvCap c;
      long q = 0;
      int hasStart = 0;
      memset(&c, 0, sizeof c);
      while (q < size) {
        int vi = 0, vt = 0;
        unsigned long fid = readId(p + o + q, size - q, &vi);
        long ftam;
        if (!fid) break;
        ftam = readSize(p + o + q + vi, size - q - vi, &vt);
        if (ftam < 0) break;
        q += vi + vt;
        if (q + ftam > size) break;
        { const unsigned char *v = p + o + q;
          if (fid == ID_CHAPSTART) {
            c.start = (double)readUint(v, ftam) / 1000000000.0;
            hasStart = 1;
          } else if (fid == ID_CHAPDISPLAY) {
            // The name lives one level below, in ChapString.
            long r = 0;
            while (r < ftam) {
              int di = 0, dt = 0;
              unsigned long did = readId(v + r, ftam - r, &di);
              long dtam;
              if (!did) break;
              dtam = readSize(v + r + di, ftam - r - di, &dt);
              if (dtam < 0) break;
              r += di + dt;
              if (r + dtam > ftam) break;
              if (did == ID_CHAPSTRING) readText(v + r, dtam, c.name_str, sizeof c.name_str);
              r += dtam;
            }
          } }
        q += ftam;
      }
      if (hasStart) out2[found++] = c;
    }
    o += size;
  }
  return found;
}

// Walks the tree until it finds Tracks. Enters Segment (which is a giant container)
// and SKIPS the rest — without the skip the search would sweep byte by byte and match
// any coincidence inside the video data.
// 1 when the last findTracks found Tracks CUT OFF by the end of the chunk (incomplete
// list). Only mkv_tracks_of_span looks at it: there the chunk is the prefetch one, and an
// incomplete list sends the probe to the network as before.
static int tracksCut;

static int findTracks(const unsigned char *p, long n, MkvTrack *out2, int max,
                       MkvCap *caps, int maxCaps, int *nCaps) {
  long o = 0;
  int nTracks = 0;
  if (nCaps) *nCaps = 0;
  tracksCut = 0;
  while (o < n) {
    int ui = 0, ut = 0;
    unsigned long id = readId(p + o, n - o, &ui);
    long size;
    if (!id) return 0;
    size = readSize(p + o + ui, n - o - ui, &ut);
    if (size == -1) return 0;
    o += ui + ut;
    if (id == ID_SEGMENT || size == -2) {
      // Segment: descend into it. Unknown size likewise — there is nowhere
      // to skip to.
      if (id == ID_SEGMENT) continue;
      return 0;
    }
    if (id == ID_TRACKS) {
      long avail = n - o;
      long t = size > avail ? avail : size;   // header larger than the downloaded chunk
      nTracks = readTracks(p + o, t, out2, max);
      // Tracks cut off by the chunk: the list comes out INCOMPLETE and the match by
      // ordinal (mkv_match_subtitles) will give "none" — saying so in the log is what
      // separates "weird file" from "short chunk" in #92.
      if (size > avail) {
        tracksCut = 1;
        printf("[mkv] Tracks has %ld bytes and the downloaded span ends at %ld: %d track(s) read, list may be incomplete\n",
               size, avail, nTracks);
        fflush(stdout);
      }
      // Does NOT return here: Chapters come AFTER Tracks in the file, and leaving on the
      // first find was what left the chapters behind.
      if (!caps || size > avail) return nTracks;
      o += size;
      continue;
    }
    if (id == ID_CHAPTERS && caps && maxCaps > 0) {
      long avail = n - o;
      long t = size > avail ? avail : size;
      if (nCaps) *nCaps = readChapters(p + o, t, caps, maxCaps);
      return nTracks;
    }
    if (o + size > n) return nTracks;  // element goes past what we downloaded
    o += size;
  }
  return nTracks;
}

// The credits chapter: first by NAME, then by position.
//
// By name it covers releases that label it ("End Credits", "Creditos",
// "Outro"). Without a useful name, the LAST chapter counts — but only when it starts
// in the last quarter of the file: on a disc with a chapter every 5 minutes the last one
// is any random scene, and treating it as credits would put the panel in the middle of the
// third act.
//
// THE LAST NAME THAT MATCHES, and not the first (#115). A remux with "Opening Credits"
// at 90 s and "End Credits" at the end is common, and the first match put the
// related panel at the start of the movie. Scans from back to front.
double mkv_credits_named(const MkvCap *caps, int n) {
  static const char *NAMES[] = { "credit", "crédit", "credito", "crédito",
                                 "end title", "outro", "encerrament" };
  int i, k;
  for (i = n - 1; i >= 0; i--) {
    char m[64];
    size_t j;
    snprintf(m, sizeof m, "%s", caps[i].name_str);
    // Lowercase byte by byte. Works for the ASCII of the labels that matter; the
    // accent of "créditos" is compared as it is, and that is why the list has
    // both forms.
    for (j = 0; m[j]; j++)
      if (m[j] >= 'A' && m[j] <= 'Z') m[j] = (char)(m[j] - 'A' + 'a');
    for (k = 0; k < (int)(sizeof NAMES / sizeof NAMES[0]); k++)
      if (strstr(m, NAMES[k])) return caps[i].start;
  }
  return 0.0;
}


int mkv_tracks_e_caps(const char *url, MkvTrack *out2, int max,
                      MkvCap *caps, int maxCaps, int *nCaps) {
  char *buf;
  long n = 0;
  int found;
  if (!url || !url[0] || !out2 || max < 1) return 0;
  buf = net_download_span(url, 20, 0, MKV_HEAD - 1, &n);
  if (!buf) return 0;
  // EBML signature. Without it it is not Matroska (could be MP4, or an HTML error
  // the server returned with 200), and proceeding would be interpreting garbage.
  if (n < 64 || (unsigned char)buf[0] != 0x1A || (unsigned char)buf[1] != 0x45 ||
      (unsigned char)buf[2] != 0xDF || (unsigned char)buf[3] != 0xA3) {
    free(buf);
    return 0;
  }
  found = findTracks((const unsigned char *)buf, n, out2, max,
                      caps, maxCaps, nCaps);
  free(buf);
  printf("[mkv] %d tracks and %d chapters read from the header (%ld bytes)\n",
         found, (nCaps && caps) ? *nCaps : 0, n);
  fflush(stdout);
  return found;
}

int mkv_tracks_of_span(const unsigned char *buf, long n, MkvTrack *out2, int max,
                         MkvCap *caps, int maxCaps, int *nCaps) {
  int found;
  if (nCaps) *nCaps = 0;
  if (!buf || n < 64 || !out2 || max < 1 || buf[0] != 0x1A || buf[1] != 0x45 ||
      buf[2] != 0xDF || buf[3] != 0xA3) return 0;
  found = findTracks(buf, n, out2, max, caps, maxCaps, nCaps);
  if (tracksCut) return 0;
  return found;
}

int mkv_tracks(const char *url, MkvTrack *out2, int max) {
  return mkv_tracks_e_caps(url, out2, max, NULL, 0, NULL);
}

int mkv_subtitle_image(const MkvTrack *f) {
  return f && (!strncmp(f->codec, "S_HDMV", 6) || !strncmp(f->codec, "S_VOBSUB", 8) ||
               !strncmp(f->codec, "S_DVBSUB", 8));
}

// See the note in mkv.h. Pure: no network, no state — and it is what the test
// tests/mkv_subtitles.sh exercises with an MKV of several ASS tracks.
int mkv_match_subtitles(const MkvTrack *fx, int n, const int *tvNum, int nTv,
                       int *idxFx) {
  int sub[MKV_MAX_TRACKS], nSub = 0, i, j, ok;
  const int KIND_SUB = 17;
  if (!fx || !tvNum || !idxFx || nTv < 1) return MKV_MATCH_NOTHING;
  for (i = 0; i < nTv; i++) idxFx[i] = -1;
  for (j = 0; j < n && nSub < MKV_MAX_TRACKS; j++)
    if (fx[j].kind == KIND_SUB) sub[nSub++] = j;
  if (!nSub) return MKV_MATCH_NOTHING;

  // ORDINAL: the count must match. If the TV hid a track (a codec that
  // it does not read), its ordinal no longer points to the same TrackEntry, and matching
  // this way would silently swap languages.
  // Each ordinal only once: repeated, some TV track is not who it says it is.
  ok = nTv == nSub;
  { unsigned char watched[MKV_MAX_TRACKS] = {0};
    for (i = 0; ok && i < nTv; i++) {
      if (tvNum[i] < 0 || tvNum[i] >= nSub || watched[tvNum[i]]) ok = 0;
      else watched[tvNum[i]] = 1;
    } }
  if (ok) {
    for (i = 0; i < nTv; i++) idxFx[i] = sub[tvNum[i]];
    return MKV_MATCH_ORDINAL;
  }

  // The TV may hide the IMAGE subtitles (see MKV_MATCH_NO_IMAGE in mkv.h).
  // Ported from Nuvio Native Legacy (src/mkv.c).
  { int txt[MKV_MAX_TRACKS], nTxt = 0;
    for (j = 0; j < nSub; j++) if (!mkv_subtitle_image(&fx[sub[j]])) txt[nTxt++] = sub[j];
    if (nTxt != nSub && nTxt == nTv) {
      unsigned char watched[MKV_MAX_TRACKS] = {0};
      ok = 1;
      for (i = 0; ok && i < nTv; i++) {
        if (tvNum[i] < 0 || tvNum[i] >= nSub || watched[tvNum[i]] || mkv_subtitle_image(&fx[sub[tvNum[i]]])) ok = 0;
        else watched[tvNum[i]] = 1;
      }
      if (ok) {
        for (i = 0; i < nTv; i++) idxFx[i] = sub[tvNum[i]];
        return MKV_MATCH_NO_IMAGE;
      }
      memset(watched, 0, sizeof watched);
      ok = 1;
      for (i = 0; ok && i < nTv; i++) {
        if (tvNum[i] < 0 || tvNum[i] >= nTxt || watched[tvNum[i]]) ok = 0;
        else watched[tvNum[i]] = 1;
      }
      if (ok) {
        for (i = 0; i < nTv; i++) idxFx[i] = txt[tvNum[i]];
        return MKV_MATCH_NO_IMAGE;
      }
    } }

  ok = 1;
  for (i = 0; ok && i < nTv; i++) {
    int found = -1;
    for (j = 0; j < nSub; j++) if (fx[sub[j]].number == tvNum[i]) { found = sub[j]; break; }
    if (found < 0) ok = 0; else idxFx[i] = found;
  }
  if (ok) return MKV_MATCH_NUMBER;
  for (i = 0; i < nTv; i++) idxFx[i] = -1;
  return MKV_MATCH_NOTHING;
}
