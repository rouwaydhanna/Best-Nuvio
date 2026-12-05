// Full-screen art policy: each rule with the measurement that justifies it.
#include "artehero.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Double: "all art has already failed", to exercise the fallback.
__attribute__((unused)) static int falhouSempre(const char *u) { (void)u; return 1; }
__attribute__((unused)) static int falhouTmdbVirtual(const char *u) {
  return u && strstr(u, "nuvio.invalid/arte/tmdb") != NULL;   // tmdb e tmdbalt
}
// Artereserva double: "these two urls are the same file".
static const char *igualA, *igualB;
__attribute__((unused)) static int igualDuble(const char *a, const char *b) {
  return igualA && a && b && ((!strcmp(a, igualA) && !strcmp(b, igualB)) ||
                              (!strcmp(a, igualB) && !strcmp(b, igualA)));
}
__attribute__((unused)) static int falhouLogoAntiga(const char *u) {
  return u && strstr(u, "logo-old.png") != NULL;
}

__attribute__((unused)) static int resolvidaDuble(const char *u, char *s, size_t n) {
  if (!u || !strstr(u, "arte/tmdbalt/")) return 0;
  snprintf(s, n, "https://image.tmdb.org/t/p/original/abc.jpg");
  return 1;
}

static CatItem item(const char *backdrop, const char *poster, const char *imdb) {
  static CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.backdrop, sizeof c.backdrop, "%s", backdrop);
  snprintf(c.poster, sizeof c.poster, "%s", poster);
  snprintf(c.imdb, sizeof c.imdb, "%s", imdb);
  return c;
}

