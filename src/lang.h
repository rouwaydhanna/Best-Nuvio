// Interface language.
//
// WHY THE TRANSLATION LIVES IN THE TEXT LAYER, and not in each screen: all
// text that reaches the screen goes through text.c. Translating there is ONE
// point; translating at the source would be ~400 places, and the next text
// written by someone who doesn't know this rule would be born outside the
// system. The cost of this choice is measured in i18n(): one binary search per
// drawn line, and the lines are already cached by text.c.
//
// THE CODE IS WRITTEN IN ENGLISH (since 1.6.31) and lang_tab_pt.h gives the
// Portuguese for the Portuguese interface. The older lang_tab.h, keyed by
// Portuguese, still translates texts that remain Portuguese in the code (and
// Portuguese data) when the interface is English. History of that table:
// THE KEY WAS PORTUGUESE ITSELF. There is no symbol catalog ("home.title"),
// because Portuguese is already written all over the codebase and replacing
// everything with symbols was the refactoring that would have prevented this
// from existing. Accepted and known consequence: a DYNAMIC text that happens to
// be identical to a key is also translated — a movie named exactly "Fontes"
// would become "Sources". No catalog title collides with today's keys; if one
// ever does, the way out is to remove the key from the table, not to translate
// at the source.
//
// WHAT DOES NOT GO THROUGH HERE: text assembled with snprintf ("Temporada %d").
// The final string never matches a key. Those stay in Portuguese until they are
// handled one by one, and the list of them is in FERRAMENTAS.md.
#ifndef NV_LANG_H
#define NV_LANG_H

// Returns `s` translated into the interface language when a table has it;
// otherwise returns `s` itself. Never returns NULL if `s` is not NULL, and the
// returned pointer lives as long as the program (static table).
const char *i18n(const char *s);

// Survey of the strings that REALLY reach the screen, to build the table
// without guessing. Enabled by environment:
//     NUVIO_TEXTO_DUMP=/tmp/textos.txt bash tools/mac.sh
// Each new string is appended once. Without the variable it costs nothing
// beyond a null pointer test.
void lang_register(const char *s);

#endif
