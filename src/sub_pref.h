#ifndef NV_SUB_PREF_H
#define NV_SUB_PREF_H
// SUBTITLE CHOICE REMEMBERED PER TITLE (Better Nuvio 1.6 legpref). When the
// viewer picks a subtitle language (or turns subtitles off) on a title, that
// choice wins over the global "Subtitle language" the next time the same
// title (or another episode of the same series) plays. Per profile, this TV
// only: legpref-p<N>.txt.
void sub_pref_load(int profile);
// The remembered language code for this title ("en", "pt-br", "none" = off),
// or NULL when nothing was chosen. Episode ids ("tt123:1:2") use the series id.
const char *sub_pref_of_title(const char *imdb);
void sub_pref_store(const char *imdb, const char *lang);
#endif