int main(void) {
  // SAMSUNG: NEVER `original` NOR /full/ in the background, in no source, not even in
  // High (fundoOriginal(), OOM of log 1450). tests/artehero.sh runs this
  // same file a second time with -D__EMSCRIPTEN__.
#ifdef __EMSCRIPTEN__
  { CatItem c = item("https://image.tmdb.org/t/p/w1280/abc.jpg", "", "tt7");
    int f, d;
    snprintf(c.backdropTrakt, sizeof c.backdropTrakt, "%s",
             "https://media.trakt.tv/images/movies/000/1/fanarts/medium/x.jpg.webp");
    artehero_qualidade(2);
    for (f = 0; f <= ARTEHERO_TRAKT; f++)
      for (d = 0; d <= 1; d++) {
        const char *u1 = artehero_url_fonte(&c, f);
        const char *u2 = artehero_url_destaque(&c, f, d);
        assert(!u1 || (!strstr(u1, "original") && !strstr(u1, "/full/")));
        assert(u2 && !strstr(u2, "original") && !strstr(u2, "/full/"));
      }
    c.backdropTrakt[0] = 0;
    assert(!strcmp(artehero_url_fonte(&c, ARTEHERO_TRAKT),
                   "https://nuvio.invalid/arte/trakt/medium/tt7"));
    c = item("https://images.metahub.space/background/medium/tt9/img", "", "tt9");
    assert(!strcmp(artehero_url_fonte(&c, ARTEHERO_TMDB),
                   "https://nuvio.invalid/arte/tmdb/w1280/tt9"));
    artehero_qualidade(1); }
  puts("ok  Tizen: nenhuma fonte pede original/full, nem na Alta");
  puts("artehero (tizen): tudo ok");
  return 0;
#endif

  // THE SAME IMAGE AS THE CARD (19/09): with a stored background, the hero is that
  // file — neither metahub by id, nor `original` — in default and low.
  { CatItem c = item("https://image.tmdb.org/t/p/w1280/abc.jpg", "", "tt1");
    assert(!strcmp(artehero_url(&c), "https://image.tmdb.org/t/p/w1280/abc.jpg")); }
  puts("ok  com id do IMDb e fundo do TMDB: o proprio w1280");
  { CatItem c = item("https://image.tmdb.org/t/p/w1280/abc.jpg", "", "kitsu:9");
    assert(!strcmp(artehero_url(&c), "https://image.tmdb.org/t/p/w1280/abc.jpg")); }
  puts("ok  sem tt: o proprio w1280");
  { CatItem c = item("https://image.tmdb.org/t/p/w1280/abc.jpg", "", "tt1");
    artehero_definir_falhou(falhouSempre);
    assert(!strcmp(artehero_url(&c), "https://image.tmdb.org/t/p/w1280/abc.jpg"));
    artehero_definir_falhou(NULL); }
  puts("ok  com fundo, metahub nem entra em jogo");
  { CatItem c = item("https://image.tmdb.org/t/p/w780/abc.jpg", "", "");
    assert(!strcmp(artehero_url(&c), "https://image.tmdb.org/t/p/w780/abc.jpg")); }
  puts("ok  w780 fica w780 no padrao");
  // IN HIGH, TMDB goes up to `original` and Trakt to /full/ — with the scaled
  // decode the 3840 comes out at 1920 without costing the whole.
  artehero_qualidade(2);
  { CatItem c = item("https://image.tmdb.org/t/p/w1280/abc.jpg", "", "tt1");
    assert(!strcmp(artehero_url(&c), "https://image.tmdb.org/t/p/original/abc.jpg")); }
  { CatItem c = item("https://image.tmdb.org/t/p/w780/abc.jpg", "", "");
    assert(!strcmp(artehero_url(&c), "https://image.tmdb.org/t/p/original/abc.jpg")); }
  { CatItem c = item("https://media.trakt.tv/images/shows/000/1/fanarts/medium/x.jpg.webp", "", "");
    assert(!strcmp(artehero_url(&c),
                   "https://media.trakt.tv/images/shows/000/1/fanarts/full/x.jpg.webp")); }
  artehero_qualidade(1);
  puts("ok  alta: TMDB -> original, Trakt medium -> full");
  // Metahub is already 1920 and has a single size: passes through intact.
  { const char *u = "https://images.metahub.space/background/medium/tt6723592/img";
    CatItem c = item(u, "", "tt6723592");
    assert(!strcmp(artehero_url(&c), u)); }
  puts("ok  metahub passa intacta");

  // The hero may choose a real origin already preserved in the item: catalog /
  // Cinemeta, IMDb / Metahub, TMDB or Trakt. None of them uses a generic background.
  { CatItem c = item("https://images.metahub.space/background/medium/tt1/img", "", "tt1");
    snprintf(c.backdropCatalogo, sizeof c.backdropCatalogo, "%s", "https://catalogo/bg.jpg");
    snprintf(c.backdropTmdb, sizeof c.backdropTmdb, "%s", "https://image.tmdb.org/t/p/w1280/tmdb.jpg");
    snprintf(c.backdropTrakt, sizeof c.backdropTrakt, "%s", "https://media.trakt.tv/fanart.jpg");
    assert(!strcmp(artehero_url_fonte(&c, 1), "https://catalogo/bg.jpg"));
    assert(!strcmp(artehero_url_fonte(&c, 2), "https://images.metahub.space/background/medium/tt1/img"));
    assert(!strcmp(artehero_url_fonte(&c, 3), "https://image.tmdb.org/t/p/w1280/tmdb.jpg"));
    assert(!strcmp(artehero_url_fonte(&c, 4), "https://media.trakt.tv/fanart.jpg")); }
  puts("ok  fontes reais do hero: catalogo, IMDb, TMDB e Trakt");

#ifndef __EMSCRIPTEN__
  // THE SETTING THAT DID NOTHING (22/09). A Cinemeta item as it really arrives
  // (curl on the top movies): `background` = metahub by id, and that is all. In the
  // Mac's saved catalog (~/.nuvio/catalogo-rede.bin, 285 titles) 222
  // were like that, and for all 222 the five choices gave the SAME url: TMDB and
  // Trakt returned NULL and the caller fell back to automatic.
  { const char *mh = "https://images.metahub.space/background/medium/tt0111161/img";
    CatItem c = item(mh, "https://p/poster.jpg", "tt0111161");
    snprintf(c.backdropCatalogo, sizeof c.backdropCatalogo, "%s", mh);
    const char *tm = artehero_url_fonte(&c, ARTEHERO_TMDB);
    const char *tr = artehero_url_fonte(&c, ARTEHERO_TRAKT);
    assert(tm && strcmp(tm, mh));
    assert(tr && strcmp(tr, mh));
    assert(!strcmp(tm, "https://nuvio.invalid/arte/tmdb/w1280/tt0111161"));
    assert(!strcmp(tr, "https://nuvio.invalid/arte/trakt/medium/tt0111161"));
    // THE CARD FOLLOWS THE SOURCE (before it read the raw item->backdrop): same photo as the
    // highlight with "outra arte" off.
    assert(!strcmp(artehero_url_card_fonte(&c, ARTEHERO_TMDB, 0), tm));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TMDB, 0), tm));
    assert(!strcmp(artehero_url_card_fonte(&c, ARTEHERO_AUTO, 0), mh));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_AUTO, 0), mh));
    // "OUTRA ARTE" ON: card on the catalog, highlight on another photo — and with
    // TMDB the OTHER backdrop (23/09: TMDB's default and metahub's background
    // tend to be the same photo). Without a year on the item there is no Apple search.
    { const char *alt = "https://nuvio.invalid/arte/tmdbalt/w1280/tt0111161";
    assert(!strcmp(artehero_url_card_fonte(&c, ARTEHERO_TMDB, 1), mh));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TMDB, 1), alt));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_AUTO, 1), alt));
    // The chosen source repeats the card (metahub = Cinemeta itself): skips
    // to the first other one.
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_METAHUB, 1), alt));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_CATALOGO, 1), alt));
    // With a year, Apple comes first (search by title, encoded).
    snprintf(c.meta, sizeof c.meta, "1994 · 142 min");
    snprintf(c.titulo, sizeof c.titulo, "The Shawshank Redemption");
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_AUTO, 1),
                   "https://nuvio.invalid/arte/apple/1920/tt0111161/m/1994/The%20Shawshank%20Redemption"));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_APPLE, 0),
                   "https://nuvio.invalid/arte/apple/1920/tt0111161/m/1994/The%20Shawshank%20Redemption"));
    // With the TMDB id on the item (Cinemeta's moviedb_id) the virtual one carries it
    // and the resolver skips /find.
    c.tmdb = 278; snprintf(c.tipo, sizeof c.tipo, "movie");
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TMDB, 1),
                   "https://nuvio.invalid/arte/tmdbalt/w1280/tt0111161/m278"));
    assert(!strcmp(artehero_url_fonte(&c, ARTEHERO_TMDB),
                   "https://nuvio.invalid/arte/tmdb/w1280/tt0111161/m278"));
    // THE SAME IMAGE BY BYTES: if TMDB's other one downloaded identical to the card, the
    // next one different in the order (Apple).
    igualA = "https://nuvio.invalid/arte/tmdbalt/w1280/tt0111161/m278"; igualB = mh;
    artehero_definir_igual(igualDuble);
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TMDB, 1),
                   "https://nuvio.invalid/arte/apple/1920/tt0111161/m/1994/The%20Shawshank%20Redemption"));
    artehero_definir_igual(NULL);
    // Anime only for anime: it is not.
    assert(artehero_url_fonte(&c, ARTEHERO_ANIME) == NULL);
    c.meta[0] = 0; c.titulo[0] = 0; c.tmdb = 0; c.tipo[0] = 0; }
    // With TMDB already FAILED in the cache: never stuck on a 404, and Trakt does NOT enter
    // the automatic (fanart with a banner, 23/09) — falls back to the card's art.
    artehero_definir_falhou(falhouTmdbVirtual);
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_AUTO, 1), mh));
    // Chosen by hand, Trakt still counts.
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TRAKT, 1), tr));
    assert(!strcmp(artehero_url_card_fonte(&c, ARTEHERO_TMDB, 0), mh));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TMDB, 0), mh));
    artehero_definir_falhou(falhouSempre);
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_AUTO, 1), mh));
    artehero_definir_falhou(NULL); }
  puts("ok  fonte do fundo: TMDB/Trakt virtuais pelo id; card e destaque seguem");

  // Card with a TMDB background: the `original` of the SAME file does not count as
  // "outra arte" in High — it would be the same photo, larger.
  { CatItem c = item("https://image.tmdb.org/t/p/w1280/abc.jpg", "", "tt7");
    artehero_qualidade(2);
    // With other art TMDB is the OTHER backdrop, by definition another file.
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TMDB, 1),
                   "https://nuvio.invalid/arte/tmdbalt/original/tt7"));
    // ...but if it RESOLVED to the card's photo (abc.jpg at another size), it is
    // the same photo: the next one counts. Trakt is no longer in the automatic
    // (23/09), so the next different one is IMDb/Metahub's.
    artehero_definir_resolvida(resolvidaDuble);
    { char mhc[512];
      snprintf(mhc, sizeof mhc, "%s", artehero_url_fonte(&c, ARTEHERO_METAHUB));
      assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TMDB, 1), mhc)); }
    artehero_definir_resolvida(NULL);
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_TMDB, 0),
                   "https://image.tmdb.org/t/p/original/abc.jpg"));
    assert(!strcmp(artehero_url_fonte(&c, ARTEHERO_TMDB),
                   "https://image.tmdb.org/t/p/original/abc.jpg"));
    // The card does not go up: it stays the w1280 that the catalog sized.
    assert(!strcmp(artehero_url_card_fonte(&c, ARTEHERO_TMDB, 0),
                   "https://image.tmdb.org/t/p/w1280/abc.jpg"));
    assert(!strcmp(artehero_url_card_fonte(&c, ARTEHERO_TRAKT, 0),
                   "https://nuvio.invalid/arte/trakt/medium/tt7"));
    artehero_qualidade(1); }
  puts("ok  outra arte: o original da propria foto do card nao conta");

  // Without an IMDb id there is no way to build metahub or virtual: the card's stays.
  { CatItem c = item("https://addon/bg.jpg", "", "cs:channel:globo");
    assert(artehero_url_fonte(&c, ARTEHERO_TMDB) == NULL);
    assert(artehero_url_fonte(&c, ARTEHERO_ANIME) == NULL);
    assert(!strcmp(artehero_url_card_fonte(&c, ARTEHERO_TMDB, 0), "https://addon/bg.jpg"));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_AUTO, 1), "https://addon/bg.jpg")); }
  puts("ok  sem tt: nenhuma fonte inventada, fica a do card");

  // ANIME: the anime addon's id (kitsu:) becomes the Kitsu/AniList source even without
  // tt; a tt is only anime with genre Animation AND country Japan.
  { CatItem c = item("https://addon/bg.jpg", "", "kitsu:7442");
    snprintf(c.titulo, sizeof c.titulo, "Attack on Titan");
    snprintf(c.meta, sizeof c.meta, "2013");
    snprintf(c.tipo, sizeof c.tipo, "series");
    assert(!strcmp(artehero_url_fonte(&c, ARTEHERO_ANIME),
                   "https://nuvio.invalid/arte/anime/large/kitsu:7442/s/2013/Attack%20on%20Titan"));
    assert(!strcmp(artehero_url_destaque(&c, ARTEHERO_AUTO, 1),
                   "https://nuvio.invalid/arte/anime/large/kitsu:7442/s/2013/Attack%20on%20Titan")); }
  { CatItem c = item("https://images.metahub.space/background/medium/tt2560140/img", "", "tt2560140");
    snprintf(c.titulo, sizeof c.titulo, "Attack on Titan");
    snprintf(c.genero, sizeof c.genero, "Programa de TV  ·  Animação  ·  Ação");
    assert(artehero_url_fonte(&c, ARTEHERO_ANIME) == NULL);     // without country: Pixar is also Animation
    snprintf(c.pais, sizeof c.pais, "Japan");
    assert(artehero_url_fonte(&c, ARTEHERO_ANIME) != NULL); }
  puts("ok  anime: id de addon de anime, ou Animacao + Japao");
