// STUB of tex_cache for tests/home.sh, which links home.c without SDL or GL.
//
// art_hero_of_item (home.c) asks the cache whether the episode's still failed
// and what its width is. In 226af57 the link passed without this: -dead_strip
// took the full-screen branch away. With the source choice going to
// hero_art_url_highlight (22/09), `-Wl,-why_live,_arte_hero_do_item` shows the
// function alive via art_by_identity <- main, and the link broke on
// _tex_falhou/_tex_largura_fonte before the test ran a case — which
// hid its deliberate failure (nRows == 17). "Nothing failed, width
// unknown" is the state of a cache that has not yet seen the url.
#include <string.h>
// tex_failed / tex_width_source: home_layout.c has its own (the poster
// "poster-falhou" case), so only tex_aspect lives here now.
float tex_aspect(const char *path_str) {
  if (path_str && strstr(path_str, "cover.webp")) return 16.0f / 9.0f;
  if (path_str && strstr(path_str, "theme.webp")) return 2.0f / 3.0f;
  return 0.0f;
}
