#ifndef NV_LEGMEMO_H
#define NV_LEGMEMO_H
#include <stddef.h>
// SUBTITLE TIMING REMEMBERED (subtitle sync). The delay (and frame-rate scale)
// that lined a subtitle up with a video is kept per (title or episode, subtitle,
// source), so playing the same episode again with the same subtitle starts in
// sync, whether the fix came from the viewer (CH +/-) or from autosync.
// Per profile, this TV only: legmemo-p<N>.txt, newest last, oldest dropped.
#define LEGMEMO_CHAVE 160
enum { LEGMEMO_AUTO = 0, LEGMEMO_MANUAL = 1 };
void legmemo_carregar(int perfil);
// 1 when the key is known: *atrasoMs, *escala (1 = same rate) and *origem.
int  legmemo_buscar(const char *chave, int *atrasoMs, double *escala, int *origem);
void legmemo_guardar(const char *chave, int atrasoMs, double escala, int origem);
// The same with the pieces of a subtitle made for another cut (autosync): from
// player time u (position - delay) ini[k] on, extra[k] s more. At most 8.
#define LEGMEMO_MAX_PECAS 8
void legmemo_guardar_pecas(const char *chave, int atrasoMs, double escala, int origem,
                           int n, const double *ini, const double *extra);
// Pieces kept for the key (0 when none).
int  legmemo_pecas(const char *chave, double *ini, double *extra);
// Builds a key from its three parts; spaces, tabs and newlines are dropped and
// long parts are folded into a hash so the key stays short and stable.
void legmemo_chave(char *dst, size_t tam, const char *titulo, const char *legenda,
                   const char *fonte);
#endif
