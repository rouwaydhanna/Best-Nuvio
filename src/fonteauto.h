// THE AUTOMATIC SOURCE QUEUE AND ONE-AT-A-TIME VERIFICATION — issue #130.
//
// The report: "after playing Special Ops: Lioness once, the TorBox panel
// shows 6 different Lioness files loaded". It was not the player: it was
// streams.c's verification, which checked the candidates IN PARALLEL (4 threads,
// up to 8 candidates). Checking a debrid source is not just asking: the GET with
// Range on the AIOStreams link makes AIOStreams add the torrent to TorBox,
// and our own resolver (debrid.c) does createtorrent. Each candidate
// checked becomes a file in the panel and a call against the monthly quota — even those
// that were never going to play, because the first one already served.
//
// Only the RULE lives here, with no network, no SDL and no list of streams: who
// builds the queue and in what order, and the guarantee that verification stops at the
// first one that serves. streams.c wires this to the network; tests/fonteauto.c counts the
// URLs touched with no network at all.
#ifndef NV_FONTEAUTO_H
#define NV_FONTEAUTO_H

// The two "Fonte automatica" (Automatic source) modes in Settings. The INDEX is what is saved in
// ajustes.txt (fonteAutoLocal): do not reorder.
//   MELHOR   = the owner's scoring rule (MP4 4K DV > 4K > DV > height),
//              checking in series until one that serves is found.
//   PRIMEIRA = the first of the list, in the ORDER THE ADDON SENT, and only it. It is
//              Nuvio's "Auto-play first source": whoever filters and sorts in
//              AIOStreams has already decided, and checking the others only burns quota.
enum { FONTEAUTO_MELHOR = 0, FONTEAUTO_PRIMEIRA = 1 };

// Builds into `fila` (capacity `max`) the candidates in the order they should be
// tried and returns how many went in.
//   total      size of the streams list
//   preferida  index remembered by fontepref (-1 = none); goes FIRST
//   pontos     score of each source (MELHOR mode); NULL = all equal
//   acimaTeto  1 = source above "Qualidade maxima" (Max quality) (PRIMEIRA mode: goes to
//              the end, without leaving the queue); NULL = none
//   excluida   1 = already failed in this list, does not enter; NULL = none
// On a score tie the LOWEST index stays, which is the addon's order.
int fonteauto_fila(int modo, int total, int preferida, const long *pontos,
                   const unsigned char *acimaTeto, const unsigned char *excluida,
                   int max, int *fila);

// How many candidates the mode may check in one choice. PRIMEIRA = 1 always:
// the #130 guarantee is that only the source that is going to play gets played.
int fonteauto_tentativas(int modo, int pedidas);

// WELL-SEEDED GUARD (Roro, 12/12): the score prefers MP4/DV, and once picked
// an MP4 with 4 seeders over a same-quality MKV with hundreds. A source whose
// seeders are far below the best-seeded source of its group drops just below
// the lowest well-seeded source of that group, so the preference still decides
// among sources that are all well seeded.
//   grupo    sources compare only inside the same group (streams.c: resolution
//            band + above the cap + not cached); < 0 = no seeder count, left alone
//   seeders  seeder count of each source
//   pontos   the scores, changed in place
// Well seeded = at least half the group's top, or at least
// FONTEAUTO_SEMENTES_FARTAS and a quarter of the top.
#define FONTEAUTO_SEMENTES_FARTAS 100
int  fonteauto_bem_semeada(int seeders, int topo);
void fonteauto_sementes(int total, const int *grupo, const int *seeders, long *pontos);

// Checks the queue IN SERIES and STOPS at the first one that serves: verificar() is never
// called for a candidate after another one has served. *tocadas (if not
// NULL) receives how many were checked; falhou(), if not NULL, is called for
// each one that did not serve (streams.c removes it from the current list's queue, and the
// next choice does not check it again). Returns the index or -1.
typedef int  (*FonteVerificar)(int indice, void *u);
typedef void (*FonteFalhou)(int indice, void *u);
int fonteauto_primeira(const int *fila, int n, FonteVerificar verificar,
                       FonteFalhou falhou, void *u, int *tocadas);

#endif
