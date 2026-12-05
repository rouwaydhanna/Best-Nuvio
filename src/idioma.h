// Interface language.
//
// WHY THE TRANSLATION LIVES IN THE TEXT LAYER, and not in each screen: all
// text that reaches the screen goes through text.c. Translating there is ONE
// point; translating at the source would be ~400 places, and the next text
// written by someone who doesn't know this rule would be born outside the
// system. The cost of this choice is measured in i18n(): one binary search per
// drawn line, and the lines are already cached by text.c.
//
// THE KEY IS PORTUGUESE ITSELF. There is no symbol catalog ("home.title"),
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
#ifndef NV_IDIOMA_H
#define NV_IDIOMA_H

// Returns `s` translated when the language is English and the key exists;
// otherwise returns `s` itself. Never returns NULL if `s` is not NULL, and the
// returned pointer lives as long as the program (static table).
const char *i18n(const char *s);

// Survey of the strings that REALLY reach the screen, to build the table
// without guessing. Enabled by environment:
//     NUVIO_TEXTO_DUMP=/tmp/textos.txt bash tools/mac.sh
// Each new string is appended once. Without the variable it costs nothing
// beyond a null pointer test.
void idioma_registrar(const char *s);

#endif
