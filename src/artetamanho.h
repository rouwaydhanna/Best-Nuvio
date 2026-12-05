// THE ART AT THE DRAWING'S SIZE (23/09/2026).
//
// WHY IT EXISTS: field log (LG 1.7 GB, 1.4.3) with
//   [tex] decode lento: 374 ms (...) para 3840x2160 (saiu 480x270)
//         https://image.tmdb.org/t/p/original/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg
// An account COLLECTION cover (colecoes.c: coverImageUrl) pointing to TMDB's
// `original`: 695 KB and 8.3 MP for a 480 card. TMDB serves the SAME file in
// w780 with 71 KB (measured with curl on 23/09: w300 300x169, w780 780x439,
// w1280 1280x720, original 3840x2160 — and for posters w300, w500, w780 and
// w1280 answer too). The scaled decode (jpegrapido.c) reduces in the DCT, but
// still reads the whole file: that is the "ler 374" (read 374).
//
// WHAT IT DOES: given the URL and the request's decode ceiling (Item.limite in
// tex_cache.c — the width in pixels the texture will have), returns the smallest
// variant of the SAME file that still covers the ceiling. Only hosts whose size
// ladder is measured:
//   image.tmdb.org/t/p/<w300|w780|w1280|original|wNNN>/...
//   episodes.metahub.space/<tt>/<t>/<e>/<w780|w1280|original>.jpg
//   images.metahub.space/background/medium/... -> small (480x270) with ceiling
//     <= 480; medium, big, large and original are the same 1920x1080 (artehero.c).
// Unknown host (the 3840 PNG covers on r2.dev, for example) stays intact: there
// is no smaller size to ask for.
//
// It never goes BELOW the ceiling (the card does not enlarge) and only swaps
// when the variant is at least 1.5x smaller than the current one: w342 -> w300
// is a new cache with no gain.
//
// WHO CALLS IT: tex_cache.c, on the network thread, with the request's ceiling.
// The item's KEY remains the original URL; only the download (and the file in
// the disk cache) is the variant's. Promotion to hero asks again with a higher
// ceiling and lands on the larger variant — or on the original URL.
#ifndef NV_ARTETAMANHO_H
#define NV_ARTETAMANHO_H
#include <stddef.h>

// 1 and `saida` filled when there is a smaller variant that covers `limite`; 0
// when the URL must be downloaded as it came (unknown host, size already right,
// ceiling larger than the largest variant, `limite` <= 0, `saida` too small).
int arte_tamanho_url(const char *url, int limite, char *saida, size_t tam);

#endif
