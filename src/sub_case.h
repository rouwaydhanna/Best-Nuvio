// SUBTITLES IN ALL CAPS, rewritten the way people write (American TV captions often
// come like that: "PHIL, WHERE'S THE CAR?" -> "Phil, where's the car?").
// English only: other languages have rules this does not know (German nouns).
// Only letters change case, so a text never gets longer. No SDL, no threads.
#ifndef NV_SUB_CASE_H
#define NV_SUB_CASE_H
#include <stddef.h>

// What a track looks like, added up line by line: a window of two shouted lines is
// not proof, so the counts of the windows before it are kept by the caller.
typedef struct { int upper, lower, words, english; } SubCaseCount;
// `ass`: the text has {codes} and \N in it.
void sub_case_count(SubCaseCount *c, const char *text, int ass);
int sub_case_all_caps(const SubCaseCount *c);

// Where the sentence is, carried from one line of the film to the next. Zeroed = start.
typedef struct { int going, titled; double end; char before[16]; } SubCaseState;
// Rewrites one cue in place. `start`/`end` are its times: after a pause a new sentence
// begins. `names` = sub_case_names' result, or NULL.
void sub_case_fix(SubCaseState *st, char *text, int ass, double start, double end, const char *names);

// The words of the characters' names worth a capital, from their roles as TMDB writes
// them ("Phil Dunphy\nWaitress #2" -> " phil dunphy "). Returns how many.
int sub_case_names(const char *roles, char *out, size_t cap);
// Gives those names their capital in a text already rewritten without them.
void sub_case_name_again(char *text, const char *names);
#endif
