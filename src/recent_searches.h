// RECENT SEARCHES on the Search screen (owner, 22/09/2026: "we have to save the
// latest searches on the search page to make things easier").
//
// Why it exists: on the grid keyboard each letter costs ~5 D-pad taps, so
// "stranger things" is ~80 taps. Redoing the same search tomorrow must cost
// ONE tap (right + OK), not 80.
//
// RULES, and each one has its why:
//   - PER PROFILE (buscas-p<N>.txt; buscas.txt for profile <= 0), like
//     fileirasui-p<N>.txt and bibliotecaui-p<N>.txt: what the child searched for does not
//     appear on the parent's screen, and vice versa.
//   - AT MOST RECENT_SEARCHES_MAX (10), MOST RECENT FIRST: 10 pills of ~200 px
//     fit in 3 rows in the 1300 px strip to the right of the keyboard; more than that
//     would push the "Limpar" off screen and turn into a dead archive.
//   - NO DUPLICATES: a repeated term MOVES UP to the top. The comparison ignores case
//     and spaces at the ends ("Matrix " == "matrix"), because the on-screen keyboard and
//     the physical one produce the same search with different spellings.
//   - ONLY TERMS WITH >= 2 CHARACTERS (after trimming), the same yardstick as
//     refilter() in search.c: with one letter the search does not even run.
//   - DOES NOT GO UP TO THE ACCOUNT: it is history of THIS device. But logging out of the account
//     erases it (recent_searches_forget, called by sync_forget_user), otherwise the
//     next person would see what the previous one searched for.
//
// Who decides WHEN a search "was done" is search.c, not this module: here there
// is only the list and the disk. Nothing here is called from a worker thread.
#ifndef NV_RECENT_SEARCHES_H
#define NV_RECENT_SEARCHES_H

#define RECENT_SEARCHES_MAX   10
#define RECENT_SEARCHES_TERM 48   // = BU_MAX_QUERY de search.c (47 bytes + NUL)

// How many terms the ACTIVE profile has. Reloads from disk by itself when
// profiles_active() changed since the last read.
int         recent_searches_n(void);
// Term i (0 = most recent), or "" out of range. Pointer valid until the
// next call that changes the list.
const char *recent_searches_term(int i);
// Records a search done. Returns 1 if the term went in (or moved up), 0 if it was
// refused (too short). Writes to disk immediately.
int         recent_searches_register(const char *term);
// Removes term i from the active profile. Writes immediately.
void        recent_searches_remove(int i);
// Removes all terms of the active profile (deletes the file).
void        recent_searches_clear(void);
// Logout: deletes the file of ALL profiles (0..16) and the in-memory list.
void        recent_searches_forget(void);

#endif
