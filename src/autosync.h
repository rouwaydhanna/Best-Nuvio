#ifndef NV_AUTOSYNC_H
#define NV_AUTOSYNC_H
// AUTOMATIC SUBTITLE SYNC (Better Nuvio 1.6.11): lines an addon subtitle up
// with a text subtitle embedded in the video. The embedded track's cues (media
// time, from the official extractor service) are the reference; the loaded
// external cues are slid against them and the best-overlapping delay wins.
#define AUTOSYNC_PASSO   0.05   // s, resolution of the search
#define AUTOSYNC_ALCANCE 30.0   // s, searched both ways

// Pure core, tested on its own. Returns the delay in seconds that, ADDED to
// the target cues, best overlaps the reference; *confianca gets 0..1 (how far the
// best overlap rises above the chance level of a random offset; 0.5+ is trusted). Returns 0 with *confianca = 0
// when there is too little to decide.
double autosync_calcular(const double *refIni, const double *refFim, int nRef,
                         const double *alvoIni, const double *alvoFim, int nAlvo,
                         double *confianca);

// Starts a run around `posSeg` in the background. 0 when it cannot (no
// external subtitle loaded, no embedded text track, a run already going).
int autosync_iniciar(double posSeg);
int autosync_trabalhando(void);
// Once per frame. 1 when a run finished: *atrasoMs is the delay to apply
// (valid only when the return is 1 and *ok is 1).
int autosync_resultado(int *atrasoMs, int *ok);
#endif
