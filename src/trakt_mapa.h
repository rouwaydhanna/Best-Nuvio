#ifndef NV_TRAKT_MAPA_H
#define NV_TRAKT_MAPA_H
// TRAKT <-> ADDON EPISODE NUMBERING.
//
// Trakt numbers many anime as one long season (The Apothecary Diaries S1E49)
// while the addons, following TMDB, split it into seasons (S3E1). A Trakt
// card in Trakt's numbering then shows the wrong label and finds no sources.
// Same rule as the official NuvioTV app (TraktEpisodeMappingService): remap
// only when the other side lacks that exact S/E; match a unique episode title
// first, else the same position in the whole show (specials left out).
//
// trakt_mapa_para_addon: `meta` is the addon's meta object (with "videos").
// Fetches Trakt's episode list once per show (blocking; call off the UI
// thread). Returns 1 and fills *os/*oe when the numbering changes.
int trakt_mapa_para_addon(const char *imdb, int s, int e, const char *meta,
                          int *os, int *oe);
// The way back, for writes to Trakt (scrobble, mark watched). Works only for
// shows whose addon list was seen by trakt_mapa_para_addon this session;
// returns 0 (keep the numbering) otherwise. Never touches the network.
int trakt_mapa_para_trakt(const char *imdb, int s, int e, int *os, int *oe);
#endif
