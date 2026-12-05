// THE FOCUSED COLLECTION POSTER'S GIF: where it comes from and, when it does
// not animate, WHY (#141).
//
// The report: in the account's collection rows, Netflix animates and Apple TV,
// Paramount+, Prime Video, Crunchyroll and others do not. The TV log (Tizen,
// 1.4.7, 2 GB) said nothing about the posters that stayed still, and its only
// "[gif] ... decode nativo" was 498x448 -> 328x295 — output width 328, which
// is the profile screen's AVATAR (perfilsel.c asks for the avatar width), and
// not a poster (home.c asks for 480). That is: no collection poster ever got
// to open a GIF in that session, and the app was silent about it.
//
// TWO THINGS here, both without SDL or GL (tested on the Mac, tests/gifcolecao.sh):
//
//   1. THE SOURCE. The poster animated only through `focusGifUrl`. But there is
//      a folder whose COVER (`coverImageUrl`) is already the animated GIF, with
//      no focusGifUrl at all. SUSPICION, not proof: in the log there were two
//      giphy.gif decoded as a STILL texture by the art cache and no poster
//      "[gif]" after them. If they were the focusGif, the file would be on
//      disk (GIFs go to file) and the next frame would open the GIF, with a log
//      line; as a cover, nobody ever requested the animation. The "(saiu WxH)"
//      on those lines decides: card width = cover, 128 = a tex_arquivo request.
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
#ifndef NV_GIFCOLECAO_H
#define NV_GIFCOLECAO_H
#include <stddef.h>

typedef enum {
  GC_ANIMA = 0,     // animates (or is still within the 350 ms delay)
  GC_SEM_GIF,       // no focusGif and the cover is not a GIF
  GC_CAPA_AINDA,    // no focusGif and the cover has not arrived yet: unknown
  GC_ARQ_AINDA,     // the GIF file has not arrived yet (only after the deadline)
  GC_SUMIU,         // a GIF came, but the file is not on disk (pruned)
  GC_FORMATO,       // the bytes are not GIF (WebP, JPEG, HTML...)
  GC_UM_QUADRO,     // single-frame GIF
  GC_ORCAMENTO,     // gif.c refused: RAM budget or screen too large
  GC_REDUZIDAS,     // Ajustes > animacoes reduzidas (ou build NV_LEVE)
  GC_APARELHO       // gif_pode_animar() == 0: webOS, TV de 1 GB
} GcMotivo;

// Are the 4 bytes a GIF's ("GIF8")?
int gifcol_eh_gif(const unsigned char *magica);

// The animation SOURCE of the poster. `magicaCapa` are the first 4 bytes that
// arrived from the cover, or NULL when they have not arrived yet. Returns
// focusGif when it exists; otherwise the cover when it is a GIF; otherwise
// NULL. `*daCapa` = 1 when the source is the cover.
const char *gifcol_fonte(const char *focusGif, const char *capa,
                         const unsigned char *magicaCapa, int *daCapa);

// Reason there is NO source: GC_SEM_GIF when the cover has already arrived and
// is not a GIF, GC_CAPA_AINDA when it is not yet known.
GcMotivo gifcol_sem_fonte(const char *capa, const unsigned char *magicaCapa);

// Reason the GIF file, ALREADY ON DISK, does not animate: reads the magic
// number from the file itself. `animado` is what gif_animado returned.
// GC_ANIMA when animated. `magica` (optional) receives the 4 bytes read.
GcMotivo gifcol_motivo_arquivo(const char *caminho, int animado, unsigned char magica[4]);

// URL -> "host/ultimo-trecho", sem esquema, usuario, query nem fragmento.
void gifcol_sanear(const char *url, char *dst, size_t tam);

const char *gifcol_motivo_texto(GcMotivo m);

// THE FOCUSED POSTER (what used to be the `static`s of desenhaAtalhos).
// `anima`: -1 = have not asked the file yet, 0 = does not animate, 1 = animates.
typedef struct {
  int ultimo;           // id da pasta em foco; -1 nenhuma
  unsigned desde;       // ms at which it received focus
  int anima;
  GcMotivo motivoArq;   // what gifcol_motivo_arquivo said, when anima == 0
  unsigned char magicaArq[4];
  char fonte[512];      // the source that answered `anima` (focusGif or cover)
} GcFoco;
void gifcol_foco_iniciar(GcFoco *e);
// Registers focus on `id` with source `fonte`. Returns 1 when the poster (or
// its source) CHANGED: `anima` goes back to -1, `desde` = now, and the caller
// releases the previous GIF (gif_parar).
int gifcol_focar(GcFoco *e, int id, const char *fonte, unsigned agora);

// The deadline before saying "has not arrived yet": a GIF of a few MB on the
// TV's network takes seconds, and the log should not shout about a download in progress.
#define GIFCOL_PRAZO_MS 8000

// ONE LINE PER POSTER PER SESSION. `chave` identifies the folder (id + group).
// A PROVISIONAL reason (CAPA_AINDA, ARQ_AINDA) still lets ONE definitive one
// through later; once a definitive one is logged, the poster speaks no more.
// Returns 1 when it wrote. `magica` may be NULL.
int gifcol_registrar(const char *chave, const char *titulo, GcMotivo m,
                     const char *url, int daCapa, const unsigned char *magica);
// For tests only: forgets what has already been logged.
void gifcol_registros_zerar(void);

#endif
