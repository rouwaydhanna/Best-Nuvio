// Exercises the three embedded families and the switch with an already-filled
// cache. Compiled with text.c in the same TU to check the REAL family opened by
// FreeType, instead of only testing the index stored in Settings.
#include <assert.h>
#include <string.h>
#include "../src/text.c"

const char *i18n(const char *s) { return s; }
void milestone(const char *name_str) { (void)name_str; }
void gfx_tex_forget(GLuint tex) { (void)tex; }
void gfx_rect(GfxRect r, GLuint tex, GfxMode mode, float focus,
              float parx, float pary, float radius,
              float cr, float cg, float cb, float ca) {
  (void)r; (void)tex; (void)mode; (void)focus; (void)parx; (void)pary;
  (void)radius; (void)cr; (void)cg; (void)cb; (void)ca;
}

int main(void) {
  assert(SDL_Init(0) == 0);
  assert(txt_set_source_app(1));
  assert(txt_start("deploy/app", 1));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_BODY]), "DM Sans"));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_DET_BUTTON]), "DM Sans"));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_COND_CW_TITLE]), "Roboto Condensed"));
  assert(strstr(TTF_FontFaceFamilyName(
      sourceSubtitleOf(TXT_SUB_100, "Subtitle", TXT_FAMILY_INTER, 0)), "Inter"));

  cache[0].busy = 1; // texture 0: validates invalidation without needing GL
  assert(txt_set_source_app(2));
  assert(!cache[0].busy);
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_BODY]), "Open Sans"));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_DET_BUTTON]), "Open Sans"));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_COND_DET_SIN]), "Roboto Condensed"));
  assert(strstr(TTF_FontFaceFamilyName(
      sourceSubtitleOf(TXT_SUB_100, "Subtitle", TXT_FAMILY_INTER, 0)), "Inter"));

  assert(!txt_set_source_app(9));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_BODY]), "Open Sans"));
  assert(txt_set_source_app(0));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_BODY]), "Inter Display"));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_DET_BUTTON]), "Inter Display"));
  assert(strstr(TTF_FontFaceFamilyName(sources[TXT_COND_PANEL_ITEM]), "Roboto Condensed"));
  {
    int widthApp = 0, widthEditorial = 0;
    assert(TTF_SizeUTF8(sources[TXT_CW_TITLE], "Continue Watching", &widthApp, NULL) == 0);
    assert(TTF_SizeUTF8(sources[TXT_COND_CW_TITLE], "Continue Watching", &widthEditorial, NULL) == 0);
    assert(widthEditorial < widthApp * 0.95f);
  }
  // The interface family keeps the references' compact width.
  {
    TTF_Font *common = TTF_OpenFont("deploy/app/fonts/Inter-Medium.ttf", 28);
    int wide = 0, compact = 0;
    assert(common);
    assert(TTF_SizeUTF8(common, "Continue Watching", &wide, NULL) == 0);
    assert(TTF_SizeUTF8(sources[TXT_CW_TITLE], "Continue Watching", &compact, NULL) == 0);
    assert(compact < wide * 0.96f);
    TTF_CloseFont(common);
  }
  txt_end();
  SDL_Quit();
  return 0;
}
