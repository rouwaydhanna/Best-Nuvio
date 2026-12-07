#ifndef NV_AUTOSYNC_H
#define NV_AUTOSYNC_H
// AUTOMATIC SUBTITLE SYNC. Lines an addon subtitle up with a REFERENCE whose
// timing is known to match this video: a text subtitle embedded in the file
// (its cues come from the official extractor service, as media time), or an
// addon subtitle made for this exact release (release-name match), in any
// language: speech is on screen at the same moments whatever the language.
// The target's cues are slid (and, for a subtitle made for another frame rate,
// stretched) against the reference and the best-overlapping map wins.
#define AUTOSYNC_PASSO   0.05   // s, resolution of the search
#define AUTOSYNC_ALCANCE 30.0   // s, searched both ways
#define AUTOSYNC_CONFIAVEL 0.5  // confidence needed to apply a result

// Pure core, tested on its own. Returns the delay in seconds that, ADDED to
// the target cues, best overlaps the reference; *confianca gets 0..1 (how far the
// best overlap rises above the chance level of a random offset; 0.5+ is trusted). Returns 0 with *confianca = 0
// when there is too little to decide.
double autosync_calcular(const double *refIni, const double *refFim, int nRef,
                         const double *alvoIni, const double *alvoFim, int nAlvo,
                         double *confianca);

// The same search, also trying the usual frame-rate ratios (23.976/24/25 fps):
// media time = target time * escala + atraso. Scale 1 wins unless another one
// is clearly better. Returns 1 when the map is trusted (confianca >= 0.5).
typedef struct { double escala, atraso, confianca; } AutosyncMapa;
int autosync_mapear(const double *refIni, const double *refFim, int nRef,
                    const double *alvoIni, const double *alvoFim, int nAlvo,
                    AutosyncMapa *m);

// --- background job ---------------------------------------------------------
enum { AS_REF_EMBUTIDA = 1, AS_REF_ADDON = 2 };
#define AUTOSYNC_MAX_REF  3
#define AUTOSYNC_MAX_ALVO 8
typedef struct {
  int tipo;            // AS_REF_*
  char url[4096];      // video URL (embedded) or subtitle URL (addon)
  char cab[2048];      // addon subtitle request headers, one per line
  int ordinal;         // embedded: Matroska track ordinal
  int numero;          // embedded: Matroska TrackNumber (0 = unknown), preferred by the service
} AutosyncRef;
typedef struct {
  int indice;          // caller's subtitle index, echoed back in the result
  char url[4096];      // "" = the subtitle already loaded in the player
  char cab[2048];
} AutosyncAlvo;
typedef struct {
  int ok, indice, atrasoMs, tipoRef;
  double escala, confianca;
} AutosyncResultado;

// Tries the references in order until one has enough cues, then the targets
// in order until one maps with confidence (the first target is normally the
// subtitle on screen; the others are fallbacks of the same language). 0 when a
// run is already going or there is nothing to do.
int autosync_iniciar_job(double posSeg, const AutosyncRef *refs, int nRefs,
                         const AutosyncAlvo *alvos, int nAlvos);
int autosync_trabalhando(void);
// Once per frame. 1 when a run finished (fills *r; r->ok says if it is usable).
int autosync_resultado(AutosyncResultado *r);
// Drops the result of the run in flight (new subtitle, new video).
void autosync_cancelar(void);
#endif
