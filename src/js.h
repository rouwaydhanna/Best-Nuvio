// Tolerant JSON reading, shared.
//
// It is not a full parser and does not pretend to be: the formats here (Stremio,
// Cinemeta, Trakt) are known and shallow, and what matters is to NEVER hang on
// a missing field or unexpected type. Each function returns what it found or
// nothing, and the caller decides. This logic was born duplicated in addons.c and
// video.c; it became a module when the third consumer appeared.
#ifndef NV_JS_H
#define NV_JS_H
#include <stddef.h>

// End of the object/array that begins at `p` (which points to '{' or '['),
// respecting quotes and escapes.
const char *js_fim(const char *p);

// Text value of "chave" within [ini,fim). 1 if found. Decodes Unicode
// escapes; line breaks become a space in the default version.
int js_texto(const char *ini, const char *fim, const char *chave,
             char *dst, size_t tam);
// Same as js_texto, but preserves \n for the addon's multi-line descriptions.
int js_texto_linhas(const char *ini, const char *fim, const char *chave,
                    char *dst, size_t tam);

// Number of "chave". Requires the character after the key to be a digit/sign,
// which avoids matching an OBJECT of the same name — the real case is
// {"currentTime":{"currentTime":8580}}, where the first occurrence gives 0.
double js_num(const char *ini, const char *fim, const char *chave, double padrao);

// First element of the array named `chave`; NULL if there is none. Advance with
// js_prox.
const char *js_array(const char *ini, const char *fim, const char *chave);

// Next element of the array from the end of the previous one; NULL at the end.
const char *js_prox(const char *fimAnterior);

// First element of an array that is the ROOT of the document. Every Supabase
// RPC answers `[{...},{...}]` with no key around it, and js_array — which
// searches by name — has nothing to search for there. Advance with js_prox.
const char *js_raiz_array(const char *corpo);

// Copies the value of `chave` as RAW JSON TEXT, with the braces and brackets.
// It exists for the credentials' `credential_json`: the app passes that object
// on to the server without interpreting it, and rebuilding it field by field would lose everything
// this version of the app does not know about. 1 if found and it fit.
int js_bruto(const char *ini, const char *fim, const char *chave,
             char *dst, size_t tam);

// ISO-8601 instant from inside a JSON, in ms since the epoch. 0 when it cannot
// be read. Accepts "2026-09-04T18:52:07.123456+00:00", the same with "Z", and
// "2026-09-04 18:52:07".
//
// UTC ONLY, and on purpose: it is what Postgres and Trakt return, and the device
// may have the right clock and the wrong time zone. What matters is comparing
// instants with each other, not showing local time.
//
// It was born private in syncprog.c (last_watched/updated_at). It became shared
// when the second consumer appeared: the `paused_at` of Trakt's /sync/playback,
// which is what orders the "Continue watching" row when the two sources talk
// about the same title. Two copies of a date parser diverge — and they
// diverge silently, because the symptom is a wrong ORDER, not an error.
long long js_ms_iso(const char *s);

// Text value of a ROOT key of the document, ignoring the inner ones.
//
// WHY js_texto IS NOT ENOUGH. It scans the text and stops at the FIRST occurrence
// of the key, which is right in the shallow documents it was born for and wrong
// whenever the same key exists nested. Two real cases, both with
// silent symptoms:
//   - Stremio manifest: there is an "id" inside catalogs[] and behaviorHints. If
//     the addon's author puts "catalogs" before "id", the raw reading returns the id
//     of a CATALOG as if it were the addon's — and from then on
//     addons_base_por_id never finds the addon.
//   - TMDB /tv response: "name" appears in created_by[], genres[],
//     networks[], seasons[] and production_companies[], and the first ones come BEFORE
//     the root "name" in the order TMDB emits. The raw reading would return a
//     GENRE in place of the series title.
//
// It walks the depth-1 keys, which are the only ones outside any inner { } or
// [ ]. It is not a parser: it respects quotes and escapes and nothing more.
// 1 when found and it fit. A value that is not a string returns 0.
int js_texto_raiz(const char *corpo, const char *chave, char *dst, size_t tam);
// The same, for an object that is not the whole document: reads the depth-1
// keys of the first '{' in [ini,fim). It is the right reader for the "name"
// of a catalog inside catalogs[] — js_texto(p, f, "name") returns the
// first "name" it finds in the range, and if the object writes `extra` before
// `name` (Bingecat does) the first one is the name of an EXTRA. `fim` NULL
// means "up to the end of the string".
int js_texto_raiz_em(const char *ini, const char *fim, const char *chave,
                     char *dst, size_t tam);

#endif
