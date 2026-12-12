#ifndef NV_SUB_MEMO_H
#define NV_SUB_MEMO_H
#include <stddef.h>
// SUBTITLE TIMING REMEMBERED (subtitle sync). The delay (and frame-rate scale)
// that lined a subtitle up with a video is kept per (title or episode, subtitle,
// source), so playing the same episode again with the same subtitle starts in
// sync, whether the fix came from the viewer (CH +/-) or from autosync.
// Per profile, this TV only: legmemo-p<N>.txt, newest last, oldest dropped.
#define SUB_MEMO_KEY 160
enum { SUB_MEMO_AUTO = 0, SUB_MEMO_MANUAL = 1 };
void sub_memo_load(int profile);
// 1 when the key is known: *delayMs, *escala (1 = same rate) and *origem.
int  sub_memo_fetch(const char *key2, int *delayMs, double *scale, int *origin);
void sub_memo_store(const char *key2, int delayMs, double scale, int origin);
// The same with the pieces of a subtitle made for another cut (autosync): from
// player time u (position - delay) ini[k] on, extra[k] s more. At most 8.
#define SUB_MEMO_MAX_PIECES 8
void sub_memo_store_pieces(const char *key2, int delayMs, double scale, int origin,
                           int n, const double *ini, const double *extra);
// Pieces kept for the key (0 when none).
int  sub_memo_pieces(const char *key2, double *ini, double *extra);
// Builds a key from its three parts; spaces, tabs and newlines are dropped and
// long parts are folded into a hash so the key stays short and stable.
void sub_memo_key(char *dst, size_t size, const char *title_text, const char *subtitle,
                   const char *source2);
#endif
