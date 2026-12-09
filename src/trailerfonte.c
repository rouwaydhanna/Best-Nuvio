#include "trailerfonte.h"
#include "ajustes.h"
#include <stddef.h>

// Where each source plays. IMDb: the QUESTION to their API requires a Referer of
// imdb.com (403 without it) and does not send CORS to a wgt — on Samsung it goes
// through the recommendations service (/v1/trailer/imdb, #136); the MP4 that
// comes back plays in the <video> without Referer. Without that service in the
// build, IMDb does not exist there. YouTube: there is only an embedded player
// where there is a page (Samsung); on the LG the button opens the webOS browser
// (extras_trailer_abrir), which is not a trailer "in the app".
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
static int imdbTizen = -1;   // -1: what the build says (NV_REC_URL)
void trailerfonte_definir_imdb_tizen(int sim) { imdbTizen = sim ? 1 : 0; }
int  trailerfonte_imdb_tizen(void) { return imdbTizen >= 0 ? imdbTizen : NV_REC_URL[0] != 0; }

static int existe(int fonte, int tizen) {
  switch (fonte) {
    case TRF_APPLE:   return 1;
    case TRF_IMDB:    return !tizen || trailerfonte_imdb_tizen();
    case TRF_YOUTUBE: return tizen;
    default:          return 0;
  }
}

int trailerfonte_ordem(int ajuste, int tizen, int ordem[3]) {
  // Today's order, and why: Apple is matted HLS up to 4K, no bar; IMDb is a 16:9
  // MP4 with the bar embedded, in the app's <video>; YouTube on Samsung is the
  // embed that fails on the AU7000 (#82/#86/#136). Best image first, the one
  // that fails most last — and everything INSIDE the app before the third-party
  // iframe.
  static const int AUTO[3] = { TRF_APPLE, TRF_IMDB, TRF_YOUTUBE };
  int i, n = 0;
  if (ajuste == TRF_APPLE || ajuste == TRF_IMDB || ajuste == TRF_YOUTUBE) {
    if (existe(ajuste, tizen)) ordem[n++] = ajuste;
    return n;
  }
  // Valor desconhecido (ajustes.txt de outra versao) le como Automatico.
  for (i = 0; i < 3; i++)
    if (existe(AUTO[i], tizen)) ordem[n++] = AUTO[i];
  return n;
}

TrailerDecisao trailerfonte_escolher(int ajuste, int tizen, const TrailerCandidatos *c,
                                     const char **url, int *qual) {
  int ordem[3], n = trailerfonte_ordem(ajuste, tizen, ordem), i;
  if (url) *url = NULL;
  if (qual) *qual = 0;
  if (!c) return TRF_NENHUMA;
  for (i = 0; i < n; i++) {
    const char *u = NULL;
    int respondeu = 1;
    switch (ordem[i]) {
      case TRF_APPLE:
        if (c->appleFalhou) continue;   // ja deu erro nesta tentativa: cede
        u = c->apple; respondeu = c->appleRespondeu; break;
      case TRF_IMDB:    u = c->imdb;    respondeu = c->imdbRespondeu; break;
      case TRF_YOUTUBE: u = c->youtube; respondeu = c->youtubeRespondeu; break;
    }
    if (u && u[0]) {
      if (url) *url = u;
      if (qual) *qual = ordem[i];
      return TRF_ABRE;
    }
    if (!respondeu) return TRF_ESPERA;
  }
  return TRF_NENHUMA;
}

int trailerfonte_depois(int ajuste, int tizen, int qual) {
  int ordem[3], n = trailerfonte_ordem(ajuste, tizen, ordem), i;
  for (i = 0; i + 1 < n; i++)
    if (ordem[i] == qual) return ordem[i + 1];
  return 0;
}

const char *trailerfonte_nome(int qual) {
  switch (qual) {
    case TRF_APPLE:   return "apple";
    case TRF_IMDB:    return "imdb";
    case TRF_YOUTUBE: return "youtube";
    default:          return "-";
  }
}

int trailerfonte_com_som(int tizen) { return !tizen; }

int trailerfonte_ajuste(void) { return ajustes_trailer_fonte(); }
int trailerfonte_tizen(void) {
#ifdef __EMSCRIPTEN__
  return 1;
#else
  return 0;
#endif
}

// IMDb MP4s carry their audio muxed in. LG skipped them for muted autoplay
// until 1.5.96 made the stream's own volume the mute (Roro confirmed it
// silences, 09/12), so posters, hero and title page can use them too: many
// titles (new releases) exist only on IMDb.
int trailerfonte_imdb_mudo(void) { return 1; }
