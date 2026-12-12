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
// first one that serves. streams.c wires this to the network; tests/auto_source.c counts the
// URLs touched with no network at all.
#ifndef NV_AUTO_SOURCE_H
#define NV_AUTO_SOURCE_H

// The two "Fonte automatica" (Automatic source) modes in Settings. The INDEX is what is saved in
// ajustes.txt (fonteAutoLocal): do not reorder.
//   MELHOR   = the owner's scoring rule (MP4 4K DV > 4K > DV > height),
//              checking in series until one that serves is found.
//   PRIMEIRA = the first of the list, in the ORDER THE ADDON SENT, and only it. It is
//              Nuvio's "Auto-play first source": whoever filters and sorts in
//              AIOStreams has already decided, and checking the others only burns quota.
enum { AUTO_SOURCE_BEST = 0, AUTO_SOURCE_FIRST = 1 };

// Builds into `fila` (capacity `max`) the candidates in the order they should be
// tried and returns how many went in.
//   total      size of the streams list
//   preferida  index remembered by fontepref (-1 = none); goes FIRST
//   pontos     score of each source (MELHOR mode); NULL = all equal
//   aboveCeiling  1 = source above "Qualidade maxima" (Max quality) (PRIMEIRA mode: goes to
//              the end, without leaving the queue); NULL = none
//   excluida   1 = already failed in this list, does not enter; NULL = none
// On a score tie the LOWEST index stays, which is the addon's order.
int auto_source_queue(int mode, int total, int preferred, const long *points,
                   const unsigned char *aboveCeiling, const unsigned char *deleted,
                   int max, int *queue);

// How many candidates the mode may check in one choice. PRIMEIRA = 1 always:
// the #130 guarantee is that only the source that is going to play gets played.
int auto_source_attempts(int mode, int requested);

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
// AUTO_SOURCE_SEEDS_PLENTY and a quarter of the top.
#define AUTO_SOURCE_SEEDS_PLENTY 100
int  auto_source_well_seeded(int seeders, int top);
void auto_source_seeds(int total, const int *group2, const int *seeders, long *points);

// Checks the queue IN SERIES and STOPS at the first one that serves: verify() is never
// called for a candidate after another one has served. *tocadas (if not
// NULL) receives how many were checked; failed(), if not NULL, is called for
// each one that did not serve (streams.c removes it from the current list's queue, and the
// next choice does not check it again). Returns the index or -1.
typedef int  (*SourceVerify)(int idx_, void *u);
typedef void (*SourceFailed)(int idx_, void *u);
int auto_source_first(const int *queue, int n, SourceVerify verify,
                       SourceFailed failed, void *u, int *played);

#endif
