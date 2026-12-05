// STUB of tex_cache for tests/home.sh, which links home.c without SDL or GL.
//
// arte_hero_do_item (home.c) asks the cache whether the episode's still failed
// and what its width is. In 226af57 the link passed without this: -dead_strip
// took the full-screen branch away. With the source choice going to
// artehero_url_destaque (22/09), `-Wl,-why_live,_arte_hero_do_item` shows the
// function alive via arte_por_identidade <- main, and the link broke on
// _tex_falhou/_tex_largura_fonte before the test ran a case — which
// hid its deliberate failure (nFileiras == 17). "Nothing failed, width
// unknown" is the state of a cache that has not yet seen the url.
#include <string.h>
int tex_falhou(const char *caminho) { (void)caminho; return 0; }
int tex_largura_fonte(const char *caminho) { (void)caminho; return 0; }
float tex_aspecto(const char *caminho) {
  if (caminho && strstr(caminho, "cover.webp")) return 16.0f / 9.0f;
  if (caminho && strstr(caminho, "theme.webp")) return 2.0f / 3.0f;
  return 0.0f;
}
