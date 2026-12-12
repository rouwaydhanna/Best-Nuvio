// THE FOCUSED COLLECTION POSTER'S GIF: where it comes from and, when it does
// not animate, WHY (#141).
//
// The report: in the account's collection rows, Netflix animates and Apple TV,
// Paramount+, Prime Video, Crunchyroll and others do not. The TV log (Tizen,
// 1.4.7, 2 GB) said nothing about the posters that stayed still, and its only
// "[gif] ... decode nativo" was 498x448 -> 328x295 — output width 328, which
// is the profile screen's AVATAR (profile_picker.c asks for the avatar width), and
// not a poster (home.c asks for 480). That is: no collection poster ever got
// to open a GIF in that session, and the app was silent about it.
//
// TWO THINGS here, both without SDL or GL (tested on the Mac, tests/gif_collection.sh):
//
//   1. THE SOURCE. The poster animated only through `focusGifUrl`. But there is
//      a folder whose COVER (`coverImageUrl`) is already the animated GIF, with
//      no focusGifUrl at all. SUSPICION, not proof: in the log there were two
//      giphy.gif decoded as a STILL texture by the art cache and no poster
//      "[gif]" after them. If they were the focusGif, the file would be on
//      disk (GIFs go to file) and the next frame would open the GIF, with a log
//      line; as a cover, nobody ever requested the animation. The "(saiu WxH)"
//      on those lines decides: card width = cover, 128 = a tex_file request.
//      Rule: focusGif when there is one; otherwise the cover, IF the bytes that
//      arrived from it start with GIF8. The decision is by the BYTES, not the
//      URL: giphy sends `giphy.gif?cid=...` (the extension is not even the end
//      of the URL), and the URL's name does not guarantee the body's format.
//      MEASURED with curl on 25/09/2026: media*.giphy.com returns image/gif and
//      GIF89a with Accept */*, image/webp or Chromium's <img> Accept, with or
//      without the query — it does not negotiate format, so the Tizen XHR's
//      header is not the problem there.
//
//   2. THE REASON. One line per focused poster that does NOT animate, with the
//      reason and the sanitized URL (host + last path segment, no query:
//      giphy's query carries a session `cid`, and some CDNs put a token in it).
#ifndef NV_GIF_COLLECTION_H
#define NV_GIF_COLLECTION_H
#include <stddef.h>

typedef enum {
  GC_ANIMATE = 0,     // animates (or is still within the 350 ms delay)
  GC_NO_GIF,       // no focusGif and the cover is not a GIF
  GC_COVER_STILL,    // no focusGif and the cover has not arrived yet: unknown
  GC_FILE_STILL,     // the GIF file has not arrived yet (only after the deadline)
  GC_VANISHED,         // a GIF came, but the file is not on disk (pruned)
  GC_FORMAT,       // the bytes are not GIF (WebP, JPEG, HTML...)
  GC_ONE_FRAME,     // single-frame GIF
  GC_BUDGET,     // gif.c refused: RAM budget or screen too large
  GC_REDUCED,     // Ajustes > animacoes reduzidas (ou build NV_LIGHT)
  GC_DEVICE       // gif_can_animate() == 0: webOS, TV de 1 GB
} GcReason;

// Are the 4 bytes a GIF's ("GIF8")?
int gif_coll_eh_gif(const unsigned char *magic);

// The animation SOURCE of the poster. `magicCover` are the first 4 bytes that
// arrived from the cover, or NULL when they have not arrived yet. Returns
// focusGif when it exists; otherwise the cover when it is a GIF; otherwise
// NULL. `*daCover` = 1 when the source is the cover.
const char *gif_coll_source(const char *focusGif, const char *cover_img,
                         const unsigned char *magicCover, int *daCover);

// Reason there is NO source: GC_NO_GIF when the cover has already arrived and
// is not a GIF, GC_COVER_STILL when it is not yet known.
GcReason gif_coll_no_source(const char *cover_img, const unsigned char *magicCover);

// Reason the GIF file, ALREADY ON DISK, does not animate: reads the magic
// number from the file itself. `animado` is what gif_animated returned.
// GC_ANIMATE when animated. `magica` (optional) receives the 4 bytes read.
GcReason gif_coll_reason_file(const char *path_str, int animated, unsigned char magic[4]);

// URL -> "host/ultimo-trecho", sem esquema, usuario, query nem fragmento.
void gif_coll_sanitize(const char *url, char *dst, size_t size);

const char *gif_coll_reason_text(GcReason m);

// THE FOCUSED POSTER (what used to be the `static`s of drawShortcuts).
// `anima`: -1 = have not asked the file yet, 0 = does not animate, 1 = animates.
typedef struct {
  int last;           // id da pasta em foco; -1 nenhuma
  unsigned since;       // ms at which it received focus
  int animate;
  GcReason reasonFile;   // what gif_coll_reason_file said, when anima == 0
  unsigned char magicFile[4];
  char source2[512];      // the source that answered `anima` (focusGif or cover)
} GcFocus;
void gif_coll_focus_start(GcFocus *e);
// Registers focus on `id` with source `fonte`. Returns 1 when the poster (or
// its source) CHANGED: `anima` goes back to -1, `desde` = now, and the caller
// releases the previous GIF (gif_stop).
int gif_coll_focus(GcFocus *e, int id, const char *source2, unsigned now);

// The deadline before saying "has not arrived yet": a GIF of a few MB on the
// TV's network takes seconds, and the log should not shout about a download in progress.
#define GIF_COLL_DEADLINE_MS 8000

// ONE LINE PER POSTER PER SESSION. `chave` identifies the folder (id + group).
// A PROVISIONAL reason (CAPA_AINDA, ARQ_AINDA) still lets ONE definitive one
// through later; once a definitive one is logged, the poster speaks no more.
// Returns 1 when it wrote. `magica` may be NULL.
int gif_coll_register(const char *key2, const char *title_text, GcReason m,
                     const char *url, int daCover, const unsigned char *magic);
// For tests only: forgets what has already been logged.
void gif_coll_logs_reset(void);

#endif