#endif


  // NO BACKGROUND AND WITH ID: builds the metahub url instead of falling back to the poster — it is
  // the difference between "a real background" and "a stretched poster".
  { CatItem c = item("", "https://p/poster.jpg", "tt0111161");
    assert(!strcmp(artehero_url(&c),
                   "https://images.metahub.space/background/medium/tt0111161/img")); }
  puts("ok  sem fundo, com tt: monta o metahub");

  // No background and NO IMDb id (addon item with its own id): the poster is the
  // last fallback, and the drawing treats it as CONTAINED art, not stretched.
  { CatItem c = item("", "https://p/poster.jpg", "kitsu:42");
    assert(!strcmp(artehero_url(&c), "https://p/poster.jpg")); }
  puts("ok  sem fundo e sem tt: cartaz");

  // With nothing: NULL, and whoever draws shows the neutral state.
  { CatItem c = item("", "", "");
    assert(artehero_url(&c) == NULL);
    assert(artehero_url(NULL) == NULL); }
  puts("ok  sem arte nenhuma devolve NULL");

  // THE CARD DOES NOT CHANGE: the row keeps asking for the stored url, which was
  // sized for it. Raising everything to `original` would be decoding
  // 8.3 MP to draw 212 px.
  { CatItem c = item("https://image.tmdb.org/t/p/w1280/abc.jpg", "", "tt1");
    assert(!strcmp(artehero_url_card(&c),
                   "https://image.tmdb.org/t/p/w1280/abc.jpg")); }
  puts("ok  a url do card fica como esta");

  // THE EPISODE ID COMES GLUED ON. A series' "Continue Watching" stores
  // "tt26545992:1:1" in `imdb` — id, season and episode in the same string.
  // Metahub answers by the PLAIN id; with the whole string the url comes out as
  // ".../tt26545992:1:1/1/1/original.jpg" and the download comes back empty. That is how
  // this test was born: the local log showed the three failures.
  { CatItem c = item("https://b/back.jpg", "", "tt26545992:1:1");
    c.temporada = 1; c.episodio = 6;
    assert(!strcmp(artehero_url_episodio(&c),
                   "https://episodes.metahub.space/tt26545992/1/6/w1280.jpg")); }
  puts("ok  id de episodio: o :S:E nao entra na url");

  // THE STILL'S SIZE FOLLOWS THE LEVEL. Measured on the C9: `original` reaches
  // 3840x2160 on several series and costs 1.6 to 2.0 s of decoding; w1280
  // costs on the order of 150 ms. Only High pays the wait.
  { CatItem c = item("", "", "tt1");
    c.temporada = 2; c.episodio = 3;
    artehero_qualidade(2);
    assert(!strcmp(artehero_url_episodio(&c),
                   "https://episodes.metahub.space/tt1/2/3/original.jpg"));
    artehero_qualidade(0);
    assert(!strcmp(artehero_url_episodio(&c),
                   "https://episodes.metahub.space/tt1/2/3/w780.jpg"));
    artehero_qualidade(1);
    assert(!strcmp(artehero_url_episodio(&c),
                   "https://episodes.metahub.space/tt1/2/3/w1280.jpg")); }
  puts("ok  still: w780 na baixa, w1280 no padrao, original na alta");

  // Same cut on the background built by id.
  { CatItem c = item("", "", "tt26545992:1:1");
    assert(!strcmp(artehero_url(&c),
                   "https://images.metahub.space/background/medium/tt26545992/img")); }
  puts("ok  fundo por id tambem corta o :S:E");

  // A movie (no episode) and a series without an IMDb id do not build a still url.
  { CatItem c = item("https://b/back.jpg", "", "tt0111161");
    assert(artehero_url_episodio(&c) == NULL); }
  { CatItem c = item("https://b/back.jpg", "", "kitsu:42");
    c.temporada = 1; c.episodio = 2;
    assert(artehero_url_episodio(&c) == NULL); }
  puts("ok  sem episodio ou sem tt: nao ha still a pedir");

  // LOGO. Cinemeta sends it at `original`, which on TMDB is 4127x2000 for a
  // drawing of at most 1000 px — 1.3 to 1.5 s of decoding, measured on the C9.
  // Checked with curl on 17/09: w500 is 499x242, w780 is 780x378, w1280 is
  // 1279x620 and `original` is 4127x2000. TMDB's published ladder for logos
  // stops at w500, but the CDN answers w780 and w1280 at the requested size.
  { const char *o = "https://image.tmdb.org/t/p/original/xSj9.png";
    artehero_qualidade(1);
    assert(!strcmp(artehero_url_logo(o),
                   "https://image.tmdb.org/t/p/w1280/xSj9.png"));
    artehero_qualidade(0);
    assert(!strcmp(artehero_url_logo(o),
                   "https://image.tmdb.org/t/p/w500/xSj9.png"));
    // In high the interface is drawn at 2x: the logo reaches 2000 px and only
    // `original` has pixels for that.
    artehero_qualidade(2);
    assert(!strcmp(artehero_url_logo(o),
                   "https://image.tmdb.org/t/p/original/xSj9.png"));
    artehero_qualidade(1); }
  puts("ok  logo: w500 na baixa, w1280 no padrao, original na alta");

  // A logo that already came small is also normalized — the package's catalog and
  // extras.c use w92/w185 and there is no reason for the detail to inherit w92 in
  // a 1000 px drawing.
  { assert(!strcmp(artehero_url_logo("https://image.tmdb.org/t/p/w92/a.png"),
                   "https://image.tmdb.org/t/p/w1280/a.png")); }
  puts("ok  logo: tamanho antigo na url e trocado, nao concatenado");

  // WHAT IS NOT TMDB PASSES INTACT: metahub, package file and empty url.
  { const char *m = "https://images.metahub.space/logo/medium/tt1/img";
    assert(artehero_url_logo(m) == m);
    const char *l = "/media/developer/apps/.../arte/logo/0007.png";
    assert(artehero_url_logo(l) == l);
    assert(artehero_url_logo("") != NULL);
    assert(artehero_url_logo(NULL) == NULL); }
  puts("ok  logo: so o caminho do TMDB e reescrito");

  // The visual selection pins the first canonical URL of the same IMDb/type. The
  // detail may receive w500 and the original player afterward, but the three paths
  // still keep w1280. The stub below counts key changes; it proves the
  // selector's contract, it does not replace the real downloader's telemetry.
  { CatItem a = item("", "", "tt-logo-1");
    int gets = 0; char ultima[512] = "";
    snprintf(a.tipo, sizeof a.tipo, "%s", "movie");
    snprintf(a.logo, sizeof a.logo,
             "%s", "https://image.tmdb.org/t/p/w500/logo-a.png");
    { const char *home = artehero_logo_sessao_observar(&a);
      assert(home && !strcmp(home, "https://image.tmdb.org/t/p/w1280/logo-a.png"));
      if (strcmp(ultima, home)) { snprintf(ultima, sizeof ultima, "%s", home); gets++; } }
    { CatItem enriquecido = a;
      snprintf(enriquecido.logo, sizeof enriquecido.logo,
               "%s", "https://image.tmdb.org/t/p/original/logo-a.png");
      const char *detail = artehero_logo_sessao(&enriquecido);
      const char *player = artehero_logo_sessao(&enriquecido);
      assert(detail && player && !strcmp(detail, player) && !strcmp(detail, ultima));
      if (strcmp(ultima, player)) { snprintf(ultima, sizeof ultima, "%s", player); gets++; }
    }
    assert(gets == 1);
    { CatItem b = item("", "", "tt-logo-2");
      snprintf(b.tipo, sizeof b.tipo, "%s", "movie");
      snprintf(b.logo, sizeof b.logo,
               "%s", "https://images.metahub.space/logo/medium/tt-logo-2/img");
      artehero_logo_sessao_iniciar(&b);
      assert(!strcmp(artehero_logo_sessao(&b), b.logo));
      assert(strcmp(artehero_logo_sessao(&a), b.logo));
    }
  }
  puts("ok  logo: sessão compartilha chave; identidade impede vazamento");

  // Transition contracts: no logo at opening, the first good one gets in; a
  // different enriched URL does not swap the art already chosen; a different identity/type
  // does not inherit the selection; and a definitive failure releases the new URL.
  { CatItem vazio = item("", "", "tt-logo-empty");
    snprintf(vazio.tipo, sizeof vazio.tipo, "%s", "movie");
    artehero_logo_sessao_iniciar(&vazio);
    assert(artehero_logo_sessao(&vazio) == NULL);
    snprintf(vazio.logo, sizeof vazio.logo,
             "%s", "https://image.tmdb.org/t/p/w500/logo-first.png");
    assert(!strcmp(artehero_logo_sessao(&vazio),
                   "https://image.tmdb.org/t/p/w1280/logo-first.png"));
    { CatItem enriquecida = vazio;
      snprintf(enriquecida.logo, sizeof enriquecida.logo,
               "%s", "https://image.tmdb.org/t/p/original/logo-second.png");
      assert(!strcmp(artehero_logo_sessao(&enriquecida),
                     "https://image.tmdb.org/t/p/w1280/logo-first.png")); }
    { CatItem outroTipo = vazio;
      snprintf(outroTipo.tipo, sizeof outroTipo.tipo, "%s", "series");
      snprintf(outroTipo.logo, sizeof outroTipo.logo,
               "%s", "https://image.tmdb.org/t/p/w500/logo-series.png");
      assert(!strcmp(artehero_logo_sessao(&outroTipo),
                     "https://image.tmdb.org/t/p/w1280/logo-series.png")); }
  }
  { CatItem falha = item("", "", "tt-logo-fail");
    snprintf(falha.tipo, sizeof falha.tipo, "%s", "movie");
    snprintf(falha.logo, sizeof falha.logo,
             "%s", "https://image.tmdb.org/t/p/w500/logo-old.png");
    artehero_logo_sessao_iniciar(&falha);
    artehero_definir_falhou(falhouLogoAntiga);
    snprintf(falha.logo, sizeof falha.logo,
             "%s", "https://image.tmdb.org/t/p/w500/logo-new.png");
    assert(!strcmp(artehero_logo_sessao(&falha),
                   "https://image.tmdb.org/t/p/w1280/logo-new.png"));
    artehero_definir_falhou(NULL);
  }
  puts("ok  logo: vazio/enriquecimento/identidade/falha definitiva");

  puts("artehero: tudo ok");
  return 0;
}
