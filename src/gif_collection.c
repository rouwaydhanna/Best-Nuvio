// Ver gif_collection.h (#141).
#include "gif_collection.h"
#include <stdio.h>
#include <string.h>

int gif_coll_eh_gif(const unsigned char *m) {
  return m && m[0] == 'G' && m[1] == 'I' && m[2] == 'F' && m[3] == '8';
}

const char *gif_coll_source(const char *focusGif, const char *cover_img,
                         const unsigned char *magicCover, int *daCover) {
  if (daCover) *daCover = 0;
  if (focusGif && focusGif[0]) return focusGif;
  // THE COVER ONLY WHEN ITS BYTES ARE GIF. Requesting the file of every focused
  // cover "just to look" would cost an fopen per frame and, on Tizen, nothing:
  // there only GIFs become files, a JPEG/WebP cover would never have a file to find.
  if (cover_img && cover_img[0] && gif_coll_eh_gif(magicCover)) {
    if (daCover) *daCover = 1;
    return cover_img;
  }
  return NULL;
}

GcReason gif_coll_no_source(const char *cover_img, const unsigned char *magicCover) {
  if (!cover_img || !cover_img[0]) return GC_NO_GIF;
  // A cover from the PACKAGE (local path) does not go through the network
  // thread, so it will never have a magic number — and the package does not
  // bring a GIF cover (the importer makes JPEG).
  if (strncmp(cover_img, "http://", 7) && strncmp(cover_img, "https://", 8)) return GC_NO_GIF;
  return magicCover ? GC_NO_GIF : GC_COVER_STILL;
}

GcReason gif_coll_reason_file(const char *path_str, int animated, unsigned char magic[4]) {
  unsigned char m[4] = {0, 0, 0, 0};
  FILE *f;
  if (animated > 0) return GC_ANIMATE;
  if (path_str && (f = fopen(path_str, "rb")) != NULL) {
    if (fread(m, 1, 4, f) != 4) memset(m, 0, 4);
    fclose(f);
  }
  if (magic) memcpy(magic, m, 4);
  // A GIF8 that gif_animated refused: a single frame (or truncated before the
  // second closed, which to the viewer is the same thing: a photo).
  return gif_coll_eh_gif(m) ? GC_ONE_FRAME : GC_FORMAT;
}

void gif_coll_sanitize(const char *url, char *dst, size_t size) {
  const char *p, *host, *hostEnd, *end_pos, *sec;
  size_t hn, sn;
  if (!dst || !size) return;
  dst[0] = 0;
  if (!url || !url[0]) return;
  p = strstr(url, "://");
  host = p ? p + 3 : url;
  // Everything up to the first / ? or #: it is the "user:password@host:port".
  hostEnd = host + strcspn(host, "/?#");
  { const char *at = NULL, *q;
    for (q = host; q < hostEnd; q++) if (*q == '@') at = q;
    if (at) host = at + 1; }
  hn = (size_t)(hostEnd - host);
  // The path ends at the query or the fragment. The last non-empty segment.
  end_pos = hostEnd + strcspn(hostEnd, "?#");
  while (end_pos > hostEnd && end_pos[-1] == '/') end_pos--;
  sec = end_pos;
  while (sec > hostEnd && sec[-1] != '/') sec--;
  sn = (size_t)(end_pos - sec);
  if (sn > 60) sn = 60;
  if (hn > 60) hn = 60;
  if (sn) snprintf(dst, size, "%.*s/%.*s", (int)hn, host, (int)sn, sec);
  else    snprintf(dst, size, "%.*s", (int)hn, host);
}

const char *gif_coll_reason_text(GcReason m) {
  switch (m) {
    case GC_ANIMATE:      return "animates";
    case GC_NO_GIF:    return "no focusGifUrl and the cover is not a GIF";
    case GC_COVER_STILL: return "no focusGifUrl and the cover hasn't arrived yet";
    case GC_FILE_STILL:  return "GIF file hasn't arrived yet";
    case GC_VANISHED:      return "got a GIF but the file left the disk";
    case GC_FORMAT:    return "the file is not a GIF";
    case GC_ONE_FRAME:  return "1-frame GIF";
    case GC_BUDGET:  return "refused by the animation budget (see the [gif] line above)";
    case GC_REDUCED:  return "reduced animations";
    case GC_DEVICE:   return "this device doesn't animate GIFs (webOS or 1 GB TV)";
  }
  return "?";
}

void gif_coll_focus_start(GcFocus *e) {
  memset(e, 0, sizeof *e);
  e->last = -1;
  e->animate = -1;
}

int gif_coll_focus(GcFocus *e, int id, const char *source2, unsigned now) {
  // THE SOURCE COUNTS TOO: the same folder may gain a source after focus (the
  // cover arrived and it was a GIF), and then `anima` was answered for ANOTHER file.
  const char *f = source2 ? source2 : "";
  if (e->last == id && !strcmp(e->source2, f)) return 0;
  e->last = id;
  e->since = now;
  e->animate = -1;
  e->reasonFile = GC_ANIMATE;
  memset(e->magicFile, 0, sizeof e->magicFile);
  snprintf(e->source2, sizeof e->source2, "%s", f);
  return 1;
}

// Posters that have already spoken this session. The diagnostic log is limited
// to 256 messages even when the account has more folders; it must not become a flood.
#define GIF_COLL_REG_MAX 256
static struct { unsigned long h; int level; } reg[GIF_COLL_REG_MAX];   // 1 provisorio, 2 definitivo
static int nReg;

static unsigned long hashText(const char *s) {
  unsigned long h = 2166136261UL;
  for (; s && *s; s++) { h ^= (unsigned char)*s; h *= 16777619UL; }
  return h;
}

int gif_coll_register(const char *key2, const char *title_text, GcReason m,
                     const char *url, int daCover, const unsigned char *magic) {
  unsigned long h = hashText(key2);
  int level = (m == GC_COVER_STILL || m == GC_FILE_STILL) ? 1 : 2;
  int i;
  char clean[140];
  if (m == GC_ANIMATE) return 0;
  for (i = 0; i < nReg && reg[i].h != h; i++) {}
  if (i < nReg) {
    if (reg[i].level >= level) return 0;
  } else {
    if (nReg >= GIF_COLL_REG_MAX) return 0;
    i = nReg++;
    reg[i].h = h;
  }
  reg[i].level = level;
  gif_coll_sanitize(url, clean, sizeof clean);
  if (m == GC_FORMAT && magic)
    printf("[gif] poster \"%.40s\" doesn't animate: %s (magic %02x%02x%02x%02x) | %s %s\n",
           title_text ? title_text : "", gif_coll_reason_text(m),
           magic[0], magic[1], magic[2], magic[3],
           daCover ? "cover" : "focusGif", clean[0] ? clean : "-");
  else
    printf("[gif] poster \"%.40s\" doesn't animate: %s | %s %s\n",
           title_text ? title_text : "", gif_coll_reason_text(m),
           daCover ? "cover" : "focusGif", clean[0] ? clean : "-");
  fflush(stdout);
  return 1;
}

void gif_coll_logs_reset(void) { nReg = 0; }
