#ifndef NV_AUTOSYNC_H
#define NV_AUTOSYNC_H
// AUTOMATIC SUBTITLE SYNC. Lines an addon subtitle up with a REFERENCE whose
// timing is known to match this video: a text subtitle embedded in the file
// (its cues come from the official extractor service, as media time), or an
// addon subtitle made for this exact release (release-name match), in any
// language: speech is on screen at the same moments whatever the language.
// The target's cues are slid (and, for a subtitle made for another frame rate,
// stretched) against the reference and the best-overlapping map wins.
#define AUTOSYNC_STEP   0.05   // s, resolution of the search
#define AUTOSYNC_REACH 30.0   // s, searched both ways
#define AUTOSYNC_RELIABLE 0.5  // confidence needed to apply a result

// Pure core, tested on its own. Returns the delay in seconds that, ADDED to
// the target cues, best overlaps the reference; *confianca gets 0..1 (how far the
// best overlap rises above the chance level of a random offset; 0.5+ is trusted). Returns 0 with *confianca = 0
// when there is too little to decide.
double autosync_compute(const double *refIni, const double *refEnd, int nRef,
                         const double *targetIni, const double *targetEnd, int nTarget,
                         double *confidence);

// The same search, also trying the usual frame-rate ratios (23.976/24/25 fps):
// media time = target time * escala + atraso. Scale 1 wins unless another one
// is clearly better. Returns 1 when the map is trusted (confianca >= 0.5).
typedef struct { double scale, lag, confidence; } AutosyncMap;
int autosync_map(const double *refIni, const double *refEnd, int nRef,
                    const double *targetIni, const double *targetEnd, int nTarget,
                    AutosyncMap *m);

// PIECES (alass-style split alignment). A subtitle made for another cut of the
// film (a scene added or removed, ad breaks of a TV rip) is in sync in one part
// and off by seconds in the next: no single shift fits. The map then has
// pieces: from player time u (= media time - base delay) inicio[k] on, extra[k]
// seconds more are added. Piece 0 (before inicio[0]) adds nothing.
#define AUTOSYNC_MAX_PIECES 8
#define AUTOSYNC_PIECE_REACH 90.0  // s, how far one piece may move from the base
#define AUTOSYNC_PIECE_COST   6.0   // s of extra overlap a new piece must win
typedef struct {
  double scale, lag;           // base map, as AutosyncMap
  int n;                           // pieces after the first (0 = plain map)
  double start[AUTOSYNC_MAX_PIECES], extra[AUTOSYNC_MAX_PIECES];
  double confidence;
} AutosyncPieces;
// Media time of a target (file) time under the map.
double autosync_pieces_media(const AutosyncPieces *p, double tFile);
// File time of a player (media) time under the map: what the renderer asks.
double autosync_pieces_file(const AutosyncPieces *p, double tMedia);
// Starts from the map *p (its scale, base delay and pieces) and lets each run
// of target lines move by up to AUTOSYNC_PIECE_REACH where the reference shows
// that it fits better, paying AUTOSYNC_PIECE_COST per new piece. Lines whose
// media time ends before fixedUntil keep their current timing (already checked).
// Rewrites *p with the result (base delay and pieces) and its confidence
// (same scale as autosync_compute, over the lines the reference covers).
// Returns 1 when the result is trusted.
int autosync_pieces(const double *refIni, const double *refEnd, int nRef,
                   const double *targetIni, const double *targetEnd, int nTarget,
                   double fixedUntil, AutosyncPieces *p);

// --- background job ---------------------------------------------------------
// CONSENSUS (no reference at all): the other subtitles of the title are each
// lined up with the one on screen. When most of them agree on one map and the
// one on screen is the odd one out, it moves to theirs.
enum { AS_REF_EMBEDDED = 1, AS_REF_ADDON = 2, AS_REF_CONSENSUS = 3 };
#define AUTOSYNC_MAX_REF  6   // consensus uses up to 6 other subtitles
#define AUTOSYNC_MAX_TARGET 8
typedef struct {
  int kind;            // AS_REF_*
  char url[4096];      // video URL (embedded) or subtitle URL (addon)
  char cab[2048];      // addon subtitle request headers, one per line
  int ordinal;         // embedded: Matroska track ordinal
  int number;          // embedded: Matroska TrackNumber (0 = unknown), preferred by the service
} AutosyncRef;
typedef struct {
  int idx_;          // caller's subtitle index, echoed back in the result
  char url[4096];      // "" = the subtitle already loaded in the player
  char cab[2048];
} AutosyncTarget;
typedef struct {
  int ok, idx_, delayMs, kindRef;
  double scale, confidence;
  AutosyncPieces pieces;   // full map (pecas.atraso == delayMs / 1000)
  double checkedUntil;   // media time up to which the reference was compared
  int votes;             // consensus: subtitles that agreed
  int check;       // 1 = result of autosync_start_check
} AutosyncResult;

// Tries the references in order until one has enough cues, then the targets
// in order until one maps with confidence (the first target is normally the
// subtitle on screen; the others are fallbacks of the same language). 0 when a
// run is already going or there is nothing to do.
int autosync_start_job(double posSec, const AutosyncRef *refs, int nRefs,
                         const AutosyncTarget *targets, int nTargets);
// FOLLOW-UP CHECK later in the film (embedded reference only): the subtitle on
// screen, under its current map *atual, is compared with the embedded window
// around posSec; lines before fixedUntil keep their timing. A cut or ad break
// since the last check becomes a new piece from there on. Result as above.
int autosync_start_check(double posSec, const AutosyncRef *ref,
                                 const AutosyncPieces *current, double fixedUntil);
int autosync_working(void);
// Once per frame. 1 when a run finished (fills *r; r->ok says if it is usable).
int autosync_result(AutosyncResult *r);
// Drops the result of the run in flight (new subtitle, new video).
void autosync_cancel(void);
#endif
