// Update notice: version comparison, reading the GitHub JSON and
// cleaning the notes — and a capture of the card to be LOOKED AT.
//
//   bash tests/update.sh            # only the checks
//   bash tests/update.sh /tmp/x.bmp # and the capture
//
// Includes the .c on purpose: the parse functions are static, and exposing them only
// for the test would be extra API. The .sh compiles everything EXCEPT src/update.c.
#define NV_VERSION "1.0.53"
#include "../src/update.c"
#include "tex_cache.h"
#include <SDL2/SDL_image.h>
#include <assert.h>

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); printf("\n"); } } while (0)

static char *readFile(const char *name_str) {
  FILE *f = fopen(name_str, "rb"); long n; char *s;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  s = malloc((size_t)n + 1); fread(s, 1, (size_t)n, f); s[n] = 0; fclose(f);
  return s;
}

int main(int argc, char **argv) {
  CHECK(moreNew("1.0.54", "1.0.53"), "1.0.54 > 1.0.53");
  CHECK(!moreNew("1.0.53", "1.0.53"), "equal isn't newer");
  CHECK(!moreNew("1.0.52", "1.0.53"), "1.0.52 isn't newer");
  CHECK(moreNew("1.1.0", "1.0.99"), "1.1.0 > 1.0.99");
  CHECK(moreNew("2.0", "1.9.9"), "2.0 > 1.9.9");
  CHECK(moreNew("1.0.53", "dev"), "any tag is newer than dev");

  { char tag[48] = "", body[8192] = "";
    char *j = readFile("tests/update_latest.json");
    CHECK(j != NULL, "fixture tests/update_latest.json");
    if (j) {
      CHECK(textJson(j, "tag_name", tag, sizeof tag), "tag_name");
      CHECK(tag[0] == 'v', "tag starts with v: %s", tag);
      CHECK(textJson(j, "body", body, sizeof body), "body");
      CHECK(strchr(body, '\n') != NULL, "body has real line breaks");
      CHECK(strstr(body, "\\n") == NULL, "body without a literal \\n");
      clearRatings(body, ratings, sizeof ratings);
      printf("--- notas limpas ---\n%s--------------------\n", ratings);
      CHECK(strstr(ratings, "\001Fixed") != NULL || strstr(ratings, "\001Added") != NULL, "section became \\x01");
      CHECK(strstr(ratings, "\xe2\x80\xa2 ") != NULL, "item became a bullet");
      CHECK(strstr(ratings, "**") == NULL, "no markdown bold");
      CHECK(strstr(ratings, "Notes") == NULL, "secao Notes cortada");
      CHECK(strstr(ratings, ".wgt") == NULL, "rodape de instalacao cortado");
      // THE RIGHT ASSET AMONG TWO. The release carries .wgt AND .ipk, and the .wgt comes
      // FIRST in the JSON — which is exactly the case where looking for the first
      // occurrence of the key (what textJson does) would download the Samsung package
      // to install on an LG. The suffix decides.
      // The fixture is a REAL release (v1.0.52), from when there was only ONE .ipk.
      // That is why the result depends on the variant: the normal build finds its
      // asset; the big-cache one does NOT find it, and not finding it is the right behavior
      // — a release without the variant's asset must not install anything.
      { char url[512], hash[80];
        int found = findIpk(j, url, sizeof url, hash, sizeof hash, AT_SUFFIX);
#ifdef NV_TEX_MB_FIXED
        CHECK(!found, "highcache build doesn't accept a release with only the normal .ipk");
        CHECK(url[0] == 0, "e a url fica vazia");
#else
        CHECK(found, "achou um .ipk nos assets");
        CHECK(strstr(url, ".ipk") != NULL && strstr(url, ".wgt") == NULL,
                "and the .ipk, not the .wgt: [%s]", url);
        CHECK(!strncmp(url, "https://", 8), "url absoluta: [%s]", url);
#endif
      }
      free(j);
    } }

  // The published notes are the text the TV will actually display. Checking the
  // current release here avoids shipping an empty body, a truncated one or one with sections
  // corrupted by the card's parser.
  { char body[8192] = "";
    char url[512] = "", hash[80] = "", tag[48] = "";
    char *j = readFile("lab-catalog/releases/latest.json");
    CHECK(j != NULL, "release atual no catálogo");
    if (j) {
      CHECK(textJson(j, "tag_name", tag, sizeof tag), "current release tag");
      CHECK(tag[0] == 'v' && tag[1] >= '0' && tag[1] <= '9', "published version: %s", tag);
      CHECK(textJson(j, "body", body, sizeof body), "current release body");
      clearRatings(body, ratings, sizeof ratings);
      // Whatever the release says, the card has its sections and its last item
      // whole: the text of the notes changes at every release.
      { const char *last = strrchr(ratings, '\001'), *item = strstr(ratings, "\xe2\x80\xa2 ");
        size_t n = strlen(ratings);
        CHECK(last != NULL, "the notes have sections");
        CHECK(item != NULL, "the notes have items");
        CHECK(n > 40 && n < sizeof ratings - 1, "notes neither empty nor cut: %zu bytes", n); }
      CHECK(findIpk(j, url, sizeof url, hash, sizeof hash, AT_SUFFIX), "current release IPK found");
      CHECK(strstr(url, tag + 1) != NULL && strstr(url, AT_SUFFIX) != NULL, "URL of the current IPK: %s", url);
      CHECK(strlen(hash) == 64, "SHA-256 do IPK atual: %s", hash);
      free(j);
    } }

  // With no asset at all there is nothing to install, and that is NOT an error: a
  // source-code-only release, or a target that does not install.
  { char url[64], hash[80];
    CHECK(!findIpk("{\"assets\":[]}", url, sizeof url, hash, sizeof hash, AT_SUFFIX),
            "no attachment returns 0");
    CHECK(url[0] == 0, "e a url fica vazia");
    CHECK(!findIpk("{\"assets\":[{\"browser_download_url\":\"https://x/y.wgt\"}]}",
                      url, sizeof url, hash, sizeof hash, AT_SUFFIX), "so .wgt tambem devolve 0"); }

  // THE RIGHT ASSET'S DIGEST. Without it the Homebrew Channel installer refuses
  // with "Invalid file checksum", and the .wgt's digest (which comes BEFORE in the JSON)
  // would be the easy mistake to make.
  { char url[128], hash[80];
    const char *j =
      "{\"assets\":["
      "{\"digest\":\"sha256:aaaa\",\"browser_download_url\":\"https://x/a.wgt\"},"
      "{\"digest\":\"sha256:bbbb\",\"browser_download_url\":\"https://x/b_arm.ipk\"}]}";
    { int found = findIpk(j, url, sizeof url, hash, sizeof hash, AT_SUFFIX);
#ifdef NV_TEX_MB_FIXED
      CHECK(!found, "no highcache attachment, doesn't install"); }
#else
      CHECK(found, "achou o ipk");
      CHECK(!strcmp(url, "https://x/b_arm.ipk"), "url do ipk: [%s]", url);
      CHECK(!strcmp(hash, "bbbb"), "digest of the SAME attachment, without the prefix: [%s]", hash); }
#endif
  }

  // THE RIGHT VARIANT AMONG THE THREE ASSETS, IN GITHUB'S REAL ORDER.
  //
  // This case is the defect of 18/09: findIpk returned the first ".ipk", and
  // GitHub orders assets alphabetically, where "_arm-highcache.ipk" comes
  // BEFORE "_arm.ipk" because '-' is less than '.'. Every LG that pressed
  // "Atualizar agora" switched to the big-cache build without knowing — the package id
  // and the version are the same in both, so nothing gave the swap away.
  { char url[160], hash[80];
    const char *j =
      "{\"assets\":["
      "{\"digest\":\"sha256:1111\",\"browser_download_url\":\"https://x/NuvioTV-1.1.3-tizen.wgt\"},"
      "{\"digest\":\"sha256:2222\",\"browser_download_url\":\"https://x/space.nuvio_1.1.3_arm-highcache.ipk\"},"
      "{\"digest\":\"sha256:3333\",\"browser_download_url\":\"https://x/space.nuvio_1.1.3_arm.ipk\"}]}";
    CHECK(findIpk(j, url, sizeof url, hash, sizeof hash, AT_SUFFIX), "found the variant's attachment");
    CHECK(strstr(url, AT_SUFFIX) != NULL, "e o sufixo desta build (%s): [%s]", AT_SUFFIX, url);
#ifdef NV_TEX_MB_FIXED
    CHECK(!strcmp(hash, "2222"), "digest do anexo highcache: [%s]", hash);
#else
    CHECK(strstr(url, "highcache") == NULL, "normal build does NOT take the highcache one: [%s]", url);
    CHECK(!strcmp(hash, "3333"), "digest do anexo normal: [%s]", hash);
#endif
  }

  // THE NAMES OF RELEASES 1.3.1/1.3.2 ("NuvioTV-1.3.2-webos.ipk"): the normal LG
  // went two versions without a button because "-webos.ipk" does not end in "_arm.ipk".
  // Now both names are valid, and the normal one still does not pick the highcache.
  { char url[160], hash[80];
    const char *j =
      "{\"assets\":["
      "{\"digest\":\"sha256:aaaa\",\"browser_download_url\":\"https://x/NuvioTV-1.3.2-tizen.wgt\"},"
      "{\"digest\":\"sha256:bbbb\",\"browser_download_url\":\"https://x/NuvioTV-1.3.2-webos-highcache.ipk\"},"
      "{\"digest\":\"sha256:cccc\",\"browser_download_url\":\"https://x/NuvioTV-1.3.2-webos.ipk\"}]}";
    CHECK(findIpk(j, url, sizeof url, hash, sizeof hash, AT_SUFFIX), "nome NuvioTV-*-webos: achou a variante");
#ifdef NV_TEX_MB_FIXED
    CHECK(!strcmp(hash, "bbbb"), "highcache by the new name: [%s]", url);
#else
    CHECK(!strcmp(hash, "cccc") && !strstr(url, "highcache"), "normal by the new name, without highcache: [%s]", url);
#endif
  }

  // RELEASE WITHOUT THIS VARIANT'S ASSET: it does not install, and that is right. Switching
  // variant silently is the defect; sending to the page is the honest way out.
  { char url[160], hash[80];
    const char *so_other =
#ifdef NV_TEX_MB_FIXED
      "{\"assets\":[{\"browser_download_url\":\"https://x/space.nuvio_1.1.3_arm.ipk\"}]}";
#else
      "{\"assets\":[{\"browser_download_url\":\"https://x/space.nuvio_1.1.3_arm-highcache.ipk\"}]}";
#endif
    CHECK(!findIpk(so_other, url, sizeof url, hash, sizeof hash, AT_SUFFIX),
            "so a outra variante devolve 0");
    CHECK(url[0] == 0, "e a url fica vazia"); }

  // JSON with various escapes
  { char d[64];
    CHECK(textJson("{\"body\":\"a\\nb \\\"c\\\" \\u00e9 d\"}", "body", d, sizeof d), "escapes");
    CHECK(!strcmp(d, "a\nb \"c\"   d"), "escapes decodificados: [%s]", d); }

  printf(failures ? "atualizacao: %d falhas\n" : "atualizacao: ok\n", failures);
  if (argc < 2 || failures) return failures ? 1 : 0;

  // captura
  { SDL_Window *w; SDL_GLContext gl; int i;
    assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
    IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
    w = SDL_CreateWindow("atualizacao", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
    assert(w); gl = SDL_GL_CreateContext(w); assert(gl);
    SDL_GL_SetSwapInterval(0);
    glViewport(0, 0, 1920, 1080);
    gfx_size_target(1920, 1080);
    assert(gfx_start());
    assert(txt_start("deploy/app", 1));
    tex_start(64);
    snprintf(tagNew, sizeof tagNew, "1.0.54");
    is_open = 1;
    for (i = 0; i < 60; i++) {
      SDL_PumpEvents(); txt_new_frame(); tex_new_frame();
      update_update(1.0f / 60.0f, SDL_GetTicks());
      glClearColor(0.025f, 0.025f, 0.03f, 1.0f); glClear(GL_COLOR_BUFFER_BIT);
      update_draw(SDL_GetTicks());
      if (i == 59) {
        unsigned char *pix = malloc(1920 * 1080 * 4); SDL_Surface *s; int y;
        glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
        s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
        for (y = 0; y < 1080; y++)
          memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
        assert(SDL_SaveBMP(s, argv[1]) == 0);
        SDL_FreeSurface(s); free(pix);
      }
      SDL_GL_SwapWindow(w);
    }
    printf("captura: %s\n", argv[1]); }
  return 0;
}
