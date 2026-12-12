#ifndef NV_SEEKR_H
#define NV_SEEKR_H
#include "gl_compat.h"

// The key and the counter belong to the account logged in on this TV.
int seekr_key_configured(void);
int seekr_key_personal_configured(void);
int seekr_key_integrated(void);
int seekr_set_key(const char *key2); // string vazia remove; nunca expor em UI/log
int seekr_used_today(void);
// What Seekr answered for the last title this session (shown in Settings so a
// rejected key or a title without thumbnails is not a silent nothing).
enum { SEEKR_EST_NOTHING, SEEKR_EST_OK, SEEKR_EST_NO_PREVIEW, SEEKR_EST_REFUSED,
       SEEKR_EST_LIMIT, SEEKR_EST_NET };
int seekr_state(void);

void seekr_prepare(const char *imdb, long tmdb, int season, int episode2);
void seekr_duration(double seconds); // call only with a real pipeline duration
void seekr_prefetch(double seconds); // a thumbnail close to the start position
void seekr_pump(void);            // GL upload, only on the draw thread
int seekr_preview(double seconds, GLuint *tex, double *cueSeconds);
#define SEEKR_PREVIEWS 5
typedef struct {
  GLuint tex;
  double seconds;
  float aspect;
  int valid;
} SeekrPreview;
// O centro e o cue escolhido; os vizinhos seguem a ordem do VTT. Extremos
// ficam invalidos, sem repetir o primeiro/ultimo quadro para preencher a fila.
int seekr_track(double seconds, SeekrPreview frames[SEEKR_PREVIEWS]);
void seekr_close(void);

// Pure WebVTT reader, used by the test and by the worker. Returns the number of cues.
typedef struct {
  double start, end_pos;
  char url[768];
  int x, y, w, h;
} SeekrCue;
int seekr_read_vtt(const char *vtt, SeekrCue *out2, int max);
int seekr_choose_cue(const SeekrCue *cues, int n, double secondSource);
#endif
