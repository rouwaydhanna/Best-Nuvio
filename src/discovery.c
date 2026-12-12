#include "watch_service.h"
#include "discovery.h"
#include "lang.h"
#include "settings.h"
#include "cat_order.h"
#include "cat_quota.h"
#include "rows.h"
#include "home_state.h"
#include "session.h"
#include "profiles.h"
#include "collections.h"
#include "milestone.h"
#include <SDL2/SDL.h>
#include "catalog.h"
#include "series_alias.h"
#include "addons.h"
#include "net.h"
#include "cloud.h"
#include "cw_order.h"
#include "js.h"
#include "trakt.h"
#include "simkl.h"
#include "progress.h"
#include "art_fallback.h"
#include "art_metahub.h"
#include <stdint.h>   /* uintptr_t: a geracao viaja no argumento do fio */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include <stdlib.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

#define CINEMETA "https://v3-cinemeta.strem.io"
#define TMDB     "https://api.themoviedb.org/3"

// "2026-07-29" -> "29 de julho de 2026". Formato do web, que usa
// `toLocaleDateString(undefined, {month:"long", day:"numeric", year:"numeric"})`
// (metaDetailsScreen.js:1387); o formato numerico que estava aqui antes era
// invencao do port. Entrada que nao casa o padrao ISO sai como veio, e nao
// vazia: melhor mostrar a data crua que engolir o dado.
static pthread_mutex_t lancLock = PTHREAD_MUTEX_INITIALIZER;
static char lancImdb[64], lancData[16];
void desc_release(const char *imdb, char *dst, size_t size) {
  char base[64];
  if (!dst || !size) return;
  dst[0] = 0;
  if (!imdb || !imdb[0]) return;
  snprintf(base, sizeof base, "%s", imdb);
  { char *dp = strchr(base, ':'); if (dp) *dp = 0; }
  pthread_mutex_lock(&lancLock);
  if (!strcmp(base, lancImdb)) snprintf(dst, size, "%s", lancData);
  pthread_mutex_unlock(&lancLock);
}

void desc_data_long(const char *iso, char *dst, size_t size) {
  static const char *MONTH[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  if (!iso || !dst || size == 0) { if (dst && size) dst[0] = 0; return; }
  if (strlen(iso) >= 10 && iso[4] == '-') {
    int month = (iso[5] - '0') * 10 + (iso[6] - '0');
    int day = (iso[8] - '0') * 10 + (iso[9] - '0');
    if (month >= 1 && month <= 12) {
      snprintf(dst, size, i18n("%d %s %c%c%c%c"),
               day, i18n(MONTH[month - 1]), iso[0], iso[1], iso[2], iso[3]);
      return;
    }
    snprintf(dst, size, "%c%c%c%c", iso[0], iso[1], iso[2], iso[3]);
    return;
  }
  snprintf(dst, size, "%s", iso);
}


// Chave do TMDB, em art/tmdb.txt. SEGREDO do dono (saiu do dist/nuvio.env.js do
// app web) — nao versionar. Sem ela o elenco continua so com nomes.
static char tmdbKey[64];
static char dirArtDesc[512];

void desc_tmdb_set(const char *key2) {
  if (!key2 || !*key2) return;
  // Toda chamada aqui e da API v3 (?api_key=). A conta pode trazer um token v4
  // (JWT "eyJ...", ~200 caracteres): posto em api_key da 401 em tudo — MEDIDO
  // na TV — e nem cabe no campo. Fica a chave do pacote.
  if (strlen(key2) != 32 || !strncmp(key2, "eyJ", 3)) { printf("[desc] tmdb: account key is not v3, ignored\n"); return; }
  snprintf(tmdbKey, sizeof tmdbKey, "%s", key2);
  printf("[desc] tmdb: account key\n");
  fflush(stdout);
}

void desc_tmdb(const char *dirArt) {
  char path_str[600];
  FILE *f;
  snprintf(dirArtDesc, sizeof dirArtDesc, "%s", dirArt ? dirArt : ".");
  // Chave DO PACOTE, como o web faz (TMDB_API_KEY do local.properties vira
  // config.js no build). Sem ela, quem nao gravou chave propria na conta ficava
  // sem elenco, ficha, colecao e notas — e quase ninguem grava. A da conta,
  // quando existe, continua ganhando (desc_tmdb_set chega depois).
#ifdef NV_TMDB_API_KEY
  if (!tmdbKey[0] && sizeof(NV_TMDB_API_KEY) > 1) { snprintf(tmdbKey, sizeof tmdbKey, "%s", NV_TMDB_API_KEY); printf("[desc] tmdb: package key\n"); }
#endif
  snprintf(path_str, sizeof path_str, "%s/tmdb.txt", dirArt ? dirArt : ".");
  f = fopen(path_str, "r");
  if (!f) return;
  if (fgets(tmdbKey, sizeof tmdbKey, f)) {
    char *end_pos = tmdbKey + strlen(tmdbKey);
    while (end_pos > tmdbKey && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
  }
  fclose(f);
  printf("[desc] tmdb %s\n", tmdbKey[0] ? "ok" : "missing");
}

// PORTAO UNICO do TMDB. Todo pedido a api.themoviedb.org passa por aqui, entao
// "tmdb_enabled" da conta (Ajustes -> Integracoes) corta TUDO de uma vez —
// elenco com foto, ficha, trailers, colecao, fontes de colecao do vertudo —
// sem cada consumidor precisar perguntar de novo. "" faz todos os `if` de
// chave cairem fora.
const char *desc_key_tmdb(void) {
  return settings_tmdb_on() ? tmdbKey : "";
}
// A RESERVA DE ARTE NAO E INTEGRACAO (#67, 20/09/2026): o ajuste "TMDB" liga
// elenco, ficha, notas — enriquecimento. A reserva so busca a MESMA imagem
// que o metahub nao entregou, e quem chega do app web tem esse ajuste
// desligado por padrao (la e opt-in): com a reserva atras do ajuste, a
// biblioteca do relator continuava sem cartaz depois da 1.3.2. Chave crua,
// sem passar pelo ajuste.
const char *desc_key_tmdb_fallback(void) { return tmdbKey; }

// strstr que NAO passa de `fim`. O objeto da regiao BR termina antes das
// outras regioes na resposta do TMDB; procurar rent/buy no corpo inteiro
// pegaria o provedor de outra regiao quando a BR nao tivesse.
// Nome de genero em portugues. O Cinemeta devolve os generos SEMPRE em ingles,
// e eles apareciam crus numa interface em portugues — "Filme · Action ·
// Adventure" ao lado de "Programa de TV" traduzido. Nao e gosto: e um bug de
// i18n visivel em toda fileira e em todo detalhe.
//
// Tabela e nao consulta: o conjunto de generos do Stremio e fechado e pequeno,
// e uma viagem de rede por titulo para traduzir duas palavras seria absurdo.
// Genero fora da tabela sai como veio — melhor o ingles que um buraco.
const char *desc_genre_pt(const char *g) {
  // Interface em ingles: o genero do Cinemeta JA e ingles, e traduzir para
  // portugues so para nao ter como voltar seria o bug ao contrario.
  if (settings_lang_english()) return g;
  static const struct { const char *en, *pt; } T[] = {
    { "Action",      "Action" },          { "Adventure",   "Adventure" },
    { "Animation",   "Animation" },      { "Biography",   "Biography" },
    { "Comedy",      "Comedy" },       { "Crime",       "Crime" },
    { "Documentary", "Documentary" },  { "Drama",       "Drama" },
    { "Family",      "Family" },       { "Fantasy",     "Fantasy" },
    { "Film-Noir",   "Noir" },          { "Game-Show",   "Game show" },
    { "History",     "History" },      { "Horror",      "Horror" },
    { "Music",       "Music" },        { "Musical",     "Musical" },
    { "Mystery",     "Mystery" },      { "News",        "News" },
    { "Reality-TV",  "Reality" },       { "Romance",     "Romance" },
    { "Sci-Fi",      "Science Fiction" },
    { "Science Fiction", "Science Fiction" },
    { "Short",       "Short" },         { "Sport",       "Sport" },
    { "Talk-Show",   "Talk show" },     { "Thriller",    "Thriller" },
    { "War",         "War" },        { "Western",     "Western" },
    { "Kids",        "Kids" },      { "Soap",        "Novela" },
    { "Adult",       "Adulto" },
  };
  size_t i;
  if (!g || !*g) return "";
  for (i = 0; i < sizeof T / sizeof *T; i++)
    if (!strcasecmp(g, T[i].en)) return T[i].pt;
  return g;
}

static const char *until(const char *ini, const char *end_pos, const char *needle) {
  size_t n = strlen(needle);
  for (; ini && ini + n <= end_pos; ini++)
    if (*ini == needle[0] && memcmp(ini, needle, n) == 0) return ini;
  return NULL;
}

// O decodificador de textura so trabalha com raster (png/jpg/webp/gif); um
// caminho .svg baixa e morre em "resposta nao e imagem". Sufixo basta: TMDB
// e os addons mandam o nome do arquivo limpo, sem query.
static int ehSvg(const char *s) {
  size_t n = s ? strlen(s) : 0;
  return n > 4 && !strcmp(s + n - 4, ".svg");
}

// Primeiro provedor do array `chave` dentro de [ini,fim): nome e logo no
// formato w92 do TMDB. flatrate/rent/buy sao arrays de provedores; o primeiro
// e o principal na pratica (o TMDB ordena por relevancia local).
static int providerBetween(const char *ini, const char *end_pos, const char *key2,
                         char *name_str, size_t nName, char *logo, size_t nLogo) {
  const char *k = until(ini, end_pos, key2);
  const char *item = k ? strchr(k, '{') : NULL;
  if (!item || item >= end_pos) return 0;
  const char *fi = js_end(item);
  if (fi > end_pos) fi = end_pos;
  char path_str[128] = "";
  if (!js_text(item, fi, "provider_name", name_str, nName)) return 0;
  if (js_text(item, fi, "logo_path", path_str, sizeof path_str) &&
      path_str[0] == '/' && !ehSvg(path_str))
    snprintf(logo, nLogo, "https://image.tmdb.org/t/p/w92%s", path_str);
  return 1;
}

// CAST PHOTOS ARE ART, NOT ENRICHMENT (Roro, 2026-12-08: no cast pictures on
// the title page or in the player). The full TMDB credits path below only ran
// with the TMDB integration AND its "Cast" option on, which accounts coming
// from the web app have off, so every cast row was a placeholder icon. Like
// the art fallback (desc_key_tmdb_fallback), the photo is fetched anyway and
// attached by NAME to the people the catalog already listed: no new names, no
// reordering, and the character name only where the catalog had none.
// HTML entities in names ("Ed O&apos;Neill": Cinemeta's cast comes
// HTML-escaped). Decodes the named ones people's names use and numeric
// &#NN; / &#xHH; (as UTF-8), in place. Anything else stays as written.
// Names compared for the photo match: entities decoded, case and the
// apostrophe/period/hyphen/space differences TMDB and Cinemeta disagree on
// ("O'Neill" vs "O’Neill", "J.K." vs "J. K.") ignored. ASCII letters only
// fold case; accented bytes must match, which they do between the two.
static void keyName(const char *name_str, char *out, size_t size) {
  char tmp[128];
  size_t k = 0;
  const unsigned char *p;
  snprintf(tmp, sizeof tmp, "%s", name_str);
  desc_undo_entities(tmp);
  for (p = (const unsigned char *)tmp; *p && k + 1 < size; p++) {
    if (*p == '\'' || *p == '.' || *p == '-' || *p == ' ') continue;
    if (p[0] == 0xE2 && p[1] == 0x80 && (p[2] == 0x98 || p[2] == 0x99)) { p += 2; continue; }  // ‘ ’
    out[k++] = (char)(*p < 0x80 ? tolower(*p) : *p);
  }
  out[k] = 0;
}

void desc_match_photos_by_name(CatItem *d, const char *body_text) {
  const char *p = js_array(body_text, NULL, "cast");
  int matched = 0, new_ones = 0, k;
  for (k = 0; k < d->nCast; k++) desc_undo_entities(d->cast[k].name_str);
  while (p) {
    const char *f = js_end(p);
    char name_str[64] = "", role[64] = "", path_str[128] = "", cn[64], ck[64];
    js_text(p, f, "name", name_str, sizeof name_str);
    keyName(name_str, cn, sizeof cn);
    for (k = 0; name_str[0] && k < d->nCast; k++) {
      keyName(d->cast[k].name_str, ck, sizeof ck);
      if (strcmp(ck, cn)) continue;
      if (!d->cast[k].photo[0] &&
          js_text(p, f, "profile_path", path_str, sizeof path_str) && path_str[0] == '/') {
        snprintf(d->cast[k].photo, sizeof d->cast[k].photo,
                 "https://image.tmdb.org/t/p/w185%s", path_str);
        matched++;
      }
      if (!d->cast[k].role[0] && js_text(p, f, "character", role, sizeof role))
        snprintf(d->cast[k].role, sizeof d->cast[k].role, "%s", role);
      if (!d->cast[k].tmdb) d->cast[k].tmdb = (long)js_num(p, f, "id", 0.0);
      break;
    }
    // Not in the catalog's short list (Cinemeta stops at 3-5 names): a new
    // person, in TMDB's billing order, up to the array's size.
    if (name_str[0] && k == d->nCast && d->nCast < CAT_CAST_MAX) {
      CatItem *e = d;
      int n = e->nCast;
      memset(&e->cast[n], 0, sizeof e->cast[n]);
      snprintf(e->cast[n].name_str, sizeof e->cast[n].name_str, "%s", name_str);
      if (js_text(p, f, "character", role, sizeof role))
        snprintf(e->cast[n].role, sizeof e->cast[n].role, "%s", role);
      if (js_text(p, f, "profile_path", path_str, sizeof path_str) && path_str[0] == '/')
        snprintf(e->cast[n].photo, sizeof e->cast[n].photo, "https://image.tmdb.org/t/p/w185%s", path_str);
      e->cast[n].tmdb = (long)js_num(p, f, "id", 0.0);
      e->nCast++; new_ones++;
    }
    p = js_next(f);
  }
  printf("[cast] %d photos matched by name, %d names from TMDB\n", matched, new_ones);
}

static void photosSoByName(CatItem *d, const char *imdbSeries, int series2, long idTmdb) {
  const char *key2 = desc_key_tmdb_fallback();
  char url[400], *body_text;
  if (!key2[0] || !d->nCast) return;
  if (!idTmdb && !strncmp(imdbSeries, "tt", 2)) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id",
             TMDB, imdbSeries, key2);
    body_text = net_download(url, 20);
    if (!body_text) return;
    { const char *p = js_array(body_text, NULL, series2 ? "tv_results" : "movie_results");
      if (p) idTmdb = (long)js_num(p, js_end(p), "id", 0); }
    free(body_text);
  }
  if (!idTmdb) return;
  d->tmdb = idTmdb;
  // Series: aggregate_credits covers every season's regulars; plain credits
  // is only the latest season, and a name from season 1 would find nobody.
  snprintf(url, sizeof url, "%s/%s/%ld/%s?api_key=%s", TMDB, series2 ? "tv" : "movie",
           idTmdb, series2 ? "aggregate_credits" : "credits", key2);
  body_text = net_download(url, 20);
  if (body_text) { desc_match_photos_by_name(d, body_text); free(body_text); }
}

// Preenche foto e personagem do elenco. O Cinemeta da so o NOME; o personagem
// e o retrato vem do TMDB, que precisa de duas viagens: achar o id dele pelo
// id do IMDb e so entao pedir os creditos.
static void photosOfCast(CatItem *d, const char *imdbSeries, int series2) {
  char url[400], *body_text;
  const char *key2;
  long idTmdb = 0;
  char logoBefore[512];
  logoBefore[0] = 0;
  if (d->logo[0]) snprintf(logoBefore, sizeof logoBefore, "%s", d->logo);
  if (!d->nCast) return;
  for (int k = 0; k < d->nCast; k++) desc_undo_entities(d->cast[k].name_str);
  key2 = desc_key_tmdb();            // "" com a integracao desligada
  if (!key2[0]) { photosSoByName(d, imdbSeries, series2, d->tmdb); return; }
  idTmdb = d->tmdb;
  if (!idTmdb) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id",
             TMDB, imdbSeries, key2);
    body_text = net_download(url, 20);
    if (!body_text) return;
    { const char *vet = series2 ? "tv_results" : "movie_results";
      const char *p = js_array(body_text, NULL, vet);
      if (p) idTmdb = (long)js_num(p, js_end(p), "id", 0); }
    free(body_text);
  }
  if (!idTmdb) return;
  d->tmdb = idTmdb;

  // TITULO E SINOPSE NO IDIOMA DA INTERFACE.
  //
  // O titulo que a tela mostrava vinha do CATALOGO do addon — Cinemeta e afins
  // respondem em ingles e nao tem parametro de idioma. Ou seja: o app em
  // portugues, com o TMDB configurado em portugues, mostrava "Motor City" e a
  // sinopse em ingles, e nao havia ajuste que mudasse isso porque nao havia
  // caminho. E o issue #8. Aqui existe: o id do TMDB acabou de ser resolvido
  // logo acima, entao localizar custa UM pedido a mais numa funcao que ja faz
  // tres — e ela roda uma vez por titulo ABERTO, num fio proprio, nao por card
  // da home.
  //
  // js_text_root e nao js_text: numa resposta /tv o "name" aparece dentro de
  // created_by[], genres[], networks[] e seasons[], e os primeiros vem ANTES do
  // "name" da raiz na ordem que o TMDB emite — a leitura crua traria um GENERO
  // no lugar do titulo da serie. Mesma coisa com "overview" e as temporadas.
  //
  // CAMPO VAZIO NAO SUBSTITUI: o TMDB responde 200 com "" no titulo e na
  // sinopse quando ninguem traduziu aquele filme, e trocar o ingles por vazio
  // deixaria a tela SEM titulo. Falta de traducao continua mostrando o
  // original, que e o comportamento honesto.
  // "Titulo e sinopse" e `tmdb_use_basic_info`: desligado, o texto fica o do
  // catalogo do addon — e o elenco (logo abaixo) segue `tmdb_use_credits`.
  // "Arte localizada" (`tmdb_use_artwork`) vem no MESMO pedido via
  // append_to_response=images: o logo do titulo no idioma configurado
  // substitui o do catalogo, que e quase sempre o ingles do Cinemeta.
  if (settings_tmdb_basic() || settings_tmdb_art()) {
    char incImg[64] = "";
    if (settings_tmdb_art())
      // include_image_language aceita a lista; "%.2s" de "pt-BR" da "pt".
      snprintf(incImg, sizeof incImg,
               "&append_to_response=images&include_image_language=%.2s,null,en",
               desc_tmdb_lang());
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s%s",
             TMDB, series2 ? "tv" : "movie", idTmdb, key2, desc_tmdb_lang(),
             incImg);
    body_text = net_download(url, 20);
    if (body_text) {
      // Guarda o backdrop do proprio TMDB como uma variante separada. O
      // catalogo continua mandando na arte efetiva por padrao; a escolha do
      // hero pode pedir esta origem sem fazer outra consulta.
      { char bg[160] = "";
        if (js_text_root(body_text, "backdrop_path", bg, sizeof bg) &&
            bg[0] == '/')
          snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
                   "https://image.tmdb.org/t/p/w1280%s", bg); }
      if (settings_tmdb_basic()) {
        char t[160], sin[900];
        if (js_text_root(body_text, series2 ? "name" : "title", t, sizeof t) && t[0])
          snprintf(d->title_text, sizeof d->title_text, "%s", t);
        if (js_text_root(body_text, "overview", sin, sizeof sin) && sin[0])
          snprintf(d->synopsis, sizeof d->synopsis, "%s", sin);
      }
      if (settings_tmdb_art()) {
        // images.logos[]: prefere o do idioma configurado; na falta, o sem
        // idioma (iso_639_1 null le como "") ou o ingles. Vazio nao substitui
        // — mesma regra do titulo, um logo que nao veio nao apaga o atual.
        // SVG TAMBEM NAO SUBSTITUI: o TMDB tem logos em .svg e o
        // decodificador so trabalha com raster — um file_path svg gravado em
        // d->logo vira "resposta nao e imagem" no tex e o titulo fica sem a
        // arte para sempre (o FALHOU e lembrado). Visto no log da TV em
        // 21/09 com /f91b8uWsSaeGRYCj8k73uIFj9pu.svg.
        const char *im = strstr(body_text, "\"images\"");
        const char *imObj = im ? strchr(im, '{') : NULL;
        const char *imEnd = imObj ? js_end(imObj) : NULL;
        const char *p = (imObj && imEnd) ? js_array(imObj, imEnd, "logos")
                                         : NULL;
        char base[3] = "", local[160] = "", neutral[160] = "", en[160] = "";
        snprintf(base, sizeof base, "%.2s", desc_tmdb_lang());
        while (p) {
          const char *f = js_end(p);
          char iso[8] = "", fp[160] = "";
          js_text(p, f, "iso_639_1", iso, sizeof iso);
          js_text(p, f, "file_path", fp, sizeof fp);
          if (fp[0] == '/' && !ehSvg(fp)) {
            if      (!strcmp(iso, base)) snprintf(local,  sizeof local,  "%s", fp);
            else if (!iso[0] && !neutral[0]) snprintf(neutral, sizeof neutral, "%s", fp);
            else if (!strcmp(iso, "en") && !en[0]) snprintf(en, sizeof en, "%s", fp);
          }
          p = js_next(f);
        }
        { const char *esc = local[0] ? local : neutral[0] ? neutral : en;
          if (esc[0])
            snprintf(d->logo, sizeof d->logo,
                     "https://image.tmdb.org/t/p/w500%s", esc); }
        // LIMPA O QUE JA ESTAVA ENVENENADO: item do cache do catalogo pode ter
        // entrado com logo .svg (desta funcao antes do filtro, ou de um addon
        // que mande svg em `logo` — ver ofMeta). Sem uso possivel, fora.
        if (ehSvg(d->logo)) d->logo[0] = 0;
        if (d->logo[0] && d->poster[0] && !strcmp(d->logo, d->poster) &&
            logoBefore[0] && strcmp(logoBefore, d->poster))
          snprintf(d->logo, sizeof d->logo, "%s", logoBefore);
        else if (!d->logo[0] && logoBefore[0] && !ehSvg(logoBefore))
          snprintf(d->logo, sizeof d->logo, "%s", logoBefore);
      }
      free(body_text);
    }
  }

  // Elenco com foto e `tmdb_use_credits`. O `free` mora DENTRO do if porque o
  // watch/providers logo abaixo nao depende dele.
  if (settings_tmdb_cast()) {
    snprintf(url, sizeof url, "%s/%s/%ld/credits?api_key=%s",
             TMDB, series2 ? "tv" : "movie", idTmdb, key2);
    body_text = net_download(url, 20);
    if (body_text) {
      const char *p = js_array(body_text, NULL, "cast");
      int k = 0;
      while (p && k < d->nCast) {
        const char *f = js_end(p);
        char pathPhoto[128] = "";
        js_text(p, f, "character", d->cast[k].role, sizeof d->cast[k].role);
        d->cast[k].tmdb = (long)js_num(p, f, "id", 0.0);
        if (js_text(p, f, "profile_path", pathPhoto, sizeof pathPhoto) &&
            pathPhoto[0] == '/')
          snprintf(d->cast[k].photo, sizeof d->cast[k].photo,
                   "https://image.tmdb.org/t/p/w185%s", pathPhoto);
        // O TMDB devolve o elenco na mesma ordem de importancia que o Cinemeta,
        // entao casar por posicao acerta na pratica; casar por nome falharia nos
        // acentos e nos nomes escritos de forma diferente entre as duas bases.
        k++;
        p = js_next(f);
      }
      // E A LISTA CRESCE: o Cinemeta para em 3-5 nomes no `cast` e era isso que
      // a fileira mostrava (issue #94: "so 3 pessoas no elenco"). `p` ja esta
      // na entrada seguinte a ultima enriquecida; daqui em diante cada entrada
      // do cast do TMDB vira um NOME NOVO, ate o teto do vetor. Sem o TMDB
      // ligado este bloco nem roda — nada muda para quem nao o configurou.
      while (p && d->nCast < CAT_CAST_MAX) {
        const char *f = js_end(p);
        int k2 = d->nCast;
        char pathPhoto[128] = "";
        js_text(p, f, "name", d->cast[k2].name_str, sizeof d->cast[k2].name_str);
        js_text(p, f, "character", d->cast[k2].role, sizeof d->cast[k2].role);
        d->cast[k2].tmdb = (long)js_num(p, f, "id", 0.0);
        if (js_text(p, f, "profile_path", pathPhoto, sizeof pathPhoto) &&
            pathPhoto[0] == '/')
          snprintf(d->cast[k2].photo, sizeof d->cast[k2].photo,
                   "https://image.tmdb.org/t/p/w185%s", pathPhoto);
        // Entrada sem nome nao vira pessoa na fileira: pula sem contar.
        if (d->cast[k2].name_str[0]) d->nCast++;
        p = js_next(f);
      }
      free(body_text);
    }
  } else photosSoByName(d, imdbSeries, series2, idTmdb);   // photos even without the Cast option

  // Onde assistir. Os campos provLogo/provName existiam no CatItem e NUNCA
  // eram preenchidos no caminho dinamico — o selo do streaming ficava vazio em
  // todo titulo. O TMDB responde por regiao; BR e a do dono.
  snprintf(url, sizeof url, "%s/%s/%ld/watch/providers?api_key=%s",
           TMDB, series2 ? "tv" : "movie", idTmdb, key2);
  body_text = net_download(url, 20);
  if (body_text) {
    const char *br = strstr(body_text, "\"BR\"");
    if (br) {
      const char *brObj = strchr(br, '{');
      const char *brEnd = brObj ? js_end(brObj) : NULL;
      if (brObj && brEnd && brEnd > brObj) {
        // flatrate = incluido na assinatura; rent = aluguel; buy = compra.
        // Se o titulo nao esta em streaming aqui, o selo fica vazio DE
        // PROPOSITO, em vez de anunciar aluguel como se fosse catalogo.
        providerBetween(brObj, brEnd, "\"flatrate\"",
                      d->provName, sizeof d->provName,
                      d->provLogo, sizeof d->provLogo);
        providerBetween(brObj, brEnd, "\"rent\"",
                      d->rentName, sizeof d->rentName,
                      d->rentLogo, sizeof d->rentLogo);
        providerBetween(brObj, brEnd, "\"buy\"",
                      d->compName, sizeof d->compName,
                      d->compLogo, sizeof d->compLogo);
      }
    }
    free(body_text);
  }
}

// Definida adiante, junto do resto do parse de meta do Stremio; declarada aqui
// porque a busca, logo abaixo, monta CatItem a partir da mesma resposta.
static int ofMeta(const char *ini, const char *end_pos, const char *kind, CatItem *d);

// --- BUSCA POR TITULO --------------------------------------------------------
//
// A tela de busca so filtrava o que ja estava em memoria (um strstr sobre as
// fileiras da home), entao procurar por algo fora das ~12 primeiras linhas de
// cada catalogo nao achava nada — e o dono viu isso como "nao ta procurando em
// tudo". Era verdade: nao havia consulta de rede nenhuma.
//
// O protocolo Stremio expoe busca no mesmo endpoint de catalogo, com o filtro
// no caminho: <base>/catalog/<tipo>/<id>/search=<termo>.json. Os alvos vem dos
// manifestos dos addons da conta; Cinemeta so entra sem addon de catalogo.
//
// Roda em FIO PROPRIO porque bloqueia (duas viagens), e a tela de busca nao
// pode congelar entre uma tecla e outra.
static char     searchTerm[96];     // termo JA CONSULTADO
static char     searchRequest[96];    // termo que os fios devem consultar
static pthread_mutex_t searchLock = PTHREAD_MUTEX_INITIALIZER;

// Escapa o termo para caber num caminho de URL. Sem isto um espaco ou acento
// quebra o pedido, e "the invite" — duas palavras, o caso normal — nunca
// chegaria ao servidor.
static void urlEscape(const char *s, char *dst, size_t size) {
  static const char *HEX = "0123456789ABCDEF";
  size_t o = 0;
  for (; *s && o + 4 < size; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[o++] = (char)c;
    } else {
      dst[o++] = '%'; dst[o++] = HEX[c >> 4]; dst[o++] = HEX[c & 15];
    }
  }
  dst[o] = 0;
}

static int readSearch(const char *kind, const char *term, CatItem *out2,
                    int max) {
  char url[500], esc[300];
  char *body_text;
  const char *p;
  int n = 0;
  urlEscape(term, esc, sizeof esc);
  snprintf(url, sizeof url, "%s/catalog/%s/top/search=%s.json",
           CINEMETA, kind, esc);
  body_text = net_download(url, 20);
  if (!body_text) return 0;
  p = js_array(body_text, NULL, "metas");
  while (p && n < max) {
    const char *f = js_end(p);
    if (ofMeta(p, f, kind, &out2[n])) n++;
    p = js_next(f);
  }
  free(body_text);
  return n;
}

// --- ALVOS DE BUSCA ---------------------------------------------------------
//
// Um "alvo" e um catalogo que aceita busca. Os 2 do Cinemeta so entram quando
// nao ha addon de catalogo ativo; os demais vem dos manifestos instalados.
// Nos addons do dono sao 8: Xperience (filme/serie), AIOStreams TMDB e TVDB
// (filme/serie cada) e Akashi TV (filme/serie).
//
// Antes so o Cinemeta era consultado, e era isso que o dono via como "nao ta
// procurando em todos os catalogos" — porque de fato nao estava.
#define SEARCH_TARGETS  16
#define SEARCH_BY_TARGET 12          // uma fileira por alvo, 12 cabem na tela
#define SEARCH_THREADS    3            // quantos alvos em voo ao mesmo tempo

typedef struct {
  // addons_base() aceita ate 599 bytes (URLs configuradas podem conter token).
  char base[600];
  char kind[8];
  char id[96];
  char title_text[96];
  char addon[64];
} TargetSearch;

static TargetSearch targets[SEARCH_TARGETS];
static int       nTargets;

// Resultado POR ALVO, com a geracao em que foi obtido. Guardar por alvo (e nao
// numa lista unica) e o que permite uma fileira por catalogo, com a origem, e o
// que deixa a tela mostrar o primeiro que responder sem esperar o mais lento.
static struct {
  CatItem items[SEARCH_BY_TARGET];
  int     n;
  int     gen;
} resTarget[SEARCH_TARGETS];

static int  gen;            // sobe a cada termo novo
static int  nextTarget;        // fila de trabalho: proximo indice a consultar
static int  threadsLive;

static int hasAddonCatalog(void) {
  for (int i = 0; i < addons_n(); i++)
    if (addons_has_catalog(i)) return 1;
  return 0;
}

// Chamado somente com searchLock. O marcador do Cinemeta fica nas duas
// primeiras posicoes, para poder sair quando o manifesto revela que ha addon.
static void searchCinemetaAdd(void) {
  const char *tt[2] = { "movie", "series" };
  const char *rot[2] = { "Movies", "TV Shows" };
  if (nTargets > SEARCH_TARGETS - 2) return;
  memmove(targets + 2, targets, sizeof *targets * (size_t)nTargets);
  nTargets += 2;
  for (int i = 0; i < 2; i++) {
    TargetSearch *a = &targets[i];
    snprintf(a->base, sizeof a->base, "%s", CINEMETA);
    snprintf(a->kind, sizeof a->kind, "%s", tt[i]);
    snprintf(a->id, sizeof a->id, "%s", "top");
    snprintf(a->title_text, sizeof a->title_text, "%s", rot[i]);
    snprintf(a->addon, sizeof a->addon, "%s", "Cinemeta");
  }
}

static void searchTargetsInvalidate(void) {
  gen++;
  searchRequest[0] = searchTerm[0] = 0;
  nextTarget = 0;
  memset(resTarget, 0, sizeof resTarget);
}

// A capacidade fica otimista ate addons_manifest_read. Confere outra vez
// depois dos manifestos para um addon so de streams nao suprimir a reserva.
static void searchCinemetaReconcile(int catalogDeclared) {
  pthread_mutex_lock(&searchLock);
  int has = nTargets >= 2 && !strcmp(targets[0].addon, "Cinemeta") &&
            !strcmp(targets[1].addon, "Cinemeta");
  // Ha manifestos que declaram catalogs[] sem listar "catalog" em resources.
  // A lista efetiva e os alvos buscaveis tambem contam como addon de catalogo.
  int should = !(catalogDeclared || hasAddonCatalog() ||
               nTargets > (has ? 2 : 0));
  if (should != has) {
    if (should) searchCinemetaAdd();
    else {
      memmove(targets, targets + 2, sizeof *targets * (size_t)(nTargets - 2));
      nTargets -= 2;
    }
    searchTargetsInvalidate();
  }
  pthread_mutex_unlock(&searchLock);
}

void desc_targets_search_reset(void) {
  pthread_mutex_lock(&searchLock);
  // Quem ja esta na tela de busca deve descartar a resposta da lista antiga
  // e consultar os alvos novos no mesmo termo.
  searchTargetsInvalidate();
  // Cinemeta so e reserva para uma conta sem addon de catalogo ativo. Com
  // Xperience (ou outro catalogo), a busca pertence aos addons instalados;
  // incluir Cinemeta misturava seus resultados aos deles e sugeria uma origem
  // que o usuario nao escolheu.
  nTargets = 0;
  if (!hasAddonCatalog()) searchCinemetaAdd();
  pthread_mutex_unlock(&searchLock);
}

void desc_target_search(const char *base, const char *kind, const char *id,
                     const char *title_text, const char *addon) {
  pthread_mutex_lock(&searchLock);
  for (int i = 0; i < nTargets; i++)
    if (!strcmp(targets[i].base, base ? base : "") &&
        !strcmp(targets[i].kind, kind ? kind : "") &&
        !strcmp(targets[i].id, id ? id : "")) {
      pthread_mutex_unlock(&searchLock);
      return;
    }
  // Uma URL truncada faria todas as buscas deste addon falharem em silencio.
  if (!base || strlen(base) >= sizeof targets[0].base) {
    pthread_mutex_unlock(&searchLock);
    return;
  }
  // Um catalogo real substitui a reserva imediatamente, inclusive durante o
  // carregamento dos manifestos. Nao misturar Cinemeta com o addon da conta.
  if (nTargets >= 2 && !strcmp(targets[0].addon, "Cinemeta") &&
      !strcmp(targets[1].addon, "Cinemeta")) {
    memmove(targets, targets + 2, sizeof *targets * (size_t)(nTargets - 2));
    nTargets -= 2;
  }
  if (nTargets < SEARCH_TARGETS) {
    TargetSearch *a = &targets[nTargets++];
    snprintf(a->base,   sizeof a->base,   "%s", base ? base : "");
    snprintf(a->kind,   sizeof a->kind,   "%s", kind ? kind : "");
    snprintf(a->id,     sizeof a->id,     "%s", id ? id : "");
    snprintf(a->title_text, sizeof a->title_text, "%s", title_text ? title_text : "");
    snprintf(a->addon,  sizeof a->addon,  "%s", addon ? addon : "");
    searchTargetsInvalidate();
  }
  pthread_mutex_unlock(&searchLock);
}

// Consulta UM alvo. Devolve quantos itens leu.
static int queryTarget(const TargetSearch *a, const char *term,
                         CatItem *out2, int max) {
  char url[1200], esc[300];
  char *body_text;
  const char *p;
  int n = 0;
  urlEscape(term, esc, sizeof esc);
  if (snprintf(url, sizeof url, "%s/catalog/%s/%s/search=%s.json",
               a->base, a->kind, a->id, esc) >= (int)sizeof url)
    return 0;
  // 6 s por alvo, como o web (SEARCH_CATALOG_TIMEOUT 6500). Addon lento nao
  // trava a tela: a fileira dele so aparece quando chegar, e as outras ja
  // estao la.
  body_text = net_download(url, 6);
  if (!body_text) return 0;
  p = js_array(body_text, NULL, "metas");
  while (p && n < max) {
    const char *f = js_end(p);
    if (ofMeta(p, f, a->kind, &out2[n])) n++;
    p = js_next(f);
  }
  free(body_text);
  return n;
}

static void *threadSearch(void *arg) {
  (void)arg;
  for (;;) {
    TargetSearch a;
    char term[96];
    int my, g;
    CatItem found[SEARCH_BY_TARGET];
    int n;

    pthread_mutex_lock(&searchLock);
    if (nextTarget >= nTargets || !searchRequest[0]) {
      threadsLive--;
      pthread_mutex_unlock(&searchLock);
      return NULL;
    }
    my = nextTarget++;
    a = targets[my];
    g = gen;
    snprintf(term, sizeof term, "%s", searchRequest);
    pthread_mutex_unlock(&searchLock);

    n = queryTarget(&a, term, found, SEARCH_BY_TARGET);

    pthread_mutex_lock(&searchLock);
    // Geracao velha = o dono digitou outra coisa enquanto isto voltava. O
    // resultado nasceu obsoleto; descartar e mais barato que mostrar e trocar.
    if (g == gen) {
      memcpy(resTarget[my].items, found, sizeof(CatItem) * (size_t)n);
      resTarget[my].n = n;
      resTarget[my].gen = g;
      snprintf(searchTerm, sizeof searchTerm, "%s", term);
    }
    pthread_mutex_unlock(&searchLock);
  }
}

void desc_fetch(const char *term) {
  int k, missing;
  if (!term) return;
  pthread_mutex_lock(&searchLock);
  if (!strcmp(term, searchRequest)) { pthread_mutex_unlock(&searchLock); return; }
  snprintf(searchRequest, sizeof searchRequest, "%s", term);
  gen++;
  nextTarget = 0;
  // Zera a contagem, nao os itens: a tela pode estar desenhando o quadro
  // corrente e ler item pela metade seria pior que uma fileira a menos.
  for (k = 0; k < SEARCH_TARGETS; k++) resTarget[k].n = 0;
  missing = SEARCH_THREADS - threadsLive;
  pthread_mutex_unlock(&searchLock);

  // Fios sob demanda: os que ja estao vivos pegam os alvos novos sozinhos,
  // porque leem `nextTarget` sob a trava a cada volta.
  for (k = 0; k < missing; k++) {
    pthread_t t;
    pthread_mutex_lock(&searchLock); threadsLive++; pthread_mutex_unlock(&searchLock);
    if (pthread_create(&t, NULL, threadSearch, NULL) != 0) {
      pthread_mutex_lock(&searchLock); threadsLive--; pthread_mutex_unlock(&searchLock);
    } else {
      pthread_detach(t);
    }
  }
}

int desc_search_gen(void) {
  int g;
  pthread_mutex_lock(&searchLock);
  g = gen;
  pthread_mutex_unlock(&searchLock);
  return g;
}

int desc_search_n_targets(void) { return nTargets; }

int desc_search_target_n(int target, const char *term) {
  int n = 0;
  pthread_mutex_lock(&searchLock);
  if (target >= 0 && target < nTargets && term && !strcmp(term, searchTerm) &&
      resTarget[target].gen == gen)
    n = resTarget[target].n;
  pthread_mutex_unlock(&searchLock);
  return n;
}

const char *desc_search_target_title(int target) {
  return (target >= 0 && target < nTargets) ? targets[target].title_text : "";
}
const char *desc_search_target_addon(int target) {
  return (target >= 0 && target < nTargets) ? targets[target].addon : "";
}

int desc_search_target_item(int target, int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&searchLock);
  if (dst && target >= 0 && target < nTargets && i >= 0 && i < resTarget[target].n) {
    memcpy(dst, &resTarget[target].items[i], sizeof *dst);
    ok = 1;
  }
  pthread_mutex_unlock(&searchLock);
  return ok;
}

// Compatibilidade com quem ainda pergunta "quantos no total".
int desc_search_n(const char *term) {
  int k, t = 0;
  for (k = 0; k < nTargets; k++) t += desc_search_target_n(k, term);
  return t;
}


static int fetching;
int desc_search_loading(void) {
  int pending;
  pthread_mutex_lock(&searchLock);
  pending = threadsLive > 0 || (nTargets == 0 && fetching);
  pthread_mutex_unlock(&searchLock);
  return pending;
}
// Identidade da montagem em voo. Troca de conta/perfil/config invalida o fio
// antigo antes que ele publique ou grave um snapshot privado no contexto novo.
static volatile unsigned layoutGen;
// Lido pelo fio de montagem no fim do ciclo e escrito pelo laco principal.
// `volatile` porque sao fios diferentes; nao ha corrida real de valor — o pior
// caso e uma remontagem a mais, que e barata perto de perder o pedido.
static volatile int repeatToEnd;
// GERACAO DO PEDIDO DE REMONTAGEM, e a razao dela existir esta medida.
//
// `repeatToEnd` sozinho nao distingue duas coisas muito diferentes: um pedido
// que chegou ANTES de o ciclo ler a lista de addons — e que portanto ja foi
// atendido por este mesmo ciclo — de um que chegou DEPOIS, e que exige outra
// volta.
//
// MEDIDO na C9, arranque com conta: sync publica os addons da conta em ~2 s, o
// ciclo comeca em 0,9 s e so chega aos manifestos em ~7 s. Ou seja o ciclo em
// curso JA leu a lista nova — e mesmo assim a marca fazia uma segunda volta
// completa, com 14 s de Trakt e manifestos refeitos, terminando em t=40 s em
// vez de t=18 s. A segunda volta produzia exatamente o mesmo resultado da
// primeira: da para conferir no log, as duas linhas de `[desc] catalogos:` sao
// identicas.
static volatile unsigned genRequested;
static unsigned genRead;
// A VOLTA NO AR JA LEU A LISTA DE ADDONS? Sob listLock junto com genRead,
// e e o que desc_repeat_addons consulta para decidir se o pedido ainda e
// atendido por esta volta (nao leu: vai ler a lista nova) ou se ela esta
// condenada (ja leu a velha).
//
// MEDIDO na C9 do dono (1.4.6-dev), escolhendo o perfil 1: "montar: inicio" e
// "[sync] addons: perfil 1 -> 12 line(s)" no MESMO segundo, a lista lida ~12 s
// depois (depois do Trakt) — portanto a nova —, e mesmo assim a volta inteira
// (45 s: Trakt, 30 s de manifestos, catalogos) foi descartada no fim porque o
// pedido do sync tinha trocado layoutGen. Depois, uma segunda volta
// completa.
static pthread_mutex_t listLock = PTHREAD_MUTEX_INITIALIZER;
static int listReadInBack;
// O QUE ESTA NA TELA E PARCIAL: publicado em partes por uma volta que nao
// chegou ao fim (condenada no meio, ou ainda no ar). A volta seguinte continua
// publicando em partes por cima disso em vez de montar em silencio: sem isto,
// a volta recomecada via cat_n() > 0 (o "Continuar" que a condenada publicou)
// e so mostrava as fileiras da rede no fim.
static volatile int partialInScreen;
// Ver desc_catalogs_outside em discovery.h.
static int catalogsOutside;
// Quantos catalogos NAO DESLIGADOS o teto impediu de pedir na ultima montagem,
// sem o clamp de catalogsOutside. Ver o uso em desc_rebuild_rows.
static int catalogsNotRequests;
static pthread_t thread, threadEp;
static int epItem = -1, epTemp, threadEpLive;

int desc_fetching(void) {
  int v;
  pthread_mutex_lock(&searchLock);
  v = (threadsLive > 0);
  pthread_mutex_unlock(&searchLock);
  return v;
}

// Um item do catalogo montado a partir de um meta do Stremio. Devolve 1 se
// deu para aproveitar (precisa de nome e de alguma arte).
// O TIPO COMO ELE APARECE NA TELA. Tres formas, porque as tres telas pedem
// coisas diferentes: singular na linha de genero do card, plural no titulo da
// fileira (e o que o app web escreve — "Canais de TV - Canais"), e o rotulo
// CRU em ingles so para nao repetir o sufixo quando o proprio addon ja o
// escreveu no nome.
//
// Antes disto tudo que nao fosse "series" era FILME, e um canal de TV ao vivo
// aparecia como "Filme" na linha de genero e "- Filme" no titulo da fileira
// (issue #37). Os tipos que o Stremio usa para canal sao `channel` e `tv`; os
// dois chegam nos addons do dono.
static int ehChannel(const char *kind) {
  return kind && (!strcmp(kind, "channel") || !strcmp(kind, "tv"));
}
static const char *labelKindSing(const char *kind) {
  if (ehChannel(kind)) return "Channel";
  return strcmp(kind, "series") ? "Filme" : "TV Show";
}

static int ofMeta(const char *ini, const char *end_pos, const char *kind, CatItem *d) {
  char v[900];
  memset(d, 0, sizeof *d);
  if (!js_text(ini, end_pos, "name", d->title_text, sizeof d->title_text)) return 0;
  // O poster e o unico obrigatorio: sem ele o card fica um retangulo cinza.
  if (!js_text(ini, end_pos, "poster", d->poster, sizeof d->poster)) return 0;
  js_text(ini, end_pos, "background", d->backdrop, sizeof d->backdrop);
  snprintf(d->backdropCatalog, sizeof d->backdropCatalog, "%s", d->backdrop);
  if (strstr(d->backdrop, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);
  if (strstr(d->backdrop, "media.trakt.tv/"))
    snprintf(d->backdropTrakt, sizeof d->backdropTrakt, "%s", d->backdrop);
  js_text(ini, end_pos, "logo", d->logo, sizeof d->logo);
  // LOGO IGUAL AO POSTER NAO E LOGO. MEDIDO no catalogo gravado da C9 em 18/09:
  // o Xperience manda, para "O Fim da Rua", o MESMO arquivo do TMDB
  // (4kfDP13cYwCx55YP2gLGtcUFZlC.jpg) em `poster` e em `logo` — e um addon
  // preenchendo o campo com o que tem quando nao tem logo. O app confiava e
  // desenhava o poster onde vai a arte do titulo: no hero da home e na pagina
  // do titulo aparecia uma capa pequena no lugar do logo. O dono viu e
  // perguntou por que. Sem logo, o hero escreve o NOME em texto (ver home.c),
  // que e o comportamento certo e ja existia — so nao era alcancado.
  if (d->logo[0] && !strcmp(d->logo, d->poster)) d->logo[0] = 0;
  // LOGO EM SVG TAMBEM NAO ENTRA — o decodificador nao rasteriza vetor, e o
  // FALHOU gravado no tex deixava o titulo sem arte para sempre. Sem logo o
  // hero escreve o nome, que e o fallback certo e ja existente.
  if (ehSvg(d->logo)) d->logo[0] = 0;
  // O TMDB serve o backdrop em /original/, que e 3840x2160. O download nem e o
  // problema (268 KB contra 201 KB do w1280) — o problema e o DECODIFICADO:
  // 8,3 MP viram 33 MB em RAM, mais outros 33 MB na conversao de formato, antes
  // de o SDL_BlitScaled reduzir para o teto de 1920. Num nucleo fraco isso e
  // ~0,5 s por arte, e a cada troca de heroi. Em w1280 sao 3,7 MB e ~9x menos
  // trabalho; o heroi e desenhado a 1920, entao amplia 1,5x — com o degrade e o
  // texto por cima, a diferenca nao aparece, e o tranco aparecia.
  //
  // Feito por reescrita de URL e nao pedindo outro campo porque o Cinemeta so
  // devolve este; a escada do TMDB e w300/w780/w1280/original.
  { char *o = strstr(d->backdrop, "/t/p/original/");
    if (o) {
      char new_one[sizeof d->backdrop];
      snprintf(new_one, sizeof new_one, "%.*s/t/p/w1280/%s",
               (int)(o - d->backdrop), d->backdrop, o + 14);
      snprintf(d->backdrop, sizeof d->backdrop, "%s", new_one);
    } }
  if (!d->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  // A variante de catálogo é a mesma arte que alimenta o card, já com a
  // dimensão segura para a TV. O TMDB/Trakt ficam em campos separados quando
  // chegam por seus próprios caminhos.
  snprintf(d->backdropCatalog, sizeof d->backdropCatalog, "%s", d->backdrop);
  if (d->backdropTmdb[0] && strstr(d->backdropTmdb, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);

  if (!js_text_root_em(ini, end_pos, "id", d->imdb, sizeof d->imdb))
    js_text_root_em(ini, end_pos, "imdb_id", d->imdb, sizeof d->imdb);
  snprintf(d->kind, sizeof d->kind, "%s", kind);
  // O TIPO DO PROPRIO ITEM VENCE O DO CATALOGO. Catalogo de anime do
  // AIOMetadata declara `type: "anime"` (simkl.trending.anime, mal.*), e o app
  // inteiro decide filme x serie por `tipo == "series"`: "anime" virava filme,
  // o /meta ia ao Cinemeta como /meta/movie/tt13293588 e voltava "My Way Home"
  // (1965, dir. Miklos Jancso) — o detalhe do Mushoku Tensei sem episodios e
  // com o diretor de outro titulo (relato do Mizikashi1, v1.4.2). Cada meta do
  // Stremio traz o proprio `type`; quando ele e filme ou serie, e ele que vale.
  // Na raiz do item: `trailers[]` tambem tem "type" ("Trailer").
  { char own[16];
    if (js_text_root_em(ini, end_pos, "type", own, sizeof own) &&
        (!strcmp(own, "movie") || !strcmp(own, "series")))
      snprintf(d->kind, sizeof d->kind, "%s", own);
    kind = d->kind; }
  // O ID DO TMDB QUE O CATALOGO JA TRAZ (23/09/2026). O Cinemeta manda
  // `moviedb_id` em cada item do catalogo — 49 de 49 filmes e 49 de 50 series
  // do topo, e nos 29 conferidos ele e o mesmo id que o /find devolve. Com ele
  // a arte do TMDB no destaque nao paga o /find (art_fallback.c). So filme e
  // serie: o id e de /movie ou /tv, e um canal nao tem nenhum dos dois.
  if (!strcmp(kind, "movie") || !strcmp(kind, "series")) {
    long mdb = (long)js_num(ini, end_pos, "moviedb_id", 0.0);
    if (mdb > 0) d->tmdb = mdb;
  }
  // O PAIS, que o catalogo do Cinemeta tambem traz ("Japan", "United States,
  // Canada"). O /meta regrava ao abrir; aqui ele serve a fonte "Anime" do
  // destaque, que so vale para Animacao + Japao (hero_art.c).
  js_text(ini, end_pos, "country", d->country, sizeof d->country);

  { // genero: "Filme · Acao · Drama"
    const char *g = js_array(ini, end_pos, "genres");
    char g1[48] = "", g2[48] = "";
    if (g) {
      const char *f1 = js_end(g);
      (void)f1;
      // elementos de texto: copiar direto do array
      { const char *p = g; int k = 0;
        while (p && k < 2) {
          char tmp[48]; size_t n = 0;
          if (*p != '"') break;
          p++;
          while (*p && *p != '"' && n + 1 < sizeof tmp) tmp[n++] = *p++;
          tmp[n] = 0;
          // Traduz AQUI, na entrada: o campo `genero` do CatItem e usado por
          // varias telas e todas mostrariam o ingles se a traducao ficasse no
          // desenho.
          if (k == 0) snprintf(g1, sizeof g1, "%s", desc_genre_pt(tmp));
          else        snprintf(g2, sizeof g2, "%s", desc_genre_pt(tmp));
          k++;
          p++;
          while (*p == ' ') p++;
          if (*p != ',') break;
          p++;
          while (*p == ' ') p++;
        } }
    }
    snprintf(d->genre_name, sizeof d->genre_name, "%s%s%s%s%s",
             i18n(labelKindSing(kind)),
             g1[0] ? "  \xc2\xb7  " : "", g1,
             g2[0] ? "  \xc2\xb7  " : "", g2);
  }
  v[0] = 0;
  js_text(ini, end_pos, "releaseInfo", v, sizeof v);
  { char dur[24] = "";
    js_text(ini, end_pos, "runtime", dur, sizeof dur);
    // "2024–" vira "2024": o travessao de serie em andamento polui a linha.
    { char *tr = strstr(v, "\xe2\x80\x93"); if (tr) *tr = 0; }
    snprintf(d->meta, sizeof d->meta, "%.20s%s%.20s", v,
             (v[0] && dur[0]) ? "  \xc2\xb7  " : "", dur); }
  js_text(ini, end_pos, "description", d->synopsis, sizeof d->synopsis);
  // NAO INVENTAR CLASSIFICACAO. Aqui havia um `"14"` cravado, e o efeito era
  // que TODO titulo vindo da rede exibia o selo "14" — o Cinemeta nao manda
  // classificacao etaria, e o valor de reserva virou uma constante disfarcada
  // de dado, desenhada com a mesma confianca de um campo real.
  //
  // Vazio e a resposta honesta: drawBadgeMeta ja e guardado por
  // `classificacao[0]` no chamador (detail.c), entao o selo simplesmente nao
  // aparece enquanto nao houver valor. Quem preenche de verdade e a ficha do
  // TMDB em extras.c (release_dates -> certification), que chega depois.
  d->age_rating[0] = 0;
  { double rating = js_num(ini, end_pos, "imdbRating", 0.0);
    d->rating = (int)(rating * 10.0 + 0.5) / 1; }
  if (d->rating > 99) d->rating /= 10;
  series_alias_apply(d);
  return 1;
}

// Synthetic "addon base" of the Trakt rows. Never a URL: readCatalog and the
// "See all" thread answer it from trakt.c.
#define TRAKT_BASE "trakt:"
static void extraPadOf(const char *base, const char *kind, const char *id,
                       char *dst, size_t size);

// Le um catalogo (movie|series) de um addon e acrescenta ao vetor.
//
// `respondeu` (pode ser NULL) separa os dois zeros que sairiam iguais: 0 com
// resposta e "o catalogo esta VAZIO hoje", 0 sem resposta e "o addon nao
// respondeu em 8 s". Do lado de fora os dois viravam a mesma fileira ausente, e
// era exatamente por isso que nao dava para dizer o que falhou num arranque.
static int readCatalog(const char *base, const char *kind, const char *id,
                       CatItem *out2, int max, int howmany, int *answered) {
  char url[900];
  char *body_text;
  const char *p;
  int n = 0;
  if (answered) *answered = 0;
  if (!strcmp(base, TRAKT_BASE))
    return trakt_row(id, kind, out2, max < howmany ? max : howmany, answered);
  { char xp[160];
    extraPadOf(base, kind, id, xp, sizeof xp);
    if (xp[0]) snprintf(url, sizeof url, "%s/catalog/%s/%s/%s.json", base, kind, id, xp);
    else       snprintf(url, sizeof url, "%s/catalog/%s/%s.json", base, kind, id); }
  // 8 s e nao 25: um addon fora do ar segurava um dos tres fios por 25 s, e a
  // fileira dele atrasa TODAS as seguintes porque a montagem caminha em ordem.
  // E a mesma licao ja registrada no cache de texturas — la o timeout caiu de
  // 25 para 8 pelo mesmo motivo, com duas URLs mortas travando os dois fios de
  // decode. Um catalogo que nao responde em 8 s nao vai responder.
  body_text = net_download(url, 8);
  if (!body_text) return 0;
  if (answered) *answered = 1;
  p = js_array(body_text, NULL, "metas");
  while (p && n < max && n < howmany) {
    const char *f = js_end(p);
    if (ofMeta(p, f, kind, &out2[n])) n++;
    p = js_next(f);
  }
  free(body_text);
  return n;
}

// --- fileiras da home: catalogos declarados pelos addons ---------------------
// Isto substitui a lista PREF fixa de quatro catalogos. O app web nao tem
// fileira fixa: cada fileira e um catalogo declarado no manifesto de um addon,
// e a ordem/visibilidade/nome saem de `homeCatalogPrefs`. Ver o comentario
// grande em catalog.h, que traz o algoritmo de sortAndFilterRowsInternal.

// Teto de catalogos declarados somando TODOS os addons.
//
// Era 64, e o Xperience sozinho declara 64 — o `nDecl < DECL_MAX` do laco
// parava ali, e AIOStreams e Akashi TV nunca tinham o manifesto sequer lido.
// Nem as fileiras deles apareciam na home, nem os catalogos de busca deles
// existiam: o app se comportava como se o dono tivesse instalado um addon so.
// O sintoma que chegou primeiro foi a busca ("nao procura em todos os
// catalogos"), mas o teto cortava tudo.
// 512, nao mais 256: issue #42(a), "some rows were not showing no matter
// what". A cota por addon (DECL_MAX/nAd, logo abaixo) ja resolveu o addon
// SOZINHO tomando tudo; o que ela nao resolve e o TOTAL — com muitos addons
// modestos (nenhum sozinho estoura a cota) a SOMA dos catalogos legitimos
// passava de 256 e os ultimos, por addon, eram cortados mesmo cabendo de
// sobra na memoria (Decl tem ~950 bytes; 512 custam ~475 KB, uma unica vez,
// por ciclo). 512 nao e "o numero certo" — nao ha um; e so mais folga antes de
// o mesmo corte voltar a acontecer com addons de sobra.
#define DECL_MAX 512
// Quantos itens cada fileira mostra. A home desenha no maximo MAX_CARDS (12) e
// buscar mais e trafego que ninguem ve.
#define MAX_BY_ROW 12

// rowsBuilt = as janelas do bloco QUE ESTA PUBLICADO, e nada alem disso.
// desc_rebuild_rows republica este vetor por cima do bloco da tela sem
// trocar os itens, entao um `ini` daqui que foi calculado sobre OUTRO lote
// aponta para itens alheios. Medido na LG C9 (log da integracao com o Codex):
// a montagem descartada pela troca de geracao deixava aqui as janelas do lote
// que foi para o free(); o sync remontava por cima do catalogo do PACOTE e
// "Amigos assistindo" (ini=12 n=2) virava "The Martian"/"Project Hail Mary"
// sem nome. Por isso build() monta em rowsBatch e so copia para ca junto com
// o cat_set_all que publica aquele mesmo lote. tests/homejanelas.sh.
static CatRow rowsBuilt[CAT_ROW_MAX];
static int nRowsBuilt;
static CatRow rowsBatch[CAT_ROW_MAX];
static int nRowsBatch;

typedef struct {
  char key2[192];      // homeCatalogKey:        <addonId>_<tipo>_<catalogoId>
  char disable[352];  // homeCatalogDisableKey: <base>_<tipo>_<catalogoId>_<nome>
  char title_text[96];
  char kind[8];
  char id[96];
  const char *base;
  // 1 quando o catalogo aceita BUSCA. O manifesto declara isso em
  // `extra: [{name:"search"}]` (formato novo) ou `extraSupported: ["search"]`
  // (antigo) — os addons do dono usam os dois.
  int searchable;
  // 1 quando o manifesto marca o extra `search` como `isRequired` — ou seja, o
  // catalogo so responde a quem digitou um termo, e a home nao tem termo. Ele
  // continua servindo a BUSCA; o que ele nao pode e virar fileira. Ver a nota
  // em requiresSearch(), inclusive por que isto NAO vale para os outros extras.
  int requiresStop;
  char nameAddon[64];   // "Xperience", para a linha "de <addon>" no resultado
} Decl;

// Preferencias do dono, o equivalente local de `homeCatalogPrefs`. Arquivo de
// texto porque o do app web e um localStorage de outro processo — a mesma razao
// que ja valia para o progresso: aquele arquivo pertence a quem o mantem aberto,
// e escrever nele de fora corromperia o estado.
//
//   ordem     <chave>
//   desligada <chave-ou-chave-de-desativar>
//   titulo    <chave><TAB><titulo>
#define PREF_MAX 64
static char prefOrder[PREF_MAX][192];   static int nPrefOrder;
static char prefOff[PREF_MAX][352];     static int nPrefOff;
static struct { char key2[192], title_text[96]; } prefTitle[PREF_MAX];
static int nPrefTitle;
static void readPrefs(void) {
  char path_str[600], line[600];
  FILE *f;
  nPrefOrder = nPrefOff = nPrefTitle = 0;
  if (!dirArtDesc[0]) return;
  snprintf(path_str, sizeof path_str, "%s/fileiras.txt", dirArtDesc);
  f = fopen(path_str, "r");
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    char *end_pos = line + strlen(line);
    char *arg;
    while (end_pos > line && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
    if (!line[0] || line[0] == '#') continue;
    arg = strchr(line, ' ');
    if (!arg) continue;
    *arg++ = 0;
    while (*arg == ' ') arg++;
    if (!strcmp(line, "ordem") && nPrefOrder < PREF_MAX) {
      snprintf(prefOrder[nPrefOrder++], 192, "%s", arg);
    } else if (!strcmp(line, "desligada") && nPrefOff < PREF_MAX) {
      snprintf(prefOff[nPrefOff++], 352, "%s", arg);
    } else if (!strcmp(line, "titulo") && nPrefTitle < PREF_MAX) {
      char *tab = strchr(arg, '\t');
      if (!tab) continue;
      *tab++ = 0;
      snprintf(prefTitle[nPrefTitle].key2, 192, "%s", arg);
      snprintf(prefTitle[nPrefTitle].title_text, 96, "%s", tab);
      nPrefTitle++;
    }
  }
  fclose(f);
  printf("[desc] row prefs: %d in order, %d off, %d renamed\n",
         nPrefOrder, nPrefOff, nPrefTitle);
}

// A conferencia e contra DUAS chaves, como no web: quem desliga pela tela de
// ajustes grava a chave de desativar (que carrega a URL base e o nome), e quem
// desliga pela ordenacao grava a chave curta.
// O catalogo JA APARECE DENTRO DE UMA PASTA DE COLECAO?
//
// Um addon como o Xperience declara centenas de catalogos, e as colecoes da
// conta agrupam justamente esses mesmos catalogos em pastas. Sem esta pergunta a
// home montava as DUAS coisas: a pasta (uma fileira de atalhos) e, soltos, os
// catalogos que estao dentro dela. O relato descreve exatamente isso — "em vez
// de manter cada colecao como uma fileira, o Nuvio cria fileiras extras para os
// conteudos de dentro" — e o efeito colateral e pior que a duplicata: com teto
// de 16 fileiras, as repetidas consomem as vagas e empurram para fora as
// colecoes que ainda nao entraram. Issue #18.
//
// So conta quando a colecao esta VISIVEL como fileira. Uma pasta cujo grupo foi
// desligado nao pode engolir o catalogo dela junto — senao desligar a colecao
// faria o conteudo sumir de vez, em vez de voltar a aparecer solto.
// Quantos catalogos a regra abaixo barrou JA NA DECLARACAO, no ciclo corrente.
// A linha [col] contava so o que era barrado na remontagem e por isso dizia
// "engolidas=0" enquanto o engolimento acontecia — mais cedo, em outro ponto.
// Um contador que mede metade do caminho ja me custou uma rodada.
static int swallowedInDecl;

// A VISIBILIDADE DO GRUPO FAZ PARTE DA PERGUNTA, E EU JA A TIREI UMA VEZ.
//
// Tentacao (minha, em 2026-09-09): o nome diz "esta dentro de uma colecao?" e
// o teste de visibilidade parece sobra. Tirei, e quebrei a home do dono na
// mesma tarde. O caso dele, direto do `fileirasui.txt` da C9:
//
//   linha collection_4fdc51c9-…                     1  0  1  Trending
//   linha app.xperience.…_movie_trending_movies     0  2  1  Trending - Filme
//
// (o primeiro numero e `oculta`.) Ele escondeu a COLECAO "Trending" e manteve
// a FILEIRA "Trending - Filme" ligada, na posicao dela, antes de "Directors".
// Sao duas escolhas independentes e as duas sao dele. Engolir o catalogo
// porque ele pertence a uma colecao escondida apaga a fileira que a pessoa
// deixou ligada de proposito — foi exatamente o que aconteceu.
//
// Entao a regra e: a colecao so representa o catalogo ENQUANTO ela aparece.
// Escondida, ela nao representa ninguem, e o catalogo volta a se representar.
// Isso NAO e o #18: la a queixa e sobre colecao dividida em varias fileiras
// com o grupo VISIVEL, e nesse caminho o teste abaixo devolve 1 e engole.
static int insideOfCollectionVisibleBase(const char *base, const char *kind,
                                      const char *id) {
  const ColFolder *f;
  char keyGroup[96];
  if (!base || !base[0]) return 0;
  f = col_by_catalog(base, kind, id);
  if (!f) return 0;
  col_key_group(f->group, keyGroup, sizeof keyGroup);
  if (row_hidden(keyGroup) ||
      (cat_order_hidden(keyGroup, keyGroup) && !row_on_local(keyGroup))) return 0;
  return 1;
}

static int insideOfCollectionVisible(const Decl *d) {
  return insideOfCollectionVisibleBase(d->base, d->kind, d->id);
}

// The Trakt rows offered to the rows sheet. Only while Trakt is linked; the
// personal lists cost one GET, cached for 10 minutes in trakt.c.
static int traktDecls(Decl *v, int max) {
  static const struct { const char *which, *kind, *title_text; } PINNED[] = {
    { "watchlist",       "movie",  "Trakt · Watchlist · Movies" },
    { "watchlist",       "series", "Trakt · Watchlist · Shows" },
    { "recommendations", "movie",  "Trakt · Recommended · Movies" },
    { "recommendations", "series", "Trakt · Recommended · Shows" },
    { "collection",      "movie",  "Trakt · Collection · Movies" },
    { "collection",      "series", "Trakt · Collection · Shows" },
  };
  TraktListInfo lst[TRAKT_LISTS_MAX];
  int n = 0, k, nl;
  if (!trakt_active() || max <= 0) return 0;
  for (k = 0; k < (int)(sizeof PINNED / sizeof PINNED[0]) && n < max; k++, n++) {
    Decl *d = &v[n];
    memset(d, 0, sizeof *d);
    snprintf(d->key2, sizeof d->key2, "%s%s_%s", ROW_TRAKT_PREFIX,
             PINNED[k].which, PINNED[k].kind);
    snprintf(d->disable, sizeof d->disable, "%s", d->key2);
    snprintf(d->title_text, sizeof d->title_text, "%s", PINNED[k].title_text);
    snprintf(d->kind, sizeof d->kind, "%s", PINNED[k].kind);
    snprintf(d->id, sizeof d->id, "%s", PINNED[k].which);
    snprintf(d->nameAddon, sizeof d->nameAddon, "Trakt");
    d->base = TRAKT_BASE;
  }
  nl = trakt_lists_personal(lst, TRAKT_LISTS_MAX);
  for (k = 0; k < nl && n < max; k++, n++) {
    Decl *d = &v[n];
    memset(d, 0, sizeof *d);
    snprintf(d->key2, sizeof d->key2, "%slist_%s", ROW_TRAKT_PREFIX, lst[k].id);
    snprintf(d->disable, sizeof d->disable, "%s", d->key2);
    snprintf(d->title_text, sizeof d->title_text, "Trakt · %s", lst[k].name_str);
    snprintf(d->kind, sizeof d->kind, "movie");
    snprintf(d->id, sizeof d->id, "list:%s", lst[k].id);
    snprintf(d->nameAddon, sizeof d->nameAddon, "Trakt");
    d->base = TRAKT_BASE;
  }
  printf("[desc] %d Trakt row(s) offered (%d personal list(s))\n", n, nl);
  return n;
}

static int off(const Decl *d) {
  int i;
  // Trakt rows are opt-in: only what was switched on on this TV.
  if (row_eh_trakt(d->key2)) return !row_on_local(d->key2);
  if (insideOfCollectionVisible(d)) return 1;
  // Uma conta que gravou a selecao da Home (inclusive zero linhas) ou que
  // trouxe colecoes configuradas nao escolheu automaticamente as centenas de
  // catalogos do manifesto. Eles continuam disponiveis para Busca, mas nao
  // viram pedidos de fileira sem uma escolha explicita na conta ou nesta TV.
  if ((cat_order_has_config() || col_has_account()) &&
      !cat_order_selected(d->key2) && !row_on_local(d->key2)) return 1;
  // A escolha feita NA TV (Ajustes -> Fileiras da Home) vem primeiro. Ela e
  // local de proposito e nunca sobe para a conta — a trava esta no topo de
  // cat_order.h e repetida em rows.h. Sem esta precedencia, desligar uma
  // fileira aqui seria desfeito pelo proximo ciclo de sync.
  if (row_hidden(d->key2)) return 1;
  // A conta manda junto com o arquivo local, nao no lugar dele: quem desligou
  // uma fileira no app web ve a TV concordar, e quem desligou so na TV
  // continua valendo.
  if (cat_order_hidden(d->key2, d->disable) && !row_on_local(d->key2)) return 1;
  for (i = 0; i < nPrefOff; i++)
    if (!strcmp(prefOff[i], d->key2) || !strcmp(prefOff[i], d->disable)) return 1;
  return 0;
}

// formatCatalogRowTitle (js/ui/screens/home/homeUtils.js:62): primeira letra
// maiuscula e, se o nome ja NAO termina com o rotulo do tipo, " - <tipo>".
// E por isso que a home mostra "For You - Filme" e nao "for you".
static void formatTitle(const char *name_str, const char *kind, char *dst, size_t size) {
  const char *label2 = i18n(ehChannel(kind) ? "Channels"
                            : strcmp(kind, "series") ? "Filme" : "S\xc3\xa9rie");
  const char *raw    = ehChannel(kind) ? "Channels"
                     : strcmp(kind, "series") ? "Movie" : "Series";
  size_t ln = strlen(name_str), lr = strlen(label2), lc = strlen(raw);
  int alreadyHas = 0;
  if (!name_str[0]) { snprintf(dst, size, "%s", label2); return; }
  if (ln >= lr && !strcasecmp(name_str + ln - lr, label2)) alreadyHas = 1;
  if (ln >= lc && !strcasecmp(name_str + ln - lc, raw))    alreadyHas = 1;
  if (alreadyHas) snprintf(dst, size, "%s", name_str);
  else       snprintf(dst, size, "%s - %s", name_str, label2);
  if (dst[0] >= 'a' && dst[0] <= 'z') dst[0] = (char)(dst[0] - 32);
}

// Le <base>/manifest.json e acrescenta os catalogos declarados.
// `totalReal`, quando nao NULL, recebe quantos catalogos com tipo+id validos
// o manifesto declara DE VERDADE — inclusive os que passaram de `max` e nao
// couberam em `saida`. Sem isto nao ha como o chamador (a cota por addon, mais
// abaixo) DIZER quantos catalogos ficaram de fora por cota em vez de fingir
// que o addon so tinha `max` mesmo — issue #42(a), "some rows were not
// showing no matter what": a pessoa via o log dizer "8 catalog(s)
// declarado(s)" para um addon que na verdade declara 40, sem nada apontando
// que os outros 32 foram cortados aqui e nao em lugar nenhum que ela pudesse
// mudar.

// --- MANIFESTOS BAIXADOS ANTES, E EM PARALELO ---------------------------------
//
// MEDIDO na LG: "manifestos lidos" chegava 7 s depois de "amigos assistindo",
// e nesses 7 s a home ja estava montada esperando — porque os manifestos so
// comecavam DEPOIS de o Trakt terminar, e ainda um de cada vez. Nenhuma das
// duas esperas e necessaria: o manifesto de um addon nao depende do Trakt nem
// do manifesto do addon do lado.
//
// Entao a busca comeca no PRIMEIRO instante de build(), em fios proprios, e o
// laco de leitura (que continua sequencial, porque a COTA de declaracoes
// depende da ordem e da sobra do addon anterior) so espera o que ainda nao
// chegou. Com os 4 addons desta TV o download inteiro cabe dentro do tempo do
// Trakt.
//
// A lista de addons pode ser trocada pelo sync no meio do caminho: por isso a
// URL e COPIADA na largada e o corpo so e entregue a quem pedir exatamente
// aquela URL. Um addon trocado no meio simplesmente nao acha o seu corpo aqui
// e baixa como antes — mais lento, nunca errado.
#define MANI_MAX  32
#define MANI_THREADS  4
#define MANI_CACHE_MAX 12
static struct {
  char  url[ADD_REQUEST_URL_MAX];
  char *body_text;
  int   ready;      // 1 = tentativa terminada (corpo pode ser NULL)
} mani[MANI_MAX];

// CACHE DE CORPO DE MANIFESTO ENTRE CICLOS.
//
// Sem isto, maniDrop() liberava os corpos da volta anterior e re-baixava
// TODOS os manifestos a cada desc_repeat() — inclusive os de addons
// desligados, que continuam sendo lidos porque a BUSCA os procura (ver
// readManifest). O custo e N HTTP GET por ciclo, e e o overhead que o dono
// viu no log como "recarrega tudo de novo, inclusive os desativados".
//
// A cache guarda uma COPIA propria (strdup) do corpo, key por URL + versao da
// lista de addons. A versao sobe a qualquer mudanca na lista (ligar/desligar,
// instalar, remover, addons_set_list), e como a posicao de um addon na
// lista pode mudar junto com a versao, a invalidacao por versao e a unica
// que e segura por posicao — e ela cobre o caso comum (sync periodico com a
// lista identica, desc_repeat disparado por troca de credencial Trakt): ai a
// versao nao muda, todas as URLs batem, e nenhum manifesto e re-baixado.
//
// LIMITE DE MEMORIA: so cacheia corpos menores que MANI_CACHE_BYTES. O
// Xperience declara 605 catalogos e o manifesto dele passa de 200 KB; num
// aparelho Samsung com 6,7 MiB de heap livre (medido, issue #69) guardar 12
// desses seria 2,4 MB persistentes — arriscado. Corpos grandes ficam de fora
// e re-baixam a cada ciclo, como antes; sao a minoria e o custo de baixa-los
// e o mesmo de hoje. Com o teto de 128 KB o pior caso e ~1,5 MB (12 x 128 KB),
// e na pratica ~300 KB (manifestos tipicos tem <30 KB).
#define MANI_CACHE_BYTES (128 * 1024)
static struct {
  char    url[ADD_REQUEST_URL_MAX];
  unsigned version;
  char   *body_text;
} maniCache[MANI_CACHE_MAX];

static int  maniN;
static pthread_mutex_t maniLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  maniCond  = PTHREAD_COND_INITIALIZER;
static int  maniNext;
// A volta a que os fios pertencem. Um fio de uma volta ANTERIOR — que sobra
// quando a lista de addons muda no meio e ninguem pede aquele corpo — nao pode
// gravar em cima da tabela desta volta nem marcar `pronto` no lugar de outro
// addon. Ele descobre que ficou para tras aqui, joga o proprio download fora e
// sai.
static unsigned maniGen;
static unsigned maniVersion;
static void registerSearchesManifest(int iAddon, const char *base,
                                    const char *body_text);

// --- cache de corpo de manifesto -------------------------------------------
// maniTake/readManifest tomam posse do corpo e o liberam. A cache guarda uma
// COPIA propria (strdup) sob maniLock, independente do ciclo de vida de
// mani[] — que e de uma volta so. As duas funcoes abaixo rodam sob maniLock.
static int maniCacheFind(const char *url, unsigned version) {
  int i;
  for (i = 0; i < MANI_CACHE_MAX; i++)
    if (maniCache[i].body_text && maniCache[i].version == version &&
        !strcmp(maniCache[i].url, url))
      return i;
  return -1;
}

// Coloca `corpo` (já alocado) na cache, associado a `url`+`versao`. Se a cache
// estiver cheia, reutiliza a entrada mais antiga (versao diferente ou a primeira
// com corpo). Devolve 1 se guardou. Nao duplica `corpo`: toma posse dele.
static int maniCachePlace(const char *url, unsigned version, char *body_text) {
  int i, target = -1;
  if (!body_text) return 0;
  for (i = 0; i < MANI_CACHE_MAX; i++) {
    if (!maniCache[i].body_text) { target = i; break; }
    // Entrada com versao diferente e stale: reutiliza.
    if (maniCache[i].body_text && maniCache[i].version != version) { target = i; break; }
  }
  if (target < 0) target = 0;   // todas vivas: sobrescreve a primeira (LRU simples)
  free(maniCache[target].body_text);
  maniCache[target].body_text = body_text;
  maniCache[target].version = version;
  snprintf(maniCache[target].url, sizeof maniCache[target].url, "%s", url);
  return 1;
}

// API PUBLICA (discovery.h) — unificacao com a sonda de addons.c. Mesma
// tabela, mesma trava; so a copia que sai/entra muda de dono.
char *desc_manifest_cache_get(const char *url, unsigned version) {
  char *copy = NULL;
  int i;
  pthread_mutex_lock(&maniLock);
  i = maniCacheFind(url, version);
  if (i >= 0) {
    size_t n = strlen(maniCache[i].body_text);
    copy = malloc(n + 1);
    if (copy) memcpy(copy, maniCache[i].body_text, n + 1);
  }
  pthread_mutex_unlock(&maniLock);
  return copy;
}

void desc_manifest_cache_store(const char *url, unsigned version, const char *body_text) {
  size_t n;
  char *copy;
  if (!body_text || !*body_text) return;
  n = strlen(body_text);
  if (n >= MANI_CACHE_BYTES) return;   // mesmo teto de memoria do laco interno
  copy = malloc(n + 1);
  if (!copy) return;
  memcpy(copy, body_text, n + 1);
  pthread_mutex_lock(&maniLock);
  maniCachePlace(url, version, copy);   // toma posse da copia, nao do `corpo` recebido
  pthread_mutex_unlock(&maniLock);
}

// Libera toda a cache. Chamada no logout (desc_forget) para nao vazar entre
// contas.
static void maniCacheClear(void) {
  int i;
  pthread_mutex_lock(&maniLock);
  for (i = 0; i < MANI_CACHE_MAX; i++) {
    free(maniCache[i].body_text);
    maniCache[i].body_text = NULL;
    maniCache[i].url[0] = 0;
    maniCache[i].version = 0;
  }
  pthread_mutex_unlock(&maniLock);
}

static void *threadManifest(void *u) {
  unsigned my2 = (unsigned)(uintptr_t)u;
  for (;;) {
    int my;
    char *body_text;
    char url[ADD_REQUEST_URL_MAX];
    pthread_mutex_lock(&maniLock);
    if (my2 != maniGen) {
      pthread_mutex_unlock(&maniLock); return NULL;
    }
    while (maniNext < maniN && mani[maniNext].ready) maniNext++;
    if (maniNext >= maniN) {
      pthread_mutex_unlock(&maniLock); return NULL;
    }
    my = maniNext++;
    snprintf(url, sizeof url, "%s", mani[my].url);
    pthread_mutex_unlock(&maniLock);
    body_text = net_download(url, 20);
    pthread_mutex_lock(&maniLock);
    if (my2 != maniGen) {
      pthread_mutex_unlock(&maniLock); free(body_text); return NULL;
    }
    // A busca pode abrir enquanto Continuar assistindo ainda carrega seus
    // metadados. Registrar os alvos assim que o manifesto chega permite
    // procurar sem esperar a montagem inteira da Home.
    if (body_text && maniVersion == addons_version() && addons_active(my)) {
      char base[600];
      size_t n = strlen(url) - strlen("/manifest.json");
      if (n < sizeof base) {
        memcpy(base, url, n); base[n] = 0;
        registerSearchesManifest(my, base, body_text);
      }
    }
    mani[my].body_text = body_text;
    mani[my].ready = 1;
    // ARMAZENA NA CACHE uma copia propria, se o corpo couber no teto de
    // memoria. A copia vive enquanto a versao da lista nao mudar; o corpo
    // original e consumido por maniTake/readManifest e liberado por eles.
    if (body_text) {
      size_t n = strlen(body_text);
      if (n < MANI_CACHE_BYTES) {
        char *copy = malloc(n + 1);
        if (copy) { memcpy(copy, body_text, n + 1); maniCachePlace(url, addons_version(), copy); }
      }
    }
    pthread_cond_broadcast(&maniCond);
    pthread_mutex_unlock(&maniLock);
  }
}

// Larga o download de todos os manifestos. Volta na hora.
static void maniDrop(void) {
  int nAd = addons_n(), i, created = 0, pending = 0;
  unsigned version = addons_version();
  pthread_t threads[MANI_THREADS];
  pthread_mutex_lock(&maniLock);
  maniVersion = version;
  // Sobra da volta anterior (ninguem pediu, addon trocado no meio): nao pode
  // virar vazamento nem ser entregue como se fosse desta volta.
  for (i = 0; i < maniN; i++) { free(mani[i].body_text); mani[i].body_text = NULL; }
  maniN = nAd > MANI_MAX ? MANI_MAX : nAd;
  for (i = 0; i < maniN; i++) {
    int cache;
    if (!addons_build_url(i, "/manifest.json", mani[i].url,
                          sizeof mani[i].url)) {
      mani[i].ready = 1;
      continue;
    }
    mani[i].ready = 0;
    // CACHE HIT: o manifesto deste addon ja foi baixado numa volta com a
    // MESMA versao da lista (lista inalterada). Reaproveita sem rede. A
    // copia da cache e strdup para mani[i].corpo; a cache mantem a sua e
    // vive para a proxima volta. maniTake/readManifest vao liberar a copia
    // que sai daqui, nao a da cache.
    cache = maniCacheFind(mani[i].url, version);
    if (cache >= 0) {
      size_t n = strlen(maniCache[cache].body_text);
      char *copy = malloc(n + 1);
      if (copy) {
        memcpy(copy, maniCache[cache].body_text, n + 1);
        mani[i].body_text = copy;
        mani[i].ready = 1;
        if (addons_active(i))
          registerSearchesManifest(i, addons_base(i), copy);
      }
    }
  }
  maniNext = 0;
  maniGen++;
  // Ninguem mais espera por um `pronto` que a volta passada deixou pendente.
  pthread_cond_broadcast(&maniCond);
  { unsigned g = maniGen;
    pthread_mutex_unlock(&maniLock);
  if (maniN < 1) return;
  // Slots em cache podem estar nas primeiras posicoes; os fios percorrem
  // toda a fila e pulam esses slots, em vez de deixar o restante em serie.
  for (i = 0; i < maniN; i++) if (!mani[i].ready) pending++;
  for (i = 0; i < MANI_THREADS && i < pending; i++) {
    if (pthread_create(&threads[created], NULL, threadManifest,
                       (void *)(uintptr_t)g) == 0) {
      pthread_detach(threads[created]);
      created++;
    }
  }
  // Sem fio nenhum o corpo fica NULL e `pronto` fica 0: maniTake percebe que
  // ninguem esta baixando e baixa no proprio fio, como sempre foi.
  if (pending && !created) {
    pthread_mutex_lock(&maniLock);
    maniN = 0;
    pthread_cond_broadcast(&maniCond);
    pthread_mutex_unlock(&maniLock);
  }
  }   // fecha o bloco `{ unsigned g = maniGen;`
}

// O corpo do manifesto de `url`, esperando o download largado por maniDrop se
// ele ainda estiver em curso. A posse passa para quem chamou.
static char *maniTake(const char *url) {
  int i;
  char *body_text = NULL;
  pthread_mutex_lock(&maniLock);
  for (i = 0; i < maniN; i++) if (!strcmp(mani[i].url, url)) break;
  if (i < maniN) {
    unsigned g = maniGen;
    // A espera acaba tambem quando a volta vira: nesse caso o corpo daqui nao
    // serve mais a ninguem e quem chamou baixa por conta propria.
    while (!mani[i].ready && g == maniGen)
      pthread_cond_wait(&maniCond, &maniLock);
    if (g == maniGen) { body_text = mani[i].body_text; mani[i].body_text = NULL; }
  }
  pthread_mutex_unlock(&maniLock);
  return body_text;
}

// CATALOGO DE BUSCA NAO PODE VIRAR FILEIRA.
//
// O protocolo Stremio marca em cada `extra` se ele e obrigatorio:
//   "extra":[{"name":"search","isRequired":true}]
// Um catalogo que EXIGE `search` responde vazio ao pedido sem termo que a home
// faz — e a home nao tem termo nenhum para dar. Nada aqui lia esse campo, entao
// esses catalogos viravam fileira, gastavam uma vaga do teto e voltavam vazios
// TODA VEZ, as mesmas. Medido na LG, em toda sessao, com uma delas tendo ate
// ganhado a "vaga garantida" do addon:
//   [desc] vaga garantida: AIOStreams entra em 11 (Debridio TMDB - Search - Filme)
//   [desc] catalogo vazio: Debridio TMDB - Search - Filme
// E parte do "some rows were not showing no matter what" do #42. Eles continuam
// servindo a BUSCA, que e para o que existem — so deixam de fingir que sao
// fileira.
//
// SO `search`, E ISSO E UMA CORRECAO DE UMA REGRA MINHA ANTERIOR. A primeira
// versao cortava QUALQUER extra obrigatorio, e MEDIDO na LG isso derrubou 247
// dos 286 catalogos: addon real declara `{"name":"genre","isRequired":true}` e
// mesmo assim responde a consulta sem genero nenhum. "Christian Bale - Filme"
// era uma dessas — vinha com 12 titulos no log da sessao anterior e sumiu da
// home. Declarar obrigatorio NAO e o mesmo que recusar sem o parametro; a
// unica exigencia que o app sabe que nao consegue satisfazer e o termo de
// busca, porque ele so existe quando alguem digita.
//
// Percorre os objetos de `extra` na faixa deste catalogo. `extraSupported` (o
// formato antigo) e uma lista de STRINGS, sem obrigatoriedade nenhuma.
// REQUIRED NON-SEARCH EXTRA (Roro, 2026-12-07: "some rows didn't work, like
// the ones from Cinemeta"). Cinemeta's "New" catalogs (movie/series `year`)
// declare `genre` as isRequired with the years as options, and its
// `last-videos` / `calendar-videos` require id lists. Asked bare, as the Home
// always did, they answer nothing. Stremio's rule: a required extra WITH
// options is sent with its first option (genre=2026); one WITHOUT options can
// never be a row. Returns 1 with "name=value" in `dst`, -1 for "required and
// unanswerable", 0 when nothing is required.
static int extraRequired(const char *p, const char *f, char *dst, size_t size) {
  const char *ex = js_array(p, f, "extra");
  if (dst && size) dst[0] = 0;
  while (ex && ex < f && *ex == '{') {
    const char *xf = js_end(ex);
    char name_str[48] = "", req[8] = "";
    if (!xf || xf > f) break;
    js_text_root_em(ex, xf, "name", name_str, sizeof name_str);
    { const char *r = strstr(ex, "\"isRequired\"");
      if (r && r < xf) {
        const char *v = r + 12;
        while (*v && (*v == ':' || *v == ' ' || *v == '"')) v++;
        if (!strncmp(v, "true", 4)) snprintf(req, sizeof req, "1");
      } }
    if (req[0] && name_str[0] && strcmp(name_str, "search")) {
      const char *op = js_array(ex, xf, "options");
      char val[96] = "";
      if (op && op < xf) {
        if (*op == '"') {
          const char *q = op + 1; size_t k = 0;
          while (*q && *q != '"' && k + 1 < sizeof val) val[k++] = *q++;
          val[k] = 0;
        } else {
          // A bare number option (some manifests write years unquoted).
          const char *q = op; size_t k = 0;
          while (((*q >= '0' && *q <= '9') || *q == '-' || *q == '.') && k + 1 < sizeof val)
            val[k++] = *q++;
          val[k] = 0;
        }
      }
      if (!val[0]) return -1;
      if (dst && size) snprintf(dst, size, "%s=%s", name_str, val);
      return 1;
    }
    ex = js_next(xf);
  }
  // Legacy shape: "extraRequired":["genre"] with the values in "genres".
  { const char *rq = js_array(p, f, "extraRequired");
    if (rq && rq < f && *rq == '"' && strncmp(rq, "\"search\"", 8)) {
      const char *g = js_array(p, f, "genres");
      char val[96] = "";
      size_t k = 0;
      if (strncmp(rq, "\"genre\"", 7)) return -1;
      if (g && g < f && *g == '"') {
        const char *q = g + 1;
        while (*q && *q != '"' && k + 1 < sizeof val) val[k++] = *q++;
        val[k] = 0;
      }
      if (!val[0]) return -1;
      if (dst && size) snprintf(dst, size, "genre=%s", val);
      return 1;
    } }
  return 0;
}

// The defaults learned from the manifests, looked up when a row (or its "See
// all") is fetched. Keyed like the catalog names (base hash + type + id).
#define EXTRAPAD_MAX 64
static struct { unsigned long long baseHash; char kind[16], id[96], extra[160]; } extraPad[EXTRAPAD_MAX];
static int nExtraPad;
static pthread_mutex_t extraPadLock = PTHREAD_MUTEX_INITIALIZER;
static unsigned long long hashTxt(const char *t) {
  unsigned long long h = 1469598103934665603ULL;
  for (; t && *t; t++) { h ^= (unsigned char)*t; h *= 1099511628211ULL; }
  return h;
}
static void extraPadStore(const char *base, const char *kind, const char *id,
                            const char *extra) {
  unsigned long long h = hashTxt(base);
  int i;
  pthread_mutex_lock(&extraPadLock);
  for (i = 0; i < nExtraPad; i++)
    if (extraPad[i].baseHash == h && !strcmp(extraPad[i].kind, kind) &&
        !strcmp(extraPad[i].id, id)) break;
  if (i == nExtraPad && nExtraPad < EXTRAPAD_MAX) nExtraPad++;
  if (i < EXTRAPAD_MAX) {
    extraPad[i].baseHash = h;
    snprintf(extraPad[i].kind, sizeof extraPad[i].kind, "%s", kind);
    snprintf(extraPad[i].id, sizeof extraPad[i].id, "%s", id);
    // URL-encoded value; the name part is plain ASCII in every manifest seen.
    { const char *eq = strchr(extra, '=');
      size_t z = 0;
      char *o = extraPad[i].extra;
      size_t cap = sizeof extraPad[i].extra;
      const unsigned char *c;
      if (!eq) { snprintf(o, cap, "%s", extra); }
      else {
        z = (size_t)snprintf(o, cap, "%.*s=", (int)(eq - extra), extra);
        for (c = (const unsigned char *)eq + 1; *c && z + 4 < cap; c++) {
          if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
              (*c >= '0' && *c <= '9') || *c == '-' || *c == '_' || *c == '.')
            o[z++] = (char)*c;
          else z += (size_t)snprintf(o + z, cap - z, "%%%02X", *c);
        }
        o[z] = 0;
      } }
  }
  pthread_mutex_unlock(&extraPadLock);
}
// "" when the catalog needs nothing; else "genre=2026" (already encoded).
static void extraPadOf(const char *base, const char *kind, const char *id,
                       char *dst, size_t size) {
  unsigned long long h = hashTxt(base);
  int i;
  dst[0] = 0;
  pthread_mutex_lock(&extraPadLock);
  for (i = 0; i < nExtraPad; i++)
    if (extraPad[i].baseHash == h && !strcmp(extraPad[i].kind, kind) &&
        !strcmp(extraPad[i].id, id)) { snprintf(dst, size, "%s", extraPad[i].extra); break; }
  pthread_mutex_unlock(&extraPadLock);
}

static int requiresSearch(const char *p, const char *f) {
  const char *ex = strstr(p, "\"extra\"");
  const char *o;
  if (!ex || ex >= f) return 0;
  o = strchr(ex, '[');
  if (!o || o >= f) return 0;
  for (o = strchr(o, '{'); o && o < f; o = strchr(o + 1, '{')) {
    const char *fo = strchr(o, '}');
    const char *req, *name_str;
    if (!fo || fo > f) break;
    req = strstr(o, "\"isRequired\"");
    if (req && req < fo) {
      // Aceita `true` e `"true"`: ha manifesto que escreve o booleano como
      // texto, e recusar so o primeiro deixaria o defeito de pe para ele.
      const char *v = req + 12;
      while (*v && (*v == ':' || *v == ' ' || *v == '"')) v++;
      if (!strncmp(v, "true", 4)) {
        // O `name` DESTE extra, e nao qualquer "search" na faixa: um catalogo
        // com `genre` obrigatorio e `search` opcional continua sendo fileira.
        name_str = strstr(o, "\"name\"");
        if (name_str && name_str < fo) {
          const char *w = name_str + 6;
          while (*w && (*w == ':' || *w == ' ' || *w == '"')) w++;
          if (!strncmp(w, "search", 6)) return 1;
        }
      }
    }
  }
  // A required id list (Cinemeta's last-videos / calendar-videos) has no
  // value the Home could send: same fate as search-only.
  return extraRequired(p, f, NULL, 0) < 0;
}

static int catalogSearchable(const char *p, const char *f, const char *kind) {
  const char *ex = strstr(p, "\"extra\"");
  const char *sup = strstr(p, "\"extraSupported\"");
  if (strcmp(kind, "movie") && strcmp(kind, "series") && !ehChannel(kind))
    return 0;
  // Alguns manifestos trazem ambos os formatos. Examinar cada um evita perder
  // search quando extraSupported aparece antes de extra.
  if (ex && ex < f) {
    const char *sc = strstr(ex, "\"search\"");
    if (sc && sc < f) return 1;
  }
  if (sup && sup < f) {
    const char *sc = strstr(sup, "\"search\"");
    if (sc && sc < f) return 1;
  }
  return 0;
}

// Varredura leve, independente da cota de fileiras da Home. Os downloads de
// manifesto ja estao em paralelo; a busca nao precisa esperar Trakt/Simkl e
// os /meta do Continuar assistindo para conhecer os catalogos pesquisaveis.
static void registerSearchesManifest(int iAddon, const char *base,
                                    const char *body_text) {
  const char *p, *end_pos;
  char addonId[96] = "", nameAddon[96] = "";
  if (!body_text || !base || !addons_active(iAddon)) return;
  end_pos = body_text + strlen(body_text);
  js_text_root(body_text, "id", addonId, sizeof addonId);
  js_text_root(body_text, "name", nameAddon, sizeof nameAddon);
  p = js_array(body_text, end_pos, "catalogs");
  while (p) {
    const char *f = js_end(p);
    char kind[8] = "", id[96] = "", name_str[96] = "", label2[96];
    js_text(p, f, "type", kind, sizeof kind);
    js_text(p, f, "id", id, sizeof id);
    if (kind[0] && id[0] && catalogSearchable(p, f, kind)) {
      js_text_root_em(p, f, "name", name_str, sizeof name_str);
      formatTitle(name_str, kind, label2, sizeof label2);
      desc_target_search(base, kind, id, label2,
                      nameAddon[0] ? nameAddon :
                      (addonId[0] ? addonId : "addon"));
    }
    p = js_next(f);
  }
}

// NOMES DOS CATALOGOS DECLARADOS, por (base, tipo, id) — issue #76. A colecao
// da conta pode vir SEM o titulo da fonte (o export do Xperience manda so
// addonId/type/catalogId), e a pagina da colecao mostrava "mdblist.13914 ·
// Movies" na aba. O manifesto tem o nome; ele passa por aqui a cada volta da
// descoberta, entao fica guardado para quem perguntar. O Xperience sozinho
// declara 605; guardar 1024 cobre esses e outros addons sem expulsar
// o nome das primeiras abas; a chave compacta abaixo usa menos memoria que o
// antigo anel de 512 com URLs de 300 bytes.
#define CATNAME_MAX 1024
// A URL configurada do Xperience pode passar de 300 bytes. Guardar so o comeco
// impedia a busca do nome ao desenhar a aba da colecao, que mostrava o catId
// cru. A chave usa a URL INTEIRA sem copiar o JWT para cada catalogo registrado.
static struct { uint64_t baseHash; char kind[8], id[96], name_str[96]; } nameCat[CATNAME_MAX];
static int nNameCat, nameCatNext;
static pthread_mutex_t nameCatLock = PTHREAD_MUTEX_INITIALIZER;
// Só índices do addon: URLs com tokens ficam uma vez em addons.c, nunca
// multiplicadas pelos centenas de catálogos de um manifesto.
#define DISC_CAT_MAX 4096
static DescCatalog *discCats;
static int nDiscCats, capDiscCats;
static pthread_mutex_t discCatsLock = PTHREAD_MUTEX_INITIALIZER;
static void registerDiscover(int addon, const char *kind, const char *id,
                              const char *name_str, const char *nameAddon,
                              int acceptsGenre) {
  if (strcmp(kind, "movie") && strcmp(kind, "series")) return;
  pthread_mutex_lock(&discCatsLock);
  for (int i = 0; i < nDiscCats; i++)
    if (discCats[i].addon == addon && !strcmp(discCats[i].kind, kind) &&
        !strcmp(discCats[i].id, id)) { pthread_mutex_unlock(&discCatsLock); return; }
  if (nDiscCats == capDiscCats && capDiscCats < DISC_CAT_MAX) {
    int newCap = capDiscCats ? capDiscCats * 2 : 64;
    if (newCap > DISC_CAT_MAX) newCap = DISC_CAT_MAX;
    DescCatalog *new_one = realloc(discCats, sizeof *new_one * (size_t)newCap);
    if (new_one) { discCats = new_one; capDiscCats = newCap; }
  }
  if (nDiscCats < capDiscCats) {
    DescCatalog *c = &discCats[nDiscCats++];
    c->addon = addon;
    snprintf(c->kind, sizeof c->kind, "%s", kind);
    snprintf(c->id, sizeof c->id, "%s", id);
    snprintf(c->name_str, sizeof c->name_str, "%s", name_str[0] ? name_str : id);
    snprintf(c->nameAddon, sizeof c->nameAddon, "%s", nameAddon);
    c->acceptsGenre = acceptsGenre;
  }
  pthread_mutex_unlock(&discCatsLock);
}
int desc_discover_n(const char *kind) {
  int n = 0;
  pthread_mutex_lock(&discCatsLock);
  for (int i = 0; i < nDiscCats; i++)
    if (!kind || !strcmp(discCats[i].kind, kind)) n++;
  pthread_mutex_unlock(&discCatsLock);
  return n;
}
int desc_discover_item(const char *kind, int idx_, DescCatalog *dst) {
  int ok = 0;
  if (!dst || idx_ < 0) return 0;
  pthread_mutex_lock(&discCatsLock);
  for (int i = 0; i < nDiscCats; i++)
    if (!kind || !strcmp(discCats[i].kind, kind)) {
      if (idx_-- == 0) { *dst = discCats[i]; ok = 1; break; }
    }
  pthread_mutex_unlock(&discCatsLock);
  return ok;
}
static uint64_t hashBaseCatalog(const char *base) {
  uint64_t h = UINT64_C(14695981039346656037);
  for (const unsigned char *p = (const unsigned char *)base; *p; p++) {
    h ^= *p;
    h *= UINT64_C(1099511628211);
  }
  return h;
}
static void registerNameCatalog(const char *base, const char *kind, const char *id, const char *name_str) {
  int i;
  if (!base || !name_str || !name_str[0]) return;
  uint64_t baseHash = hashBaseCatalog(base);
  pthread_mutex_lock(&nameCatLock);
  for (i = 0; i < nNameCat; i++)
    if (nameCat[i].baseHash == baseHash && !strcmp(nameCat[i].kind, kind) && !strcmp(nameCat[i].id, id)) break;
  if (i == nNameCat) { i = nameCatNext; nameCatNext = (nameCatNext + 1) % CATNAME_MAX; if (nNameCat < CATNAME_MAX) nNameCat++; }
  nameCat[i].baseHash = baseHash;
  snprintf(nameCat[i].kind, sizeof nameCat[i].kind, "%s", kind);
  snprintf(nameCat[i].id, sizeof nameCat[i].id, "%s", id);
  snprintf(nameCat[i].name_str, sizeof nameCat[i].name_str, "%s", name_str);
  pthread_mutex_unlock(&nameCatLock);
}
const char *desc_name_catalog(const char *base, const char *kind, const char *id) {
  static char out2[96];
  int i;
  out2[0] = 0;
  if (!base || !base[0] || !kind || !id) return out2;
  uint64_t baseHash = hashBaseCatalog(base);
  pthread_mutex_lock(&nameCatLock);
  for (i = 0; i < nNameCat; i++)
    if (nameCat[i].baseHash == baseHash && !strcmp(nameCat[i].kind, kind) && !strcmp(nameCat[i].id, id)) {
      snprintf(out2, sizeof out2, "%s", nameCat[i].name_str); break; }
  pthread_mutex_unlock(&nameCatLock);
  return out2;
}

// --- QUAIS CATALOGOS A COTA LE (issue #126) -----------------------------------
//
// A cota por addon (montar, "COTA POR ADDON") deixa cada addon declarar ate N
// catalogos, e ate a 1.4.5 os N eram os PRIMEIROS do manifesto. O Ultra MAX do
// relato declara 174 e a cota era 32: "[desc] Ultra MAX: 32 catalog(s)
// declarado(s) (cota 32, manifesto tem 174 — 142 de fora por cota)". O
// catalogo que a pessoa queria estava entre os 142, e nada que ela fizesse na
// TV ou na conta o trazia — o limite de fileiras da home nem chegava a ve-lo,
// e a tela de Fileiras da Home nao o listava para ser escolhido.
//
// AGORA A COTA ESCOLHE, na ordem em que o proprio app monta a home (a regra
// pura esta em cat_quota.c, com teste proprio; aqui so se diz o nivel):
//   0. escolhido NA TV (rows.c: ligado e na home, ou posto na fila);
//   1. na ordem de catalogos da CONTA (cat_order.c), na posicao dela;
//   2. na ordem do arquivo local antigo (fileiras.txt, prefOrder);
//   3. o resto, na ordem do manifesto — o comportamento de antes;
//   4. desligado (em qualquer das escolhas, ou engolido por colecao visivel):
//      nao vira fileira de jeito nenhum, entao so fica com vaga que sobrar.
// A memoria continua a mesma (o vetor de Decl e o mesmo, com o mesmo teto); o
// custo e uma segunda varredura do manifesto, sem rede.
static int prioCatalog(const char *key2, const char *disable,
                        const char *base, const char *kind, const char *id,
                        int *pos) {
  int k, n;
  *pos = 0;
  if ((cat_order_has_config() || col_has_account()) &&
      !cat_order_selected(key2) && !row_on_local(key2))
    return QUOTA_OFF;
  if (insideOfCollectionVisibleBase(base, kind, id) || row_hidden(key2) ||
      (cat_order_hidden(key2, disable) && !row_on_local(key2)))
    return QUOTA_OFF;
  for (k = 0; k < nPrefOff; k++)
    if (!strcmp(prefOff[k], key2) || !strcmp(prefOff[k], disable))
      return QUOTA_OFF;
  if ((k = row_chosen(key2)) >= 0) { *pos = k; return QUOTA_CHOSEN_TV; }
  n = cat_order_n();
  for (k = 0; k < n; k++)
    if (!strcmp(cat_order_key(k), key2)) { *pos = k; return QUOTA_ORDER_ACCOUNT; }
  for (k = 0; k < nPrefOrder; k++)
    if (!strcmp(prefOrder[k], key2)) { *pos = k; return QUOTA_ORDER_LOCAL; }
  return QUOTA_MANIFEST;
}

// Os catalogos que a cota deixou de fora NESTA volta, para build() os
// registrar em rows.c DEPOIS dos candidatos (row_register_if_fits). Se
// entrassem antes, numa lista nova eles tomariam as primeiras posicoes ligadas
// e a home da volta seguinte seria feita deles. So o fio da descoberta mexe.
typedef struct { char key2[192], title_text[96], addon[64], kind[8]; } OutsideQuota;
static OutsideQuota *outsideQuota;
static int nOutsideQuota, capOutsideQuota;
static void outsideQuotaStore(const Decl *d) {
  if (nOutsideQuota >= capOutsideQuota) {
    int cap = capOutsideQuota ? capOutsideQuota * 2 : 64;
    OutsideQuota *new_one;
    if (cap > ROW_MAX) cap = ROW_MAX;
    if (nOutsideQuota >= cap) return;          // a tabela de fileiras nem caberia
    new_one = (OutsideQuota *)realloc(outsideQuota, sizeof *outsideQuota * (size_t)cap);
    if (!new_one) return;
    outsideQuota = new_one; capOutsideQuota = cap;
  }
  snprintf(outsideQuota[nOutsideQuota].key2, sizeof outsideQuota[nOutsideQuota].key2, "%s", d->key2);
  snprintf(outsideQuota[nOutsideQuota].title_text, sizeof outsideQuota[nOutsideQuota].title_text, "%s", d->title_text);
  snprintf(outsideQuota[nOutsideQuota].addon, sizeof outsideQuota[nOutsideQuota].addon, "%s", d->nameAddon);
  snprintf(outsideQuota[nOutsideQuota].kind, sizeof outsideQuota[nOutsideQuota].kind, "%s", d->kind);
  nOutsideQuota++;
}
static void outsideQuotaRelease(void) {
  free(outsideQuota); outsideQuota = NULL; nOutsideQuota = capOutsideQuota = 0;
}

// PRIMEIRA VARREDURA: so decide. Devolve um vetor de 0/1 por catalogo ELEGIVEL
// (tipo+id validos e que nao exige busca), na ordem do manifesto, dizendo quais
// a cota le — ou NULL quando cabem todos (o caso comum, sem custo extra alem da
// contagem) ou quando faltou memoria (vale a regra antiga).
static char *chooseByQuota(const char *body_text, const char *end_pos,
                              const char *addonId, const char *base, int max,
                              int *nEligible, int *promoted) {
  const char *p = js_array(body_text, end_pos, "catalogs");
  QuotaPrio *pr = NULL;
  int n = 0, cap = 0;
  char *chosen;
  if (promoted) *promoted = 0;
  while (p) {
    const char *f = js_end(p);
    char kind[8] = "", id[96] = "", name_str[96] = "", key2[192], disable[352];
    js_text(p, f, "type", kind, sizeof kind);
    js_text(p, f, "id", id, sizeof id);
    js_text_root_em(p, f, "name", name_str, sizeof name_str);
    if (kind[0] && id[0] && !requiresSearch(p, f)) {
      if (n >= cap) {
        QuotaPrio *new_one;
        cap = cap ? cap * 2 : 64;
        new_one = (QuotaPrio *)realloc(pr, sizeof *pr * (size_t)cap);
        if (!new_one) { free(pr); return NULL; }
        pr = new_one;
      }
      // As MESMAS duas chaves que readManifest monta para o Decl.
      snprintf(key2, sizeof key2, "%s_%s_%s", addonId[0] ? addonId : base, kind, id);
      snprintf(disable, sizeof disable, "%s_%s_%s_%s", base, kind, id, name_str);
      pr[n].level = prioCatalog(key2, disable, base, kind, id, &pr[n].pos);
      n++;
    }
    p = js_next(f);
  }
  *nEligible = n;
  if (n <= max) { free(pr); return NULL; }
  chosen = (char *)malloc((size_t)n);
  if (chosen) {
    int k = quota_choose(pr, n, max, chosen);
    if (promoted) *promoted = k;
  }
  free(pr);
  return chosen;
}

// A versao da lista de addons com que a volta leu os manifestos (ver a poda de
// fantasmas em build()). So o fio da descoberta mexe.
static unsigned versionManifests;

// Catalogos que so respondem com busca, somados na volta: nao entram mais no
// vetor de Decl (nao gastam cota), e a linha do log que os contava continua.
static int nSoSearchBack;

// `ativo` = 0 para addon DESLIGADO na conta: o manifesto e lido do mesmo jeito
// (addons_manifest_read aprende o id — a poda de fileiras e as colecoes da
// conta precisam dele) e os nomes dos catalogos ficam registrados, mas nenhum
// catalogo vira candidato a fileira, fica "fora da cota" ou vira alvo de busca.
// Ate a guarda `addons_has_catalog(i)` sair (ver o laco da cota, em build())
// era esse o efeito, por tabela; sem ela, Pluto TV, Minha TV, FrostView e Fenix
// TV — desligados na conta do dono — ganhavam fileira e ate vaga garantida na
// home da C9 (24/09), e a fonte deles continuava fora das consultas. Desligado
// e desligado nos dois lugares.
static int readManifest(int iAddon, const char *base, Decl *out2, int max,
                         int active, int *totalReal, int *promoted) {
  char url[ADD_REQUEST_URL_MAX], addonId[96] = "", name_str[96], kind[8], id[96];
  char *body_text, *chosen;
  const char *p, *end_pos;
  int n = 0, total = 0, e = 0, nEleg = 0;
  if (!addons_build_url(iAddon, "/manifest.json", url, sizeof url)) return 0;
  // Ja largado em paralelo no comeco de build(); so cai na rede aqui quando
  // este addon nao estava na lista daquele instante.
  body_text = maniTake(url);
  if (!body_text) body_text = net_download(url, 20);
  if (!body_text) return 0;
  end_pos = body_text + strlen(body_text);
  // O MESMO CORPO SERVE AOS DOIS LEITORES. Ver addons_manifest_read: sem esta
  // linha o id e as capacidades do addon so eram aprendidos por quem abrisse a
  // tela de addons nos Ajustes, e sem o id nenhuma colecao da conta encontrava
  // a URL do proprio addon (issue #10).
  addons_manifest_read(iAddon, body_text);
  // Chave da RAIZ: um manifesto tem "id" tambem dentro de catalogs[] e de
  // behaviorHints, e ha addon que escreve "catalogs" antes de "id" — a leitura
  // crua trazia o id de um CATALOGO como se fosse o do addon. Ver js_text_root.
  js_text_root(body_text, "id", addonId, sizeof addonId);
  chosen = active ? chooseByQuota(body_text, end_pos, addonId, base, max, &nEleg, promoted)
                   : NULL;
  if (!active && promoted) *promoted = 0;
  p = js_array(body_text, end_pos, "catalogs");
  // Sem `n < max` na condicao: o vetor de fileiras pode encher, mas a varredura
  // continua ate o fim do manifesto porque os catalogos de BUSCA costumam estar
  // no fim dele (o Xperience poe os dele em 603/604 de 605). Quem para de
  // gravar e o `if (n < max)` la dentro.
  while (p) {
    const char *f = js_end(p);
    kind[0] = id[0] = name_str[0] = 0;
    js_text(p, f, "type", kind, sizeof kind);
    js_text(p, f, "id",   id,   sizeof id);
    // RAIZ DO OBJETO, e nao a primeira ocorrencia na faixa. O Bingecat escreve
    // `extra: [{name:"skip"}, {name:"genre"}, ...]` ANTES de `name`, e js_text
    // devolvia o nome do primeiro extra: as fileiras dele apareciam como "Skip
    // - Filme", "Genre - Série" e "Search - Filme" em Ajustes e no log. Foi
    // esse rotulo, e nao o manifesto, que fez a issue #24 parecer um caso de
    // "catalogo que exige parametro" — "Search - Movie" era um catalogo
    // qualquer cujo primeiro extra se chamava search. Mesma armadilha ja
    // descrita para o "id" do addon (js_text_root), um nivel abaixo.
    js_text_root_em(p, f, "name", name_str, sizeof name_str);
    // Sem tipo ou sem id nao da para montar a URL do catalogo; e um catalogo
    // que nao responde e pior que uma fileira a menos.
    if (kind[0] && id[0]) {
      Decl local, *d;
      int requires = requiresSearch(p, f), store = 0;
      registerNameCatalog(base, kind, id, name_str);
      { char xp[140];
        if (extraRequired(p, f, xp, sizeof xp) > 0) extraPadStore(base, kind, id, xp); }
      if (!active) { p = js_next(f); continue; }
      if (!requires) {
        char addonName[96] = "";
        const char *extra = js_array(p, f, "extra");
        int acceptsGenre = 0;
        while (extra) {
          const char *xf = js_end(extra);
          char xname[32] = "";
          js_text(extra, xf, "name", xname, sizeof xname);
          if (!strcmp(xname, "genre")) { acceptsGenre = 1; break; }
          extra = js_next(xf);
        }
        if (!acceptsGenre && until(p, f, "\"genre\""))
          acceptsGenre = 1; // formato legado em extraSupported
        js_text_root(body_text, "name", addonName, sizeof addonName);
        registerDiscover(iAddon, kind, id, name_str,
                          addonName[0] ? addonName : addonId, acceptsGenre);
      }
      // QUEM A COTA LE sai de chooseByQuota; sem escolha (cabem todos, ou a
      // memoria faltou) vale a regra antiga, os primeiros ate encher. Catalogo
      // que exige busca nao entra nunca: ele e retirado logo depois em build(),
      // e ate a 1.4.5 ocupava vaga da cota ate la.
      if (requires) nSoSearchBack++;
      else {
        store = (chosen && e < nEleg) ? chosen[e] : (n < max);
        if (n >= max) store = 0;
        e++;
        total++;
      }
      // Fora do vetor: usa um Decl de rascunho so para decidir/registrar a busca.
      d = store ? &out2[n] : &local;
      memset(d, 0, sizeof *d);
      d->base = base;
      // BUSCA: procura "search" dentro do bloco `extra`/`extraSupported` DESTE
      // catalogo (a faixa [p,f) e o objeto dele, entao nao vaza para o vizinho).
      //
      // So filme e serie. O Akashi declara busca em `event` e `channel`
      // tambem, e o AIOStreams em `collections` — tipos que este app nao tem
      // tela para mostrar. Consultar seria trafego que nao vira nada.
      { d->searchable = catalogSearchable(p, f, kind);
        // Registra AQUI, e nao depois varrendo o vetor de Decl.
        //
        // O Xperience declara 605 catalogos e poe os dois de BUSCA nas duas
        // ULTIMAS posicoes (603 e 604). Qualquer teto no vetor de fileiras da
        // home — 64, 256, o numero que for — corta exatamente os catalogos que
        // interessam a busca. Os dois assuntos nao tem por que compartilhar
        // limite: sao 16 alvos de busca contra centenas de fileiras.
        if (d->searchable) {
          char label2[96], nameAddon[96] = "";
          // Raiz do MANIFESTO: "name" tambem existe em cada catalogs[] e ha
          // manifesto que escreve catalogs antes de name (ver addons.c).
          js_text_root(body_text, "name", nameAddon, sizeof nameAddon);
          formatTitle(name_str, kind, label2, sizeof label2);
          desc_target_search(base, kind, id, label2,
                          nameAddon[0] ? nameAddon
                                       : (addonId[0] ? addonId : "addon"));
        } }
      d->requiresStop = requires;
      snprintf(d->kind, sizeof d->kind, "%s", kind);
      snprintf(d->id,   sizeof d->id,   "%s", id);
      snprintf(d->key2, sizeof d->key2, "%s_%s_%s",
               addonId[0] ? addonId : base, kind, id);
      snprintf(d->disable, sizeof d->disable, "%s_%s_%s_%s", base, kind, id, name_str);
      formatTitle(name_str, kind, d->title_text, sizeof d->title_text);
      // Nome legivel do addon, para a linha "de <addon>" sob o titulo da
      // fileira de resultados. O manifesto tem `name`; sem ele fica o id.
      { char an[96] = "";
        js_text_root(body_text, "name", an, sizeof an);
        snprintf(d->nameAddon, sizeof d->nameAddon, "%s",
                 an[0] ? an : (addonId[0] ? addonId : "addon")); }
      if (store) n++;
      else if (!requires) outsideQuotaStore(d);
    }
    p = js_next(f);
  }
  free(chosen);
  free(body_text);
  if (totalReal) *totalReal = total;
  return n;
}

// --- LEITURA DOS CATALOGOS EM PARALELO ---------------------------------------
//
// Eram ate 16 GET em SERIE, 25 s de timeout cada. Medido no Mac: 8,7 s entre a
// primeira fileira aparecer (4,0 s) e o catalogo ficar completo (12,8 s), e na
// TV e pior. Sao pedidos INDEPENDENTES — nada em readCatalog/ofMeta toca estado
// compartilhado (a tabela de generos e const), e net_download ja roda em tres
// fios na busca.
//
// A ORDEM DAS FILEIRAS TEM DE SER PRESERVADA: ela sai de art/fileiras.txt e e
// preferencia do dono. Por isso os fios escrevem cada um no SEU balde e quem
// monta caminha na ordem, esperando o balde k ficar pronto. O resultado e a
// mesma ordem de antes, com o tempo do MAIOR pedido em vez da SOMA.
#define CAT_THREADS 3

typedef struct {
  const Decl *d;        // so para quem monta; o fio le as copias abaixo
  char base[800], kind[8], id[96];
  CatItem items[MAX_BY_ROW];
  int  n;
  int  answered;
  int  ready;
  int  kickoff;         // quem monta desistiu de esperar (ver CAT_ESPERA_*)
  unsigned long long startMs;   // quando um fio pegou; 0 = na fila
} TaskCat;

// UMA RODADA TEM DONO COMPARTILHADO: quem monta e cada fio. O ultimo a soltar
// libera. E o que deixa quem monta seguir sem pthread_join — com um catalogo
// largado por lento, ou uma volta condenada no meio — e o fio terminar o
// pedido dele sem escrever em memoria de ninguem.
typedef struct {
  TaskCat *t;
  int nT, next, refs, closed;
  unsigned long long startMs, lastReadyMs;
} RoundCat;

// O TETO DO CATALOGO LENTO. Os dois precisam valer juntos, com a fila da rodada
// ja vazia: CAT_WAIT_SILENCE_MS sem NENHUM catalogo terminar, e este no ar ha
// CAT_WAIT_MIN_MS. O primeiro separa "a rede esta lenta para todos" (ai todos
// seguem chegando e ninguem e largado) de "um so esta pendurado"; o segundo
// protege o catalogo que so comecou tarde. O timeout de rede continua 8 s
// (readCatalog); isto e quanto a HOME espera, nao quanto o pedido vive.
#ifndef CAT_WAIT_SILENCE_MS
#define CAT_WAIT_SILENCE_MS 2500
#endif
#ifndef CAT_WAIT_MIN_MS
#define CAT_WAIT_MIN_MS      4000
#endif

// Recupera a ultima resposta boa da mesma fileira. O catalogo publicado pode
// ser o snapshot do arranque anterior; manter a janela por CHAVE evita que um
// timeout transforme uma resposta parcial em uma reordenacao visual. A copia e
// feita antes da proxima publicacao, quando os indices ainda apontam para o
// bloco atualmente desenhado.
static int linePrev(const char *key2, CatItem *out2, int max,
                         CatRow *meta) {
  // The live catalogue can belong to a previous profile even while that
  // profile's add-on URL remains configured. Without the accepted snapshot
  // for the current owner/profile/config, none of its item bodies are safe to
  // reuse.
  if (!home_state_context_valid() || !home_state_has_row(key2)) return 0;
  return cat_copy_row(key2, out2, max, meta);
}

static int rowBuilt(const CatRow *v, int n, const char *key2) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(v[i].key2, key2)) return 1;
  return 0;
}

static int rowCanBePreserved(const CatRow *f) {
  if (!f || !f->key2[0]) return 0;
  if (row_eh_trakt(f->key2) && !row_on_local(f->key2)) return 0;
  if (f->base[0] && (cat_order_has_config() || col_has_account()) &&
      !cat_order_selected(f->key2) && !row_on_local(f->key2)) return 0;
  return home_state_context_valid() &&
         home_state_has_row(f->key2);
}

static void sortBySnapshot(CatRow *row_i, int n) {
  int i;
  if (!row_i || n < 2 || !home_state_context_valid()) return;
  for (i = 1; i < n; i++) {
    CatRow current = row_i[i];
    int rank = home_state_order_row(current.key2), j = i;
    while (j > 0) {
      int prev = home_state_order_row(row_i[j - 1].key2);
      if (prev < 0 || (rank >= 0 && prev <= rank)) break;
      row_i[j] = row_i[j - 1];
      j--;
    }
    row_i[j] = current;
  }
}

// Manifesto ausente/timeout nao e uma ordem para apagar a estrutura anterior.
// Reanexa as linhas ainda nao produzidas nesta rodada, mantendo a chave e os
// itens bons do snapshot. Linhas novas continuam entrando apenas quando foram
// declaradas e responderam nesta rodada.
static void preserveRowsMissing(CatItem **batch, int *n, int *cap,
                                       CatRow *row_i, int *nRow) {
  int r;
  CatItem tmp[MAX_BY_ROW];
  if (!batch || !*batch || !n || !cap || !row_i || !nRow) return;
  for (r = 0; r < cat_n_rows() && *nRow < CAT_ROW_MAX; r++) {
    const CatRow *old = cat_row(r);
    int got, need;
    if (!old || !old->key2[0] || rowBuilt(row_i, *nRow, old->key2)) continue;
    // Reuse bytes only from the accepted snapshot for this exact owner,
    // profile, and configuration. A still-configured URL does not make items
    // from the previous profile safe to copy.
    if (!rowCanBePreserved(old)) continue;
    got = linePrev(old->key2, tmp, MAX_BY_ROW, NULL);
    if (!got && !old->state) continue;
    need = *n + got;
    if (need > *cap) {
      int target = *cap ? *cap * 2 : 128;
      while (target < need) target *= 2;
      CatItem *new_one = realloc(*batch, sizeof(CatItem) * (size_t)target);
      if (!new_one) return;
      *batch = new_one; *cap = target;
    }
    if (got) memcpy(*batch + *n, tmp, sizeof(CatItem) * (size_t)got);
    row_i[*nRow] = *old;
    row_i[*nRow].ini = *n; row_i[*nRow].n = got;
    (*n) += got; (*nRow)++;
  }
}

static pthread_mutex_t catLock = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long descNowMs(void);

// Sob catLock.
static void roundReleaseLocked(RoundCat *r) {
  if (--r->refs == 0) { free(r->t); free(r); }
}
// Quem monta acabou com a rodada (inteira, ou desistiu): nenhum fio pega
// pedido novo dela, e o ultimo a sair libera.
static void roundRelease(RoundCat *r) {
  pthread_mutex_lock(&catLock);
  r->closed = 1;
  roundReleaseLocked(r);
  pthread_mutex_unlock(&catLock);
}

static void *threadCatalog(void *u) {
  RoundCat *r = u;
  for (;;) {
    int my, got, answered = 0;
    TaskCat *t;
    pthread_mutex_lock(&catLock);
    if (r->closed || r->next >= r->nT) {
      roundReleaseLocked(r);
      pthread_mutex_unlock(&catLock);
      return NULL;
    }
    my = r->next++;
    t = &r->t[my];
    t->startMs = descNowMs();
    pthread_mutex_unlock(&catLock);

    got = readCatalog(t->base, t->kind, t->id, t->items,
                      MAX_BY_ROW, MAX_BY_ROW, &answered);

    pthread_mutex_lock(&catLock);
    t->n = got;
    t->answered = answered;
    t->ready = 1;
    r->lastReadyMs = descNowMs();
    pthread_mutex_unlock(&catLock);
  }
}

// "Continuar assistindo" a partir do progresso local (progress.c), no mesmo
// formato que trakt_resume devolve: imdb (composto em serie), tipo,
// porcentagem, temporada/episodio. A arte e o texto vem do addon do perfil.
static int containsNoBox(const char *text, const char *span) {
  size_t n = strlen(span);
  for (; text && *text; text++)
    if (!strncasecmp(text, span, n)) return 1;
  return 0;
}

static int addonMetaPreferred(void) {
  int best = -1;
  for (int i = 0; i < addons_n(); i++) {
    if (!addons_has_meta(i) ||
        containsNoBox(addons_name(i), "cinemeta") ||
        containsNoBox(addons_base(i), "cinemeta.strem.io")) continue;
    if (best < 0 || containsNoBox(addons_name(i),"xperience")) {
      best = i;
      if (containsNoBox(addons_name(i),"xperience")) break;
    }
  }
  return best;
}

/* Compatibility entry points for the existing menus. All state and work are
 * owned by watch_service; discovery only reads its published snapshot. */
int desc_resume_ready(int profile,unsigned addonsVersion) {
  return cw_service_ready(profile,addonsVersion);
}
void desc_redo_resume(void) { cw_service_refresh(); }
int desc_remove_resume(const char *id,int season,int episode) {
  return cw_service_remove(id,season,episode);
}

// A ORDEM DOS CANDIDATOS A FILEIRA, com as preferencias de AGORA.
//
// Saiu de dentro de build() para servir a duas perguntas com a mesma regra:
// a montagem (registrar=1: renomeia, registra em rows.c e diz no log quem
// ganhou vaga garantida) e a conferencia do fim dela, quando a estrutura mudou
// no meio (registrar=0, sem efeito colateral em rows.c): "com a estrutura
// nova, uma montagem pediria algum catalogo que esta nao pediu?". Duas copias
// da regra divergiriam na primeira mudanca, e a conferencia passaria a
// responder sobre uma ordem que ninguem monta.
//
// `nPinned` e quantas fileiras sinteticas (Continuar/Amigos) ja ocupam o teto.
// Devolve quantos indices de `decls` foram escritos em `ordem`.
static int sortCandidates(Decl *decls, int nDecl, int *order, int nPinned,
                             int register_, int *ceilingOut) {
  int nOrder = 0, j, k;
  char watched2[DECL_MAX];
  memset(watched2, 0, sizeof watched2);
  for (k = 0; k < nPrefOrder; k++)
    for (j = 0; j < nDecl; j++)
      if (!watched2[j] && !strcmp(decls[j].key2, prefOrder[k])) {
        order[nOrder++] = j; watched2[j] = 1; break;
      }
  // INTERCALADO POR ADDON, e nao na ordem em que os manifestos foram
  // lidos. E o MESMO defeito que a cota de declaracoes resolveu um nivel
  // abaixo ("o defeito nao e do addon nem do manifesto dele: e de quem
  // reparte as vagas"), e ele voltava aqui: a home pede so as primeiras N
  // desta lista, e na ordem crua as N eram todas do primeiro addon.
  //
  // MEDIDO na LG do dono ao investigar o #37: 124 catalogos declarados, 6
  // viram fileira, o Xperience declara 72 e vem primeiro — o FrostView,
  // com UM catalogo, ficava em 124o e nunca era pedido. Quem acabou de
  // instalar um addon nao tinha como ver nada dele.
  //
  // Cada addon leva a PRIMEIRA fileira antes de qualquer um levar a
  // segunda; dentro do addon, a ordem do manifesto. Quem tem prefencia
  // salva ja saiu no laco de cima e nao entra nesta partilha.
  { int nAd2 = addons_n();
    for (;;) {
      int took = 0, i2;
      for (i2 = 0; i2 < nAd2; i2++) {
        const char *b = addons_base(i2);
        if (!b || !b[0]) continue;
        for (j = 0; j < nDecl; j++)
          if (!watched2[j] && decls[j].base && !strcmp(decls[j].base, b)) {
            order[nOrder++] = j; watched2[j] = 1; took = 1; break;
          }
      }
      if (!took) break;
    } }
  // Sobra: declaracao cuja base nao casa com addon nenhum da lista atual.
  for (j = 0; j < nDecl; j++) if (!watched2[j]) order[nOrder++] = j;

  // A ordem da CONTA por cima da ordem local, e a regra e UNIAO, nao
  // substituicao: cat_order_merge puxa para a frente o que o remoto conhece,
  // na ordem dele, e deixa todo o resto no fim como ja estava. Aplicar a
  // ordem remota crua removeria os catalogos que passaram a existir depois
  // de ela ter sido gravada — era o `{"localItems":54,"remoteItems":43}`
  // de todo boot na OLED65C9, com a home reescrita e nunca convergindo.
  if (cat_order_has_order() && nOrder > 0) {
    const char *keys[DECL_MAX];
    int out2[DECL_MAX], before[DECL_MAX], q;
    for (q = 0; q < nOrder; q++) keys[q] = decls[order[q]].key2;
    memcpy(before, order, sizeof(int) * (size_t)nOrder);
    q = cat_order_merge(keys, nOrder, out2, DECL_MAX);
    for (j = 0; j < q; j++) order[j] = before[out2[j]];
    nOrder = q;
  }

  // ORDEM LOCAL POR CIMA DA DA CONTA, mesma regra de uniao e um motivo a
  // mais: cat_order.c e SO LEITURA porque a TV nao pode empurrar de volta
  // (a trava esta no topo de cat_order.h), entao sem esta precedencia a
  // ordem que a pessoa arruma aqui seria desfeita pelo proximo sync.
  if (row_has_order() && nOrder > 0) {
    const char *keys[DECL_MAX];
    int out2[DECL_MAX], before[DECL_MAX], q;
    for (q = 0; q < nOrder; q++) keys[q] = decls[order[q]].key2;
    memcpy(before, order, sizeof(int) * (size_t)nOrder);
    q = row_merge(keys, nOrder, out2, DECL_MAX);
    for (j = 0; j < q; j++) order[j] = before[out2[j]];
    nOrder = q;
  }

  if (register_) {
    // customTitles ganha do nome do manifesto. Aplicado a TODOS os
    // candidatos, e nao so aos que forem pedidos: e este titulo que a tela de
    // Ajustes mostra, e mostrar la o nome cru do manifesto enquanto a home
    // mostra o renomeado seria a mesma fileira com dois nomes.
    for (k = 0; k < nOrder; k++) {
      Decl *d = &decls[order[k]];
      int t;
      for (t = 0; t < nPrefTitle; t++)
        if (!strcmp(prefTitle[t].key2, d->key2)) {
          snprintf(d->title_text, sizeof d->title_text, "%s", prefTitle[t].title_text);
          break;
        }
    }
    // REGISTRA TODOS OS CANDIDATOS, inclusive os desligados e os que ficam
    // abaixo do limite. E o que deixa a tela de Ajustes PROMOVER um catalogo
    // que hoje nao entra: se ela listasse apenas as fileiras pedidas, o limite
    // viraria uma jaula e nada de fora dele poderia ser escolhido. O teto do
    // registro e o ROW_MAX de rows.h, nao o das fileiras desenhadas.
    // O NOME DO ADDON E O TIPO VAO JUNTO: e aqui, e so aqui, que eles sao
    // conhecidos — a tela de Ajustes precisa deles para dizer de onde a
    // fileira vem. `-1` em itens porque nesta altura nenhum catalogo foi
    // pedido ainda; quem sabe a contagem e home.c.
    for (k = 0; k < nOrder && k < ROW_MAX; k++)
      row_register(decls[order[k]].key2, decls[order[k]].title_text,
                    decls[order[k]].nameAddon, decls[order[k]].kind, -1);
    row_write_log();
  }

  // TETO DE FILEIRAS: o numero escolhido em Ajustes (7 de fabrica),
  // limitado pelo CAT_ROW_MAX do vetor. Ele corta o que vai ser PEDIDO pela
  // rede, e nao o desenho: sete fileiras tem de custar sete GET, senao o
  // ajuste economiza pixel e nao trabalho. `nRow` ja conta "Continuar
  // assistindo" e "Amigos assistindo" — sao fileiras na tela como as outras.
  int ceiling = row_limit();
  if (ceiling > CAT_ROW_MAX) ceiling = CAT_ROW_MAX;
  if (ceilingOut) *ceilingOut = ceiling;

  // UMA VAGA GARANTIDA POR ADDON, e ela vem DEPOIS das duas ordens.
  //
  // A partilha por addon (la em cima) so governa o que a conta nao ordena,
  // e isso nao bastou: MEDIDO na LG do dono com os sete addons, as seis
  // fileiras continuaram sendo as da conta e o FrostView — um catalogo,
  // recem-instalado — seguiu invisivel. A ordem da conta sozinha ja tem
  // mais de seis catalogos, entao o orcamento acaba antes de a partilha ser
  // alcancada. Eu tinha dito na issue #37 que a partilha resolvia; nao
  // resolvia, e a correcao esta publicada la.
  //
  // Aqui a regra e mais forte e o preco esta dito: um addon que ficaria com
  // ZERO fileira toma a vaga do addon que ja tem mais de uma, o mais tarde
  // possivel dentro da janela. Isso mexe de proposito numa ordem que a
  // pessoa arrumou no app web — o que se ganha e a garantia de que instalar
  // um addon mostra alguma coisa dele, que e a pergunta que traz a issue.
  // Quem ja aparece nao perde a vaga; quem perde e a SEGUNDA fileira de
  // quem tem duas.
  //
  // RESTRITA EM 24/09, decisao do dono (a regra e os porques estao em
  // cat_quota.h, quota_slot_guaranteed): so para addon NOVO, nunca por cima de
  // ordem propria, nunca com fileira desligada. Na C9 ela punha Pluto TV,
  // Minha TV, FrostView e Fenix TV — desligados na conta — e o Meu Futebol que
  // ele tinha tirado da home nas posicoes 11 a 13 de uma ordem arrumada a mao.
  { int nAd3 = addons_n(), q, c, given;
    static int addonOf[DECL_MAX];
    static char off_flag[DECL_MAX];
    QuotaAddon ad[16];
    int slotAd[16], slotCand[16];
    if (nAd3 > 16) nAd3 = 16;
    for (c = 0; c < nDecl; c++) {
      addonOf[c] = -1;
      off_flag[c] = (char)off(&decls[c]);
      for (q = 0; q < nAd3; q++) {
        const char *b = addons_base(q);
        if (b && b[0] && decls[c].base && !strcmp(decls[c].base, b)) { addonOf[c] = q; break; }
      }
    }
    for (q = 0; q < nAd3; q++) {
      ad[q].active = addons_active(q);
      // NOVO: este perfil nunca viu fileira dele (rows.c) e nenhuma das
      // declaradas agora esta desligada — na TV, na conta ou engolida por
      // colecao. Uma desligada e uma decisao sobre o addon.
      ad[q].new_one = ad[q].active && row_addon_new(addons_id_manifest(q), addons_base(q));
      for (c = 0; c < nDecl && ad[q].new_one; c++)
        if (addonOf[c] == q && off_flag[c]) ad[q].new_one = 0;
    }
    given = quota_slot_guaranteed(order, nOrder, addonOf, off_flag, ad, nAd3,
                                ceiling - nPinned, row_has_order(), slotAd, slotCand, 16);
    if (register_)
      for (q = 0; q < given && q < 16; q++) {
        int pos = 0;
        while (pos < nOrder && order[pos] != slotCand[q]) pos++;
        printf("[desc] slot guaranteed (new addon): %s goes in at %d (%s)\n",
               addons_name(slotAd[q]), pos, decls[slotCand[q]].title_text);
      }
  }

  // Uma resposta nova de manifesto nao muda a estrutura que a pessoa ja
  // aceitou. Enquanto a assinatura owner/perfil/idioma/config continuar
  // valida, pedimos apenas chaves presentes no snapshot; o usuario pode
  // acrescentar uma fileira explicitamente em Ajustes, o que invalida a
  // assinatura e libera a proxima montagem. Ainda registramos todas as
  // declaracoes em rows.c acima para permitir essa escolha depois.
  if (home_state_context_valid()) {
    int w = 0;
    for (k = 0; k < nOrder; k++) {
      const Decl *d = &decls[order[k]];
      if (home_state_has_row(d->key2)) order[w++] = order[k];
    }
    nOrder = w;
    // O snapshot aceito define a ordem estável. O manifesto pode reordenar
    // suas declarações entre ciclos sem representar uma escolha do usuário.
    for (k = 1; k < nOrder; k++) {
      int current = order[k];
      int rank = home_state_order_row(decls[current].key2), j = k;
      while (j > 0) {
        int prev = home_state_order_row(decls[order[j - 1]].key2);
        if (prev < 0 || (rank >= 0 && prev <= rank)) break;
        order[j] = order[j - 1]; j--;
      }
      order[j] = current;
    }
  }
  return nOrder;
}

// AS DECLARACOES DA ULTIMA MONTAGEM, fora de build(). Eram `static` dentro
// dela; sairam para structNewAsksNet poder refazer a escolha no fim da
// mesma volta. So build() escreve, e so no fio dela.
static Decl declsLayout[DECL_MAX];
static int nDeclsLayout;
// 1 para cada declaracao que virou pedido de rede nesta volta.
static char declRequested[DECL_MAX];

// A FONTE (dono, perfil, idioma, addons) continua a mesma de quando a volta
// comecou? E so ela que torna o dado buscado imprestavel. home_state_gen
// e chamada para o log dizer, na hora, o que mudou.
static int sourceIntact(const HomeContext *ini) {
  HomeContext c;
  (void)home_state_gen();
  home_state_context(&c);
  return !(home_state_changes(ini, &c) & HOME_STATE_CHANGED_SOURCE);
}

// COM A ESTRUTURA DE AGORA, UMA MONTAGEM NOVA PEDIRIA ALGO QUE ESTA NAO PEDIU?
//
// Refaz a escolha de build() — mesma ordem (sortCandidates), mesmo filtro
// (desligada, que ja inclui a colecao que engole), mesmo teto — e anda pelos
// candidatos como o laco de rodadas anda. Candidato que ja virou fileira ocupa
// vaga; candidato pedido que nao respondeu e pulado (a montagem tambem pulou e
// seguiu adiante); o primeiro que NUNCA foi pedido e a resposta "sim", com o
// nome em `qual` para o log.
//
// Casos que isto separa: colecao nova engolindo fileiras (o teto abre vaga
// para catalogos que ficaram de fora), fileira religada ou promovida pela
// ordem da conta, limite maior. Ordem trocada entre fileiras ja buscadas,
// fileira escondida e limite menor dao "nao" — a remontagem sem rede resolve.
static int structNewAsksNet(const CatRow *rows_, int nRows_,
                                 char *which, size_t sizeWhich) {
  int order[DECL_MAX], nOrder, ceiling = 0, nPinned = 0, full, k, t;
  if (which && sizeWhich) which[0] = 0;
  if (nDeclsLayout < 1) return 0;
  for (t = 0; t < nRows_; t++)
    if (!strcmp(rows_[t].key2, "continue_watching")) nPinned++;
  readPrefs();
  nOrder = sortCandidates(declsLayout, nDeclsLayout, order, nPinned, 0, &ceiling);
  full = nPinned;
  for (k = 0; k < nOrder && full < ceiling; k++) {
    const Decl *d = &declsLayout[order[k]];
    int repeated = 0;
    if (off(d)) continue;
    for (t = 0; t < k && !repeated; t++)
      if (!strcmp(declsLayout[order[t]].key2, d->key2)) repeated = 1;
    if (repeated) continue;
    for (t = 0; t < nRows_; t++) if (!strcmp(rows_[t].key2, d->key2)) break;
    if (t < nRows_) { full++; continue; }
    if (declRequested[order[k]]) continue;
    if (which && sizeWhich) snprintf(which, sizeWhich, "%s", d->title_text);
    return 1;
  }
  return 0;
}

static unsigned long long descNowMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull;
}

// --- WATCHLIST E COLECAO DO TRAKT, EM PARALELO E NA TELA ASSIM QUE CHEGAM ---
//
// Eram buscadas no FIM de build(), depois de todos os manifestos e de todos
// os catalogos, e so entravam na tela com a publicacao completa. MEDIDO na C9
// do dono (1.4.6-dev): "[trakt] watchlist: 112" e "collection: 98" aos 360 s,
// 45 s depois de escolher o perfil — o "Trakt demorou muito para aparecer" —
// enquanto as duas respostas nao dependem de addon nenhum.
//
// Agora um fio proprio as busca no primeiro instante da volta, e build() as
// poe na tela no primeiro ponto em que estiverem prontas: dentro de cada
// publicacao em partes (tela vazia/parcial) ou, com uma home inteira na tela,
// por cat_merge_lists — que so marca e acrescenta, sem trocar fileira. No
// fim entram no lote como antes (mesmo lugar, mesma ordem), e a publicacao
// completa e quem poda o que saiu da lista.
//
// O fio e DESTACADO e o pedido tem dono: build() que desiste no meio (volta
// condenada) larga o pedido e quem termina por ultimo libera.
#define LIST_TRAKT_MAX 400
typedef struct {
  CatItem *wl, *col;
  int nWl, nCol;
  int ready, dropped;
} ListsTrakt;
static pthread_mutex_t listsLock = PTHREAD_MUTEX_INITIALIZER;

static void listsFree(ListsTrakt *j) {
  if (!j) return;
  free(j->wl); free(j->col); free(j);
}

static CatItem *listFetch(const char *which, int *n) {
  CatItem *v = malloc(sizeof(CatItem) * LIST_TRAKT_MAX), *smaller;
  *n = 0;
  if (!v) return NULL;
  *n = trakt_list(which, v, LIST_TRAKT_MAX);
  if (*n <= 0) { free(v); *n = 0; return NULL; }
  smaller = realloc(v, sizeof(CatItem) * (size_t)*n);
  return smaller ? smaller : v;
}

static void *threadLists(void *u) {
  ListsTrakt *j = u;
  int nw = 0, nc = 0;
  CatItem *wl = listFetch("watchlist", &nw);
  CatItem *col = listFetch("collection", &nc);
  pthread_mutex_lock(&listsLock);
  if (j->dropped) {
    pthread_mutex_unlock(&listsLock);
    free(wl); free(col); free(j);
    return NULL;
  }
  j->wl = wl; j->nWl = nw; j->col = col; j->nCol = nc;
  j->ready = 1;
  pthread_mutex_unlock(&listsLock);
  return NULL;
}

// NULL se nem o fio deu para criar: build() busca no fim, no proprio fio.
static ListsTrakt *listsDrop(void) {
  ListsTrakt *j = calloc(1, sizeof *j);
  pthread_t t;
  if (!j) return NULL;
  if (pthread_create(&t, NULL, threadLists, j) != 0) { free(j); return NULL; }
  pthread_detach(t);
  return j;
}

static int listsReady(ListsTrakt *j) {
  int r;
  if (!j) return 0;
  pthread_mutex_lock(&listsLock);
  r = j->ready;
  pthread_mutex_unlock(&listsLock);
  return r;
}

// Quem desiste de uma volta larga o pedido: se o fio ja acabou, libera aqui;
// senao ele libera quando acabar.
static void listsAbandon(ListsTrakt *j) {
  int ready;
  if (!j) return;
  pthread_mutex_lock(&listsLock);
  ready = j->ready;
  if (!ready) j->dropped = 1;
  pthread_mutex_unlock(&listsLock);
  if (ready) listsFree(j);
}

// PUBLICACAO EM PARTES, com as listas do Trakt (se ja chegaram) de rabo.
// `n` e o tamanho do lote de verdade; as listas vao para depois dele como
// rascunho — a proxima fileira escreve por cima, e a publicacao seguinte as
// copia de novo. Com o lote sem espaco e sem memoria para crescer, publica sem
// as listas: elas voltam na proxima.
static void publishPartial(CatItem **batch, int *cap, int n,
                            const CatRow *rows_, int nf, ListsTrakt *j,
                            int *listsInScreen) {
  int extra = 0;
  if (listsReady(j)) extra = j->nWl + j->nCol;
  if (extra && n + extra > *cap) {
    CatItem *bigger = realloc(*batch, sizeof(CatItem) * (size_t)(n + extra));
    if (bigger) { *batch = bigger; *cap = n + extra; } else extra = 0;
  }
  if (extra) {
    if (j->nWl) memcpy(*batch + n, j->wl, sizeof(CatItem) * (size_t)j->nWl);
    if (j->nCol) memcpy(*batch + n + j->nWl, j->col, sizeof(CatItem) * (size_t)j->nCol);
    if (listsInScreen && !*listsInScreen) {
      *listsInScreen = 1;
      printf("[desc] Trakt lists on screen with the rows: %d + %d\n", j->nWl, j->nCol);
      milestone("listas do trakt na tela");
    }
  }
  cat_set_all(*batch, n + extra, rows_, nf);
  partialInScreen = 1;
}

static void *build(void *u) {
  // O lote tambem cresce: era dimensionado por CAT_MAX e por isso herdava o
  // mesmo teto arbitrario.
  int cap = 128;
  CatItem *batch = malloc(sizeof(CatItem) * (size_t)cap);
  int n = 0, i;
  int nResume = 0;

  unsigned myGen = layoutGen;
  // O CONTEXTO EM QUE ESTA VOLTA BUSCA, em partes (ver home_state.h). A
  // identidade vale do inicio: o Trakt e lido logo abaixo. Os addons sao
  // recapturados no instante em que a lista e lida, e a estrutura no instante
  // em que a ordem e decidida — e contra ESSES instantes que o fim compara.
  HomeContext ctxIni;
  char ownerIni[64];
  (void)home_state_gen();
  home_state_context(&ctxIni);
  snprintf(ownerIni, sizeof ownerIni, "%s", session_user() ? session_user() : "");
  // PUBLICAR EM PARTES SO COM A TELA VAZIA.
  //
  // A publicacao fileira a fileira existe para a PRIMEIRA home aparecer cedo.
  // Numa volta seguinte (sync que trouxe addons, remontagem pedida, ciclo de
  // 5 min) ela e o oposto disso: a home que estava inteira na tela encolhe
  // para duas fileiras e vai crescendo de novo — MEDIDO no log desta LG,
  // "[home] 13 fileiras na tela" seguido de "6", "8", "9", "11", "13", "14"...
  // Era o "ela fica recarregando" do dono. Com algo na tela, a volta monta em
  // silencio e publica UMA vez no fim — e so se mudou (ver a assinatura).
  // Tela PARCIAL (o que uma volta condenada chegou a publicar em partes) conta
  // como vazia: ver partialInScreen.
  // O catalogo do pacote tem itens, mas nenhuma fileira da conta. Esperar
  // todos os addons por causa dele deixa a primeira Home presa no exemplo.
  // Um cache real ou uma Home ja montada conserva as fileiras enquanto atualiza.
  int progressive = (cat_n_rows() == 0) || partialInScreen;
  // As listas do Trakt ja foram para a tela nesta volta (em partes ou mescladas).
  int listsInScreen = 0;
  // Tamanho do lote na ultima publicacao em partes DESTA volta; -1 = nenhuma.
  int nPublished = -1;
  // Onde a volta estava quando foi condenada, para a linha do log.
  const char *whereStopped = "";
  ListsTrakt *lists = NULL;
  // Versao da lista de addons que maniDrop viu. Ver o relargar na leitura.
  unsigned versionStart;
  (void)u;
  if (!batch) { fetching = 0; return NULL; }

  // O "continue assistindo" vem PRIMEIRO e do Trakt. A home usa as primeiras
  // posicoes do catalogo nessa fileira, entao a ordem aqui e o que define o
  // que aparece la — e o historico tem de ganhar das recomendacoes.
  milestone("montar: inicio");
  // OS MANIFESTOS COMECAM A CHEGAR AGORA, nao daqui a seis segundos. Ver o
  // cabecalho de maniDrop: eles nao dependem do Trakt, e eram o bloco de 7 s
  // logo depois dele.
  versionStart = addons_version();
  desc_targets_search_reset();
  maniDrop();
  // E a watchlist/colecao do Trakt tambem: ver ListsTrakt.
  lists = listsDrop();
  // VOLTA CONDENADA PARA AQUI, e nao no fim. desc_repeat (credencial, idioma,
  // addons depois de a lista ser lida) troca layoutGen, e uma volta com a
  // geracao velha ja estava destinada ao descarte do fim — so que chegava la
  // depois de pagar todos os manifestos e catalogos. MEDIDO na C9 do dono: 45 s
  // de uma volta que ninguem ia ver. Os pontos abaixo sao os seguros: fora de
  // trava, sem fio de catalogo esperando por quem sai.
#define DOOMED(where) (myGen != layoutGen ? (whereStopped = (where), 1) : 0)
  // AS LISTAS DO TRAKT ASSIM QUE CHEGAREM, em qualquer ponto seguro. Com a
  // home inteira na tela (volta silenciosa) so marca e acrescenta; em partes,
  // entram de rabo na publicacao seguinte (ou nesta, se ja houve uma).
#define LISTS_IF_READY() do { \
    if (!listsInScreen && listsReady(lists) && lists->nWl + lists->nCol > 0 && \
        myGen == layoutGen && sourceIntact(&ctxIni)) { \
      if (!progressive) { \
        listsInScreen = 1; \
        if (lists->nWl) cat_merge_lists(lists->wl, lists->nWl); \
        if (lists->nCol) cat_merge_lists(lists->col, lists->nCol); \
        milestone("listas do trakt na tela"); \
      } else if (n == nPublished || n == 0) { \
        /* So com o lote igual ao que esta na tela: o rabo de rascunho nao \
           pode cobrir item que ainda nao foi publicado. */ \
        if (nPublished < 0) nRowsBuilt = 0; \
        nPublished = n; \
        publishPartial(&batch, &cap, n, rowsBuilt, nRowsBuilt, \
                        lists, &listsInScreen); \
      } \
    } } while (0)
  /* Read-only snapshot: catalog loading never fetches or merges playback. */
  int cwCount = cw_service_snapshot(NULL, 0);
  if(cwCount>cap) {
    CatItem *larger=realloc(batch,(size_t)cwCount*sizeof *batch);
    if(larger){batch=larger;cap=cwCount;}
  }
  nResume = cw_service_snapshot(batch, cap);
  n += nResume;
  cw_service_refresh();
  if (DOOMED("depois do continuar assistindo")) goto doomed;
  LISTS_IF_READY();
#define ENSURES(howmany) do { \
    if (n + (howmany) > cap) { \
      int newCap = cap; \
      CatItem *bigger; \
      while (newCap < n + (howmany)) newCap *= 2; \
      bigger = realloc(batch, sizeof(CatItem) * (size_t)newCap); \
      if (bigger) { batch = bigger; cap = newCap; } \
    } } while (0)

  // As fileiras vem dos CATALOGOS declarados nos manifestos dos addons, e nao
  // de uma lista fixa. A ordem, o que fica de fora e os nomes seguem o
  // algoritmo do web (sortAndFilterRowsInternal), com as preferencias lidas de
  // art/fileiras.txt.
  {
    // static: 256 entradas passam de 200 KB, e isso nao cabe com folga na
    // pilha de um fio. build() roda uma vez e num fio so, entao nao ha
    // reentrada que isto quebre.
    Decl *decls = declsLayout;
    int nDecl = 0, k;
    CatRow row_i[CAT_ROW_MAX];
    int nRow = 0;
    // A fileira 0 e "Continuar assistindo", que ja foi montada acima. Ela e
    // SINTETICA: nao esta na ordem do web e nao pode ser desligada por chave —
    // no app ela existe sempre que ha progresso.
    if (nResume > 0) {
      CatRow *f0 = &row_i[nRow++];
      memset(f0, 0, sizeof *f0);
      snprintf(f0->key2,  sizeof f0->key2,  "continue_watching");
      snprintf(f0->title_text, sizeof f0->title_text, "Continue Watching");
      snprintf(f0->kind,   sizeof f0->kind,   "movie");
      f0->ini = 0; f0->n = nResume;
    }

    readPrefs();
    pthread_mutex_lock(&discCatsLock);
    nDiscCats = 0;
    pthread_mutex_unlock(&discCatsLock);
    // Os alvos ja foram zerados antes de largar os downloads. Cada manifesto
    // pronto os registra cedo; readManifest apenas confirma os ausentes.
    outsideQuotaRelease();
    nSoSearchBack = 0;
    // Sem `nDecl < DECL_MAX` no laco: com o vetor cheio o manifesto do addon
    // seguinte nem era baixado, e AIOStreams e Akashi TV ficavam invisiveis
    // para o app inteiro so porque o Xperience, lido antes, declara 605
    // catalogos. readManifest ja para de GRAVAR sozinho quando enche.
    // A LISTA DE ADDONS E LIDA AQUI. Marcar o instante e o que permite dizer,
    // no fim, se um pedido de remontagem que chegou no meio do caminho ja foi
    // atendido por esta volta. Ver genRequested.
    pthread_mutex_lock(&listLock);
    genRead = genRequested;
    listReadInBack = 1;
    { HomeContext c; home_state_context(&c); ctxIni.addons = c.addons; }
    pthread_mutex_unlock(&listLock);
    // A LISTA MUDOU DESDE A LARGADA (o sync entregou os addons do perfil com
    // a volta ja no ar, o caso da escolha de perfil): os downloads em paralelo
    // eram das URLs da lista VELHA, e cada addon da nova caia no net_download
    // serial de readManifest — um de cada vez, ate 20 s cada. MEDIDO na C9 do
    // dono: 30 s entre "continuar assistindo" e "manifestos lidos" com 12
    // addons. Larga de novo com a lista de agora; o cache por URL+versao e o
    // mesmo, e os fios da largada velha saem sozinhos (maniGen).
    if (addons_version() != versionStart) {
      printf("[desc] addon list changed since the start: list manifests "
             "new one in parallel\n");
      fflush(stdout);
      versionStart = addons_version();
      desc_targets_search_reset();
      maniDrop();
    }
    // TODO ADDON TEM O MANIFESTO LIDO, e a guarda `addons_has_catalog(i)` que
    // estava aqui foi TIRADA de proposito.
    //
    // Ela era circular: a capacidade que ela consulta sai DESTE mesmo manifesto.
    // Enquanto ninguem abria a tela de addons dos Ajustes a capacidade ficava na
    // suposicao otimista (1) para sempre, entao a guarda nunca cortava nada e o
    // laco lia todos — o comportamento certo, por acidente. Ao passar a aprender
    // as capacidades no arranque (addons_manifest_read) o acidente acabou: da
    // SEGUNDA volta em diante um addon com catalogo=0 deixaria de ter o
    // manifesto lido.
    //
    // E ISSO QUEBRARIA A BUSCA, que e o ponto. Os alvos de busca sao
    // registrados dentro de readManifest (ver desc_target_search la), e
    // desc_targets_search_reset() limpa a lista no comeco de cada volta: um addon
    // que declare catalogo buscavel sem declarar o recurso "catalog" — e addon
    // real e desleixado com isso — perderia os alvos dele na segunda volta e a
    // busca ficaria menor sem nada dizendo por que.
    //
    // O CATALOGO QUE NAO APARECE NA HOME CONTINUA ATIVO PARA BUSCAR. Essa e a
    // regra, e ela nao depende de teto, de ordem nem de liga/desliga: quem
    // filtra fileira e o laco de rodadas mais abaixo, e ele mexe em `decls`,
    // nunca nos alvos. Um addon sem catalogo nenhum devolve zero Decl e nao
    // registra alvo nenhum, entao o custo de ler o manifesto dele e um pedido
    // por volta e mais nada.
    // COTA POR ADDON, e nao primeiro a chegar leva tudo.
    //
    // O teto de DECL_MAX era repartido por ordem: quem fosse lido antes gastava
    // quantas vagas quisesse. O Xperience declara 605 catalogos e e o segundo da
    // lista, entao ele sozinho tomava as 256 e TODO addon depois dele ficava com
    // ZERO declaracoes — manifesto lido (a busca funciona), mas nenhum catalogo
    // que pudesse virar fileira. Medido nesta TV: as 6 fileiras de catalogo da
    // home eram todas do Xperience; AIOStreams, Akashi TV e Bingecat nao tinham
    // nenhuma. Foi o relato do Bingecat que expos isso, mas o defeito nao e do
    // addon nem do manifesto dele: e de quem reparte as vagas.
    //
    // Subir o teto nao resolve — 605 de um addon so estoura qualquer numero
    // razoavel, e o vetor e estatico. Repartir resolve.
    //
    // A conta: cada addon tem direito a DECL_MAX/n. Quem declara menos que a
    // cota deixa a sobra para os SEGUINTES (`folga`), entao nada se perde
    // quando ha addon pequeno — OpenSubtitles nao declara catalogo nenhum e
    // passa a cota inteira dele adiante. Uma volta so, sem reler manifesto:
    // reler custaria um pedido de rede por addon.
    versionManifests = addons_version();
    { int catalogDeclared = 0;
      int nAd = addons_n();
      int quota = nAd > 0 ? DECL_MAX / nAd : DECL_MAX;
      int slack = 0;
      if (quota < 1) quota = 1;
      for (i = 0; i < nAd; i++) {
        int ceiling = quota + slack;
        int reads, real = 0, promoted = 0;
        LISTS_IF_READY();
        if (DOOMED("lendo os manifestos")) goto doomed;
        if (ceiling > DECL_MAX - nDecl) ceiling = DECL_MAX - nDecl;
        reads = readManifest(i, addons_base(i), decls + nDecl, ceiling,
                             addons_active(i), &real, &promoted);
        if (addons_active(i) && real > 0) catalogDeclared = 1;
        nDecl += reads;
        slack = reads < quota + slack ? quota + slack - reads : 0;
        // ISSUE #42(a): a linha de sempre ("N catalog(s) declarado(s)") nao
        // dizia se N era o TOTAL do addon ou so o que a cota deixou passar —
        // quem lia o log via "8 catalog(s)" e nao tinha como saber que o
        // addon declarava 40. `real` (o total que o manifesto tem de verdade,
        // contado em readManifest mesmo depois de `saida` encher) torna o
        // corte visivel e diz o numero que falta.
        if (!addons_active(i))
          printf("[desc]   %s: off in the account, no catalog becomes a row\n",
                 addons_name(i));
        else if (real > reads)
          printf("[desc]   %s: %d catalog(s) declared (quota %d, "
                 "manifest has %d — %d left out by quota; %d chosen "
                 "beyond the manifest order)\n",
                 addons_name(i), reads, quota, real, real - reads, promoted);
        else
          printf("[desc]   %s: %d catalog(s) declared (quota %d)\n",
                 addons_name(i), reads, quota);
      }
      searchCinemetaReconcile(catalogDeclared);
    }
    // FORA OS QUE SO RESPONDEM COM TERMO DE BUSCA, antes de ordenacao e cota.
    //
    // Ver requiresSearch(): eles respondem vazio ao unico pedido que a home sabe
    // fazer. Tirar aqui, e nao no laco de rodadas, e o que impede que gastem
    // vaga do teto — inclusive a "vaga garantida" do addon, que era como um
    // addon inteiro acabava representado na home por uma fileira que nunca teve
    // conteudo. Os alvos de BUSCA ja foram registrados dentro de readManifest e
    // nao passam por aqui: o catalogo continua buscavel, so deixa de fingir que
    // e fileira.
    { int r2, w2 = 0, cut = 0;
      for (r2 = 0; r2 < nDecl; r2++) {
        if (decls[r2].requiresStop) {
          if (cut < 6)
            printf("[desc]   outside home (only answers with search): %s\n", decls[r2].title_text);
          cut++;
          continue;
        }
        if (w2 != r2) decls[w2] = decls[r2];
        w2++;
      }
      cut += nSoSearchBack;
      if (cut)
        printf("[desc] %d catalog(s) only answer with search and don't become rows\n", cut);
      nDecl = w2; }
    printf("[desc] %d catalogs declared by the addons\n", nDecl);
    // TRAKT ROWS (1.5.44): the owner's watchlist, collection, recommendations
    // and personal lists, as synthetic catalogs. They ride the same machinery
    // as an addon's catalog (order, limit, card shape, rows sheet) and are
    // OFF until switched on in the rows sheet — see row_eh_trakt.
    nDecl += traktDecls(decls + nDecl, DECL_MAX - nDecl);
    // FANTASMAS. Addon removido da conta deixava os catalogos dele na lista de
    // fileiras — e na home — ate o proximo login (@rawldon). Aqui TODOS os
    // manifestos desta volta ja foram lidos, entao a lista de addons vivos e
    // completa e a poda e segura: so cai catalogo cujo addon nao esta mais na
    // conta E que ninguem registrou nesta sessao.
    //
    // E SO COM UMA LISTA QUE SE SABE COMPLETA E DESTE PERFIL. Tres condicoes,
    // todas medidas como falha na C9 do dono (24/09, "16 row(s) de addon
    // que ja nao existe sairam da lista" no arranque, com 4 addons do pacote
    // contra os 12 da conta do perfil 1):
    //   - a lista veio da conta do perfil ativo (row_prune_catalogs compara
    //     addons_profile_da_list com o perfil da escolha);
    //   - e a MESMA lista com que esta volta leu os manifestos: trocada no
    //     meio, os ids dela ainda estao vazios e nada casaria;
    //   - todo addon tem o id do manifesto: um que nao respondeu nesta volta
    //     teria as fileiras dele tomadas por fantasma.
    { const char *ids[16], *bases[16];
      int in = addons_n(), q, noId = 0;
      if (in > 16) in = 16;
      for (q = 0; q < in; q++) {
        ids[q] = addons_id_manifest(q); bases[q] = addons_base(q);
        if (!ids[q] || !ids[q][0]) noId++;
      }
      if (addons_version() != versionManifests)
        printf("[rows] pruning deferred: the addon list changed during the round\n");
      else if (noId)
        printf("[rows] pruning deferred: %d addon(s) without a manifest read this round\n", noId);
      else if (row_prune_catalogs(ids, bases, in, addons_profile_da_list()))
        row_write_log(); }

    // ALVOS DE BUSCA. Independem da ordem/filtro das FILEIRAS da home: um
    // catalogo pode estar desativado na home e ainda assim ser bom para
    // procurar (o Akashi so tem busca, nao tem fileira que valha a pena).
    printf("[desc] %d search targets\n", desc_search_n_targets());
    milestone("manifestos lidos");
    LISTS_IF_READY();
    if (DOOMED("depois dos manifestos")) goto doomed;

    // ensureOrderKeysWithPrefs: a ordem salva primeiro, e as chaves NOVAS
    // acrescentadas no fim. Catalogo que o addon passou a declarar hoje entra
    // por ultimo, nao no meio — e o que evita a home se reorganizar sozinha.
    {
      int order[DECL_MAX];
      int nOrder, ceiling;
      nDeclsLayout = nDecl;
      memset(declRequested, 0, sizeof declRequested);
      { HomeContext c; home_state_context(&c);
        ctxIni.settings = c.settings; ctxIni.rows = c.rows;
        ctxIni.orderAccount = c.orderAccount; ctxIni.collections = c.collections; }
      nOrder = sortCandidates(decls, nDecl, order, nRow, 1, &ceiling);
      // OS QUE A COTA NAO LEU TAMBEM PODEM SER ESCOLHIDOS (#126). Entram na
      // lista de Fileiras da Home DEPOIS dos candidatos e sem despejar
      // ninguem; escolher um la (ligar/mover para a home) e o que faz a cota da
      // proxima volta le-lo — ver prioCatalog. Nao custa rede: nenhum deles e
      // pedido ate ser escolhido.
      if (nOutsideQuota > 0) {
        int q;
        for (q = 0; q < nOutsideQuota; q++)
          row_register_if_fits(outsideQuota[q].key2, outsideQuota[q].title_text,
                                  outsideQuota[q].addon, outsideQuota[q].kind);
        row_write_log();
        printf("[desc] %d catalog(s) beyond the quota listed in Home rows "
               "to choose from\n", nOutsideQuota);
      }
      outsideQuotaRelease();

      int markedFirst = 0;
      // Instrumentacao do arranque. Antes dava para ver o TOTAL de fileiras e
      // nada mais: catalogo que nao respondeu, catalogo vazio e catalogo
      // declarado duas vezes saiam todos como "uma fileira a menos", sem uma
      // linha dizendo qual dos tres foi.
      int requests = 0, replied = 0, empty = 0, duplicates = 0;
      int cursor = 0, rounds = 0;
      // Zera POR CICLO. Um contador que so cresce diria, na terceira volta, um
      // numero que e a soma de tres montagens — e a linha [col] existe para
      // descrever a montagem que acabou de acontecer.
      swallowedInDecl = 0;
      // EM RODADAS, e nao num lote so. Com um lote de exatamente `teto`
      // pedidos, cada catalogo que responde VAZIO custa uma fileira a menos na
      // tela: o dono escolheria 7 e veria 5, sem nada dizendo por que. A rodada
      // seguinte pede exatamente o que faltou. O caso comum — todos respondendo
      // — continua sendo UMA rodada, com o mesmo custo de antes.
      while (nRow < ceiling && cursor < nOrder) {
        int target = ceiling - nRow;
        RoundCat *rod;
        TaskCat *tasks;
        int nTasks = 0;
        if (DOOMED("antes de pedir os catalogos")) goto doomed;
        rod = calloc(1, sizeof *rod);
        tasks = rod ? calloc((size_t)target, sizeof(TaskCat)) : NULL;
        if (!tasks) { free(rod); break; }
        rod->t = tasks;
        rounds++;
        // ETAPA 1 — escolher as fileiras DESTA rodada. Os filtros (desligada,
        // repetida) sao locais e baratos; fazer isto antes deixa os fios so com
        // a parte cara, que e a rede.
        for (; cursor < nOrder && nTasks < target; cursor++) {
          Decl *d = &decls[order[cursor]];
          int t, repeated = 0;
          if (off(d)) {
            if (insideOfCollectionVisible(d)) swallowedInDecl++;
            continue;
          }
          // MESMA CHAVE DUAS VEZES = MESMA FILEIRA DUAS VEZES. Acontece quando
          // o mesmo addon entra duas vezes na lista (`addons.txt` mais a conta)
          // ou quando um manifesto declara o catalogo repetido: a chave e
          // <addonId>_<tipo>_<catalogoId> e fica identica, e a home mostrava a
          // fileira em duplicata com os MESMOS titulos. Dois addons DIFERENTES
          // declarando o mesmo id nao caem aqui de proposito — sao catalogos
          // distintos, com conteudo possivelmente distinto.
          for (t = 0; t < nRow; t++)
            if (!strcmp(row_i[t].key2, d->key2)) { repeated = 1; break; }
          for (t = 0; !repeated && t < nTasks; t++)
            if (!strcmp(tasks[t].d->key2, d->key2)) { repeated = 1; break; }
          if (repeated) { duplicates++; continue; }
          tasks[nTasks].d = d;
          // COPIAS para o fio: um fio largado por lento sobrevive a esta volta,
          // e `decls` (estatico) e a lista de addons ja podem ser de outra.
          snprintf(tasks[nTasks].base, sizeof tasks[nTasks].base, "%s", d->base ? d->base : "");
          snprintf(tasks[nTasks].kind, sizeof tasks[nTasks].kind, "%s", d->kind);
          snprintf(tasks[nTasks].id, sizeof tasks[nTasks].id, "%s", d->id);
          nTasks++;
          declRequested[order[cursor]] = 1;
        }
        if (!nTasks) { free(tasks); free(rod); break; }
        requests += nTasks;
        rod->nT = nTasks;
        rod->refs = 1;                       // quem monta
        rod->startMs = rod->lastReadyMs = descNowMs();

        // ETAPA 2 — CAT_THREADS trabalhando na fila, DESTACADOS: quem monta nao
        // espera fio nenhum no fim da rodada (ver RoundCat).
        { int created = 0, q;
          for (q = 0; q < CAT_THREADS && q < nTasks; q++) {
            pthread_t tf;
            pthread_mutex_lock(&catLock); rod->refs++; pthread_mutex_unlock(&catLock);
            if (pthread_create(&tf, NULL, threadCatalog, rod) == 0) { pthread_detach(tf); created++; }
            else { pthread_mutex_lock(&catLock); rod->refs--; pthread_mutex_unlock(&catLock); }
          }
          // Sem NENHUM fio (pthread_create falhou em todos), le em serie no
          // proprio fio: pior desempenho, mesmo resultado. Melhor que home vazia.
          if (!created) {
            pthread_mutex_lock(&catLock); rod->refs++; pthread_mutex_unlock(&catLock);
            threadCatalog(rod);
          }

          // ETAPA 3 — montar NA ORDEM, publicando cada fileira assim que o balde
          // dela fica pronto. Esperar o balde k nao desperdica tempo: os fios
          // seguem enchendo k+1, k+2 enquanto este e consumido.
          for (k = 0; k < nTasks && nRow < ceiling; k++) {
            const Decl *d = tasks[k].d;
            int got, answered, dropped = 0;
            int stateLine = 0;
            const CatItem *origin = tasks[k].items;
            // Rascunho de quem monta para a linha anterior de um catalogo
            // LARGADO: o balde dele ainda e do fio, que pode escrever nele.
            // static: 12 CatItem passam de 190 KB, e build() roda num fio so.
            static CatItem daLinePrev[MAX_BY_ROW];
            for (;;) {
              int pr;
              unsigned long long now = descNowMs();
              pthread_mutex_lock(&catLock);
              pr = tasks[k].ready;
              // O CATALOGO LENTO NAO SEGURA A RODADA. Fila vazia (nada mais
              // para comecar), nenhum catalogo terminou ha CAT_WAIT_SILENCE_MS
              // e este esta no ar ha CAT_WAIT_MIN_MS: publica sem ele. MEDIDO
              // na C9 do dono: "[rede] falha 28" (os 8 s do readCatalog) era a
              // ultima linha antes do resumo da rodada — os outros ja tinham
              // chegado. A resposta, se vier, o fio joga fora.
              if (!pr && tasks[k].startMs && rod->next >= rod->nT &&
                  now - rod->lastReadyMs >= CAT_WAIT_SILENCE_MS &&
                  now - tasks[k].startMs >= CAT_WAIT_MIN_MS) {
                tasks[k].kickoff = 1;
                dropped = 1;
              }
              pthread_mutex_unlock(&catLock);
              if (pr || dropped) break;
              if (DOOMED("esperando os catalogos")) { roundRelease(rod); goto doomed; }
              LISTS_IF_READY();
              SDL_Delay(10);
            }
            if (dropped) {
              got = 0; answered = 0;
              printf("[desc] slow catalog: %s (%s); going on without it after %llu ms\n",
                     d->title_text, d->nameAddon,
                     (unsigned long long)(descNowMs() - tasks[k].startMs));
            } else {
              got = tasks[k].n;
              answered = tasks[k].answered;
            }
            if (answered) replied++;
            if (answered && !got) {
              // Respondeu SEM `metas`: o catalogo existe e esta vazio hoje. Nao e
              // erro e nao pode virar titulo pendurado na home — a rodada seguinte
              // pede outro no lugar dele.
              empty++;
              printf("[desc] empty catalog: %s\n", d->title_text);
              // Vazio valido: conserva a chave da fileira na estrutura. A
              // proxima fileira nao muda de identidade por causa de um feed
              // que respondeu corretamente sem itens.
              stateLine = 1;
            }
            if (!answered && !got) {
              // ISSUE #42(a): antes disto o log so tinha o resumo do fim da
              // rodada ("N pedidos, M responderam") — quem quisesse saber QUAL
              // fileira sumiu tinha de adivinhar por subtracao. Nomear o
              // catalogo aqui, igual ao "catalogo vazio" acima, e o que falta
              // para responder "por que esta fileira nao apareceu" por fileira
              // pedida, e nao so por total.
              if (!dropped)
                printf("[desc] catalog with no reply in time: %s (%s)\n",
                       d->title_text, d->nameAddon);
              // Timeout preserva o ultimo lote bom desta chave. No primeiro
              // arranque, sem snapshot, segue omitida de forma segura.
              got = linePrev(d->key2, daLinePrev, MAX_BY_ROW, NULL);
              origin = daLinePrev;
              if (!got) continue;
            }
            ENSURES(MAX_BY_ROW + 2);
            if (got > cap - n) got = cap - n;
            if (got > 0) {

              memcpy(batch + n, origin, sizeof(CatItem) * (size_t)got);
            }
          {
            CatRow *f = &row_i[nRow++];
            memset(f, 0, sizeof *f);
            snprintf(f->key2,  sizeof f->key2,  "%s", d->key2);
            snprintf(f->title_text, sizeof f->title_text, "%s", d->title_text);
            snprintf(f->kind,   sizeof f->kind,   "%s", d->kind);
            snprintf(f->base,   sizeof f->base,   "%s", d->base ? d->base : "");
            snprintf(f->catId,  sizeof f->catId,  "%s", d->id);
            f->ini = n; f->n = got; f->state = stateLine;
          }
          n += got;
          printf("[desc] row %d: %s (%d)\n", nRow - 1, d->title_text, got);
          // PUBLICA A CADA FILEIRA, em vez de so no fim.
          //
          // Medido no Mac: o catalogo da rede so aparecia aos 12.991 ms, e ate
          // la a home mostrava apenas o catalogo estatico do pacote. Na TV e
          // pior. A referencia mostra conteudo em 1,7 s — nao porque a rede dela
          // seja mais rapida, mas porque ela mostra o que ja tem.
          //
          // cat_set_all troca o bloco inteiro de uma vez (catalog.c), entao
          // publicar N vezes e seguro para quem esta desenhando; o custo e uma
          // copia do vetor por fileira, que acontece no fio da descoberta e nao
          // no de desenho.
          // So publica em partes com a tela VAZIA (ou parcial). Sobre o cache —
          // ou sobre a home da volta anterior — seria um retrocesso visivel: 16
          // fileiras viram 1. Ver `progressivo` no inicio de build().
          // rowsBuilt so muda JUNTO com a publicacao: sem ela o bloco da tela
          // e outro. Estrutura que mudou no meio NAO interrompe: estas fileiras
          // sao da conta/perfil/addons certos, e o fim da volta as rearruma.
          if (progressive && myGen == layoutGen && sourceIntact(&ctxIni)) {
            nRowsBuilt = nRow;
            memcpy(rowsBuilt, row_i, sizeof(CatRow) * (size_t)nRow);
            nPublished = n;
            publishPartial(&batch, &cap, n, rowsBuilt, nRowsBuilt,
                            lists, &listsInScreen);
          }
          // Bandeira propria: `nRow == 1` nunca acontece aqui porque a fileira
          // "Continuar assistindo" ja ocupou a posicao 0 antes do laco.
          if (!markedFirst) { markedFirst = 1;
                                 milestone("primeira fileira da rede na tela"); }
          }
          roundRelease(rod);
        }
      }   /* fim da rodada */
      // O QUE O LIMITE DEIXOU DE FORA. `cursor` parou onde o teto encheu, entao
      // o resto de `ordem` nunca foi nem considerado. Conta so o que NAO esta
      // desligado: fileira que a pessoa desligou na mao nao e surpresa e nao
      // deve virar convite para aumentar o limite.
      // NAO E A CONTAGEM CRUA DO QUE SOBROU, e a diferenca importa.
      //
      // A primeira versao disto contava tudo que o cursor nao alcancou e a home
      // dizia "mais 240 catalogos disponiveis" — verdadeiro (o Xperience declara
      // 605) e inutil: le como alarme e promete o que aumentar o limite nao
      // entrega, porque o teto do vetor de fileiras e CAT_ROW_MAX. O numero que
      // serve e QUANTAS FILEIRAS A MAIS a pessoa veria levando o limite ao
      // maximo, que e o que ela pode fazer a respeito.
      { int k, leftover = 0, fit = CAT_ROW_MAX - ceiling;
        for (k = cursor; k < nOrder; k++)
          if (!off(&decls[order[k]])) leftover++;
        if (fit < 0) fit = 0;
        catalogsOutside = leftover < fit ? leftover : fit;
        // A CONTAGEM CRUA TAMBEM SERVE, e para outra pergunta. `catalogsOutside`
        // e clamped por `cabem` e vira 0 quando o limite ja esta no maximo —
        // certo para o convite da home, inutil para saber se houve catalogo que
        // o teto impediu de PEDIR. Quem precisa disso e desc_rebuild_rows.
        catalogsNotRequests = leftover; }
      nRowsBatch = nRow;
      memcpy(rowsBatch, row_i, sizeof(CatRow) * (size_t)nRow);
      // UMA LINHA QUE RESPONDE "o que falhou no arranque". As quatro contagens
      // sao as quatro respostas possiveis de um catalogo, e sem separa-las o
      // unico numero disponivel era o total de fileiras — que fica igual quer o
      // addon esteja fora do ar, quer o catalogo esteja vazio.
      printf("[desc] catalogs: %d request(s) in %d round(s), %d answered, "
             "%d without reply, %d empty, %d repeated; %d of %d row(s) "
             "at the limit\n",
             requests, rounds, replied, requests - replied, empty,
             duplicates, nRow, ceiling);
      if (nRow < ceiling)
        printf("[desc] the limit of %d rows wasn't filled: ran out of "
               "catalogs available (%d declared, %d in order)\n",
               ceiling, nDecl, nOrder);
      fflush(stdout);
      if (DOOMED("depois dos catalogos")) goto doomed;
    }
  }

  // Watchlist e colecao entram DEPOIS das recomendacoes, e nao antes.
  // A home usa as PRIMEIRAS posicoes do catalogo nas suas fileiras; com as
  // listas do Trakt na frente (e elas passam de 60 itens cada) as fileiras
  // viravam a watchlist inteira e as recomendacoes nunca apareciam. A
  // biblioteca varre o catalogo todo procurando as marcas, entao para ela
  // tanto faz onde estao.
  //
  // Buscadas no COMECO da volta por threadLists (ver ListsTrakt); aqui so se
  // espera o que ainda nao chegou e se copia para o mesmo lugar de sempre.
  // Sem o fio (pthread_create falhou), busca aqui mesmo, como sempre foi.
  if (lists) {
    while (!listsReady(lists)) SDL_Delay(10);
    if (lists->nWl) {
      ENSURES(lists->nWl);
      if (lists->nWl <= cap - n) {
        memcpy(batch + n, lists->wl, sizeof(CatItem) * (size_t)lists->nWl);
        n += lists->nWl;
      }
    }
    if (lists->nCol) {
      ENSURES(lists->nCol);
      if (lists->nCol <= cap - n) {
        memcpy(batch + n, lists->col, sizeof(CatItem) * (size_t)lists->nCol);
        n += lists->nCol;
      }
    }
    listsFree(lists);
    lists = NULL;
  } else {
    ENSURES(400);
    n += trakt_list("watchlist",  batch + n, cap - n);
    ENSURES(400);
    n += trakt_list("collection", batch + n, cap - n);
  }
  // PLAN TO WATCH DO SIMKL (issue #110), SO QUANDO O "+" SALVA LA. E a mesma
  // marca inList da watchlist do Trakt, entao o painel de Salvos e a aba
  // Salvos da Biblioteca mostram o Plan to Watch sem saber de onde ele veio.
  // Quem so vinculou o Simkl para a aba Listas nao ve o Plan to Watch
  // misturado nos Salvos sem ter pedido — e nao paga os dois GETs.
  //
  // TITULO QUE JA ESTA NO LOTE (na watchlist do Trakt, ou numa fileira) SO
  // GANHA A MARCA, nao entra de novo: dois CatItem com o mesmo imdb poriam o
  // titulo duas vezes na Biblioteca.
  if (settings_saved_no_simkl() && simkl_active()) {
    // DIRETO NO LOTE, e nao num vetor a parte: 300 CatItem sao 4,7 MB, e a
    // Samsung roda com teto de 128 MiB. O lote ja cresce por GARANTE; os
    // repetidos saem na compactacao logo abaixo.
    int k, w, np, new_ones;
    ENSURES(300);
    np = simkl_plantowatch(batch + n, cap - n < 300 ? cap - n : 300);
    for (k = n, w = n; k < n + np; k++) {
      int jj, already = 0;
      for (jj = 0; jj < n; jj++)
        if (!strcmp(batch[jj].imdb, batch[k].imdb)) { batch[jj].inList = 1; already = 1; break; }
      if (already) continue;
      if (w != k) batch[w] = batch[k];
      w++;
    }
    new_ones = w - n;
    n = w;
    if (np) printf("[desc] Simkl plantowatch: %d, %d new in the catalog\n", np, new_ones);
  }
  preserveRowsMissing(&batch, &n, &cap, rowsBatch, &nRowsBatch);
  // Reanexar linhas sem resposta acontece depois das chamadas de rede; aplicar
  // a ordem salva ao conjunto inteiro impede que uma resposta parcial desloque
  // essas linhas para o fim da Home.
  sortBySnapshot(rowsBatch, nRowsBatch);
#undef ENSURES

  if (n || nRowsBatch > 0 ||
      ((cat_order_has_config() || col_has_account()) && cat_n_rows() > 0)) {
    // SO PUBLICA SE MUDOU. A mesma home montada de novo (ciclo de 5 min, sync
    // sem novidade) tem a mesma assinatura que a da tela; republicar seria
    // trocar o vetor, subir a revisao e a home se remontar — foco, rolagem e
    // arte de volta a zero — para mostrar exatamente o que ja mostrava.
    unsigned long before = cat_signature();
    unsigned long after = cat_signature_of(batch, n, rowsBatch, nRowsBatch);
    // O QUE MUDOU DESDE QUE ESTA VOLTA COMECOU, por parte. So a FONTE (dono,
    // perfil, idioma, addons) descarta; ver o bloco da estrutura mais abaixo.
    unsigned stateEnd = home_state_gen();
    HomeContext ctxEnd;
    int changed;
    home_state_context(&ctxEnd);
    changed = home_state_changes(&ctxIni, &ctxEnd);
    if (myGen != layoutGen || (changed & HOME_STATE_CHANGED_SOURCE)) {
      // DESCARTADA SEM PUBLICAR, e por isso RECOMECA. A geracao muda sozinha
      // no arranque (perfil escolhido, catordem/colecoes/addons da conta
      // chegando — tudo entra na assinatura do homeestado), e no log da LG as
      // DUAS montagens da sessao morreram aqui: sem recomecar, ninguem mais
      // montava e a home ficava com o pacote. O pedido de desc_repeat que
      // trocou layoutGen tambem passava por aqui e se perdia
      // (repeatToEnd nunca era lido). A volta nova le o contexto atual; ela
      // so descarta de novo se o contexto mudar DE NOVO, entao nao ha laco.
      //
      // DESDE A 1.4.5 SO A FONTE DESCARTA, e a linha diz qual das duas causas
      // foi: um pedido de remontagem (desc_repeat: credencial, addons, idioma)
      // ou a fonte vista pelo homeestado. Colecoes, ordem e limite chegando no
      // meio nao passam mais por aqui.
      { char txt[96];
        if (myGen != layoutGen)
          printf("[desc] build discarded: rebuild requested midway "
                 "(credential/addons/language); restarting\n");
        else
          printf("[desc] build discarded: %s changed midway; restarting\n",
                 home_state_changes_text(changed & HOME_STATE_CHANGED_SOURCE,
                                           txt, sizeof txt)); }
      fflush(stdout);
      free(batch); repeatToEnd = 0; fetching = 0;
      desc_start();
      return NULL;
    }
    // A tela passa a ter a volta COMPLETA (publicada agora, ou igual a ela).
    partialInScreen = 0;
    // A partir daqui rowsBuilt descreve o bloco da tela nos dois ramos:
    // publicado agora, ou igual (mesma assinatura) ao que ja estava.
    nRowsBuilt = nRowsBatch;
    memcpy(rowsBuilt, rowsBatch, sizeof(CatRow) * (size_t)nRowsBatch);
    if (after != before || cat_of_cache()) {
      cat_set_all(batch, n, rowsBuilt, nRowsBuilt);
      milestone("catalogo da rede publicado");
      printf("[desc] catalog built with %d titles\n", n);
    } else {
      milestone("catalogo da rede igual ao da tela: nao republicado");
      printf("[desc] catalog built with %d titles, same as on screen; kept\n", n);
    }
    cat_cache_replaced();
    if (!(changed & HOME_STATE_CHANGED_STRUCT))
      home_state_save_if_gen(rowsBuilt, nRowsBuilt, stateEnd);

    // A ULTIMA PALAVRA SOBRE AS COLECOES E AQUI. Issue #18, terceira tentativa,
    // e desta vez o problema nao era a REGRA e sim QUANDO ela roda.
    //
    // insideOfCollectionVisibleBase — quem decide que um catalogo pertence a uma
    // colecao e nao merece fileira propria — so existe dentro de
    // desc_rebuild_rows(), e quem chamava essa funcao era so o sync, no
    // instante em que as colecoes da conta chegam. MEDIDO nesta LG: as colecoes
    // chegam por volta de 2 s e os manifestos dos addons so aos 13 s. Uma fonte
    // de colecao da conta vem com addonId e SEM URL, e a URL so sai do
    // manifesto — entao, aos 2 s, nenhuma fonte casa com nada e o engolimento
    // roda no unico momento em que nao pode dar certo. Depois disso ninguem
    // chamava de novo, e os catalogos da colecao ficavam soltos na home para
    // sempre. Por isso o conserto do v1.0.21 (resolver a base antes de comparar)
    // estava certo e nunca disparava, e por isso o relator via o mesmo defeito
    // com Xperience E com Ultra Max: nao e do addon, e da ordem de chegada.
    //
    // Aqui os manifestos JA foram lidos (marco "manifestos lidos" vem antes
    // deste, sempre), entao as bases resolvem. A chamada e em memoria — sem
    // HTTP e sem fio novo, ver a nota da propria funcao — e acontece uma vez
    // por ciclo de descoberta, nao num laco.
    //
    // ANTES de cat_write_cache de proposito: assim o cache guarda as fileiras
    // JA agrupadas e a proxima abertura nasce certa, em vez de repetir a
    // separacao ate a rede responder de novo.
    if (!(changed & HOME_STATE_CHANGED_STRUCT)) {
      if (col_n() > 0) desc_rebuild_rows();
    } else {
      // A ESTRUTURA MUDOU NO MEIO, E O QUE CHEGOU CONTINUA VALENDO.
      //
      // Ate a 1.4.4 isto era "montagem descartada" e uma volta inteira de
      // rede. MEDIDO no log do @rawldon (Tizen 6, 241 colecoes): as colecoes
      // da conta chegaram aos 29,6 s, a montagem ja tinha buscado 16 de 16
      // fileiras aos 48,8 s e jogou tudo fora; a home da conta so apareceu aos
      // 85 s, e o cache dessa segunda volta tambem foi recusado.
      //
      // Os itens nao dependem da estrutura — so a escolha e a arrumacao das
      // fileiras dependem. Entao: publica (acima), rearruma sem rede, e so
      // pede rede se a estrutura nova quiser um catalogo que esta volta nao
      // buscou. Mesmo nesse caso o que chegou fica na tela e no cache.
      char txt[96], which[96];
      printf("[desc] structure changed during the build (%s): what arrived "
             "holds; rebuilding without network\n",
             home_state_changes_text(changed & HOME_STATE_CHANGED_STRUCT,
                                       txt, sizeof txt));
      fflush(stdout);
      desc_rebuild_rows();
      if (structNewAsksNet(rowsBatch, nRowsBatch, which, sizeof which)) {
        printf("[desc] the new structure asks for a catalog that this round didn't "
               "fetched (%s): network cycle after this one\n", which);
        fflush(stdout);
        desc_repeat();
      }
      // Com ciclo de rede pedido (aqui ou pela propria remontagem, quando a
      // colecao engoliu fileiras e sobrou catalogo fora do teto) o snapshot
      // NAO e gravado: ele filtraria a proxima montagem para as chaves de
      // agora, e a que falta nunca seria pedida.
      if (!repeatToEnd) {
        // Snapshot sob a estrutura FINAL, e com a geracao lida AGORA: a de
        // antes da remontagem ja nao e a corrente.
        HomeContext ctxSaved;
        unsigned stateSaved = home_state_gen();
        home_state_context(&ctxSaved);
        if (!(home_state_changes(&ctxIni, &ctxSaved) & HOME_STATE_CHANGED_SOURCE))
          home_state_save_if_gen(rowsBuilt, nRowsBuilt, stateSaved);
      }
    }
    // Grava so o resultado COMPLETO, nao as publicacoes parciais: um cache
    // com tres fileiras faria a proxima abertura nascer pela metade e so
    // completar quando a rede respondesse — exatamente o que o cache existe
    // para evitar.
    //
    // O CACHE SO PERGUNTA PELA FONTE. Ele guarda o bloco da tela como esta —
    // ja rearrumado acima — e cat_read_cache so confere dono, perfil e idioma;
    // estrutura nao e dele. Exigir a geracao inteira do homeestado, como ate a
    // 1.4.4, recusava o cache por qualquer mudanca de estrutura entre o inicio
    // e o fim — no log do @rawldon, 0,9 s depois de a home publicar e
    // registrar as fileiras de colecao (candidato provavel, nao medido) — e o
    // arranque seguinte nascia sem cache.
    // Dono e perfil sao os do INICIO desta volta, e cat_gravar_cache_se_
    // identidade os confere contra os de agora antes e depois de escrever.
    { HomeContext ctxCache;
      home_state_context(&ctxCache);
      if (!(home_state_changes(&ctxIni, &ctxCache) & HOME_STATE_CHANGED_SOURCE))
        cat_write_cache_if_identity(dirArtDesc, ownerIni, ctxIni.profile);
      else
        printf("[desc] cache discarded: account/profile/addons changed during the build\n");
    }
  } else {
    printf("[desc] nothing came from the network; using the package catalog\n");
  }
  fflush(stdout);
  free(batch);
  listsAbandon(lists);   // so sobra se o lote veio vazio antes de usa-las
  fetching = 0;
  // O Continuar assistindo foi montado antes dos catalogos desta rodada. Se
  // um deles trouxe um arco de antologia, agora ja existe arte/metadado local
  // para localizar o progresso da serie principal que antes ficou pendente.
  for (int arc = 0; arc < cat_n(); arc++) {
    const CatItem *it = cat_item(arc);
    if (it && it->imdbSource[0] && it->seasonSource > 0) {
      desc_redo_resume();
      break;
    }
  }
  // Um pedido que chegou COM o ciclo no ar roda agora, com as credenciais que
  // entraram no meio do caminho. Zerar a marca antes de disparar evita que uma
  // falha de pthread_create deixe o pedido preso para sempre.
  if (repeatToEnd) {
    repeatToEnd = 0;
    // PEDIDO JA ATENDIDO: nenhum outro chegou depois de esta volta ler a lista
    // de addons, entao repetir daria o mesmo resultado. Ver genRequested.
    if (genRead == genRequested)
      printf("[desc] rebuild skipped: the new list got into this round\n");
    else
      desc_start();
  }
  return NULL;

doomed:
  // VOLTA CONDENADA: ver CONDENADA no comeco. Nada desta volta foi publicado
  // desde que ela foi condenada (as publicacoes em partes conferem a geracao),
  // e a volta nova le credencial, idioma e lista de addons de agora. O pedido
  // que a condenou e atendido por ela, entao a marca de "repetir no fim" cai.
  printf("[desc] build interrupted (%s): rebuild requested "
         "(credential/addons/language); restarting now\n", whereStopped);
  fflush(stdout);
  listsAbandon(lists);
  free(batch);
  repeatToEnd = 0;
  fetching = 0;
  desc_start();
  return NULL;
#undef DOOMED
#undef LISTS_IF_READY
}

void desc_start(void) {
  if (fetching) { printf("[desc] already building; request ignored\n"); fflush(stdout); return; }
  pthread_mutex_lock(&listLock);
  fetching = 1;
  listReadInBack = 0;
  pthread_mutex_unlock(&listLock);
  layoutGen++;
  if (pthread_create(&thread, NULL, build, NULL) != 0) {
    // NAO FALHAR CALADO. No webOS um pthread_create nunca falhou e o caminho de
    // erro era so uma bandeira; no alvo WASM o fio e um Worker do navegador,
    // que E um recurso limitado e PODE acabar. Quando acaba, a home fica com o
    // catalogo do pacote para sempre e nao ha uma linha no log dizendo por que.
    fetching = 0;
    printf("[desc] pthread_create FAILED: the catalog won't rebuild\n");
    fflush(stdout);
  }
  else pthread_detach(thread);
}

// Remontar depois de uma mudanca de credencial (vincular o Trakt, receber a
// chave do TMDB pela conta). Chamar desc_start() direto NAO resolve: se um
// ciclo estiver no ar ele volta calado, e o pedido se perde justamente no caso
// comum — a pessoa vincula o Trakt enquanto o sync do arranque ainda roda, e as
// fileiras do Trakt so aparecem no proximo arranque. Foi o relato "ativa o
// trakt e nao atualiza".
int desc_catalogs_outside(void) { return catalogsOutside; }

// REMONTA AS FILEIRAS SEM TOCAR NA REDE.
//
// Mudanca de ORDEM (da conta ou daqui), de COLECAO ou do LIMITE nao muda um
// unico item: muda quais fileiras existem e em que sequencia. Ate agora tudo
// isso passava por desc_repeat(), que refaz o ciclo INTEIRO — Trakt, manifestos
// e todos os catalogos de novo. O custo nao era so tempo: como o segundo ciclo
// publica um conjunto de fileiras diferente do primeiro, a home carregava um
// catalogo, trocava por outro e so entao assentava na ordem final. E o que o
// dono descreveu, e o conserto do issue #18 ia deixar isso MAIS visivel, porque
// a partir dele os dois ciclos diferem ainda mais (no primeiro as colecoes ainda
// nao chegaram, entao os catalogos delas viram fileira solta; no segundo, nao).
//
// Aqui a lista de fileiras da ultima montagem e reordenada e filtrada em
// memoria, e republicada por cat_republish_rows. Sem HTTP, sem fio novo.
//
// AS FILEIRAS SINTETIZADAS FICAM ONDE ESTAO. "Continuar assistindo" e "Amigos
// assistindo" nao tem `base` — elas nao sao catalogo de addon e nao participam
// da ordem, senao a uniao as jogaria para o fim como chaves desconhecidas.
void desc_rebuild_rows(void) {
  static CatRow outRow[CAT_ROW_MAX];
  const char *keys[CAT_ROW_MAX];
  int idxCat[CAT_ROW_MAX], order[CAT_ROW_MAX], before[CAT_ROW_MAX];
  int i, k, q, nCat = 0, nOut = 0, ceiling, swallowed = 0;
  if (nRowsBuilt < 1) return;

  // 1. as fixas primeiro, na ordem em que ja estavam.
  for (i = 0; i < nRowsBuilt && nOut < CAT_ROW_MAX; i++)
    if (!rowsBuilt[i].base[0]) outRow[nOut++] = rowsBuilt[i];

  // 2. as de catalogo, filtradas pelas mesmas regras de off().
  for (i = 0; i < nRowsBuilt; i++) {
    const CatRow *f = &rowsBuilt[i];
    if (!f->base[0]) continue;
    if (row_eh_trakt(f->key2) && !row_on_local(f->key2)) continue;
    if ((cat_order_has_config() || col_has_account()) &&
        !cat_order_selected(f->key2) && !row_on_local(f->key2)) continue;
    if (row_hidden(f->key2) ||
        (cat_order_hidden(f->key2, f->key2) && !row_on_local(f->key2))) continue;
    if (insideOfCollectionVisibleBase(f->base, f->kind, f->catId)) { swallowed++; continue; }
    if (nCat < CAT_ROW_MAX) { keys[nCat] = f->key2; idxCat[nCat] = i; nCat++; }
  }
  // SEMPRE, e nao so quando engoliu: a linha existe para o caso em que ela
  // deveria ter engolido e nao engoliu, que e o #18. Com "colecoes=0" o
  // relator nao tem colecao; com "colecoes>0 sem-base>0" as colecoes chegaram
  // mas o manifesto do addon ainda nao, e por isso nenhuma casa; com
  // "sem-base=0 engolidas=0" o casamento falhou por outro motivo e o problema
  // e a comparacao, nao a ordem de chegada.
  printf("[col] catalog rows=%d swallowed=%d (%d in the declaration) | "
         "collections=%d sources-without-base=%d\n", nCat, swallowed,
         swallowedInDecl, col_n(), col_sources_no_base());
  // COM engolidas=0 E colecoes>0, o que falta e ver os DOIS lados da
  // comparacao. A base vai REDIGIDA por net_url_public: a do Xperience leva
  // um JWT dentro do caminho, e este log e lido e colado em relato de defeito.
  // O DESPEJO CEGO NAO RESPONDIA A PERGUNTA e foi trocado.
  //
  // Ele imprimia as 8 primeiras fileiras e as 6 primeiras fontes. Com 137
  // pastas as 6 saem todas da PRIMEIRA pasta, e o relator do #18 mandou
  // exatamente isso: seis fontes de "Streaming/Netflix" ao lado de fileiras do
  // Cinemeta e do Xperience que nao tem relacao com elas. Dois lados que nao se
  // encostam nao dizem qual campo falhou.
  //
  // Agora a pergunta e por fileira: ate onde ela chegou (ver col_diagnostics).
  // O nivel separa as causas que hoje se parecem — addon fora de colecao,
  // `type` trocado, `catId` diferente, e o caso em que o casamento deu certo e
  // quem escondeu a fileira foi o grupo oculto.
  if (!swallowed && !swallowedInDecl && col_n() > 0) {
    int i2;
    for (i2 = 0; i2 < nCat && i2 < 12; i2++) {
      const CatRow *f2 = &rowsBuilt[idxCat[i2]];
      char group2[64];
      int level = col_diagnostics(f2->base, f2->kind, f2->catId,
                                  group2, sizeof group2);
      static const char *because[4] = {
        "nenhuma colecao usa este addon",
        "colecao tem o addon, mas com outro tipo",
        "colecao tem addon e tipo, mas outro id de catalogo",
        "CASOU — nao engoliu porque o grupo esta oculto"
      };
      printf("[col]   %s (%s): level=%d %s%s%s\n",
             f2->catId, f2->kind, level, because[level],
             group2[0] ? " | group=" : "", group2[0] ? group2 : "");
      // NIVEL 3 PRECISA DIZER QUEM ESCONDEU. Sao duas listas independentes com
      // o mesmo efeito na tela: a escolha feita nesta TV (fileiras.txt) e a que
      // veio da conta. Sem separa-las o relator nao sabe onde desfazer, e eu ja
      // gastei uma rodada supondo que fosse a local quando o arquivo nem existia
      // no aparelho.
      if (level == 3) {
        char ch[96];
        col_key_group(group2, ch, sizeof ch);
        printf("[col]     %s hidden by: %s%s\n", ch,
               row_hidden(ch) ? "this TV " : "",
               cat_order_hidden(ch, ch) ? "the account" : "");
      }
    }
  }
  fflush(stdout);

  for (k = 0; k < nCat; k++) order[k] = k;
  if (cat_order_has_order() && nCat > 0) {
    memcpy(before, order, sizeof(int) * (size_t)nCat);
    q = cat_order_merge(keys, nCat, order, CAT_ROW_MAX);
    for (k = 0; k < q; k++) order[k] = before[order[k]];
    nCat = q;
  }
  if (row_has_order() && nCat > 0) {
    const char *c2[CAT_ROW_MAX];
    for (k = 0; k < nCat; k++) c2[k] = rowsBuilt[idxCat[order[k]]].key2;
    memcpy(before, order, sizeof(int) * (size_t)nCat);
    q = row_merge(c2, nCat, order, CAT_ROW_MAX);
    for (k = 0; k < q; k++) order[k] = before[order[k]];
    nCat = q;
  }

  ceiling = row_limit();
  if (ceiling < 1 || ceiling > CAT_ROW_MAX) ceiling = CAT_ROW_MAX;
  for (k = 0; k < nCat && nOut < ceiling && nOut < CAT_ROW_MAX; k++)
    outRow[nOut++] = rowsBuilt[idxCat[order[k]]];

  printf("[desc] rows rebuilt without network: %d of %d%s\n",
         nOut, nRowsBuilt,
         swallowed ? " (some swallowed by a collection)" : "");
  fflush(stdout);
  nRowsBuilt = nOut;
  memcpy(rowsBuilt, outRow, sizeof(CatRow) * (size_t)nOut);
  cat_republish_rows(outRow, nOut);

  // A VAGA QUE A COLECAO LIBEROU TEM DE SER PREENCHIDA, e so a rede tem com que.
  //
  // A segunda metade do #18 e esta: "they still take up the 16-row limit and
  // push other collections". Na montagem o filtro roda ANTES de virar tarefa,
  // entao catalogo dentro de colecao nao gasta vaga nenhuma — conferido em
  // tests/colfileiras.sh. Mas quando as colecoes chegam DEPOIS de a montagem ter
  // acabado (sync lento, ou colecao criada no app web com a TV ligada), o teto
  // ja foi gasto: aqui as fileiras engolidas saem e a home fica com MENOS
  // fileiras que o limite, com os catalogos que o teto tinha cortado perdidos
  // para sempre — eles nunca foram baixados, nao ha o que reordenar.
  //
  // Por isso a republicacao vem primeiro (a tela melhora na hora, sem esperar a
  // rede) e o ciclo so e pedido quando as duas condicoes valem: alguma fileira
  // saiu por colecao E havia catalogo que o teto impediu de pedir. Nao ha laco:
  // o ciclo novo ja monta com as colecoes carregadas, entao a proxima passagem
  // por aqui nao engole mais nada. Zerar a contagem torna isso explicito em vez
  // de depender do valor que a montagem seguinte vai escrever.
  if (swallowed && catalogsNotRequests > 0) {
    printf("[desc] %d row(s) left for being inside a collection and %d "
           "catalog(s) were left beyond the cap: asking for a cycle to fill them\n",
           swallowed, catalogsNotRequests);
    fflush(stdout);
    catalogsNotRequests = 0;
    desc_repeat();
  }
}

void desc_repeat(void) {
  layoutGen++;
  genRequested++;
  if (!fetching) { desc_start(); return; }
  repeatToEnd = 1;
  printf("[desc] rebuild requested; the round in progress stops at the next safe point and restarts\n");
  fflush(stdout);
}

// Ver discovery.h e listReadInBack. So a LISTA mudou: a volta que ainda nao
// a leu vai ler a nova, e o Trakt que ela ja buscou continua valendo.
void desc_repeat_addons(void) {
  int served;
  pthread_mutex_lock(&listLock);
  served = fetching && !listReadInBack;
  if (served) { genRequested++; repeatToEnd = 1; }
  pthread_mutex_unlock(&listLock);
  if (!served) { desc_repeat(); return; }
  printf("[desc] new addons: the round in progress hasn't read the list yet; served by it\n");
  fflush(stdout);
}

// Logout: solta a cache de manifestos (e da conta que saiu) e zera o estado da
// descoberta para a proxima sessao comecar limpa. A cache de manifestos e a
// unica alocacao persistente entre ciclos que pertence a este modulo.
void desc_forget(void) {
  maniCacheClear();
  pthread_mutex_lock(&discCatsLock);
  nDiscCats = 0;
  capDiscCats = 0;
  free(discCats);
  discCats = NULL;
  pthread_mutex_unlock(&discCatsLock);
  cw_service_reset();
}

// --- episodios sob demanda ---------------------------------------------------

// CACHE LRU DO /meta DAS SERIES.
//
// UMA resposta do Cinemeta traz TODAS as temporadas: o `videos` vem inteiro e o
// filtro por temporada acontece aqui embaixo, de graca. Mesmo assim cada troca
// de temporada rebaixava o corpo todo — numa serie longa sao centenas de
// kilobytes de JSON por pilula apertada, e era isso que o dono sentia como
// "demora para atualizar quando troca de temporada".
//
// Guardar apenas a ultima serie fazia voltar ao titulo anterior repetir a
// transferencia inteira. Quatro respostas cobrem a navegacao normal de ida e
// volta sem deixar o uso de memoria crescer sem limite.
#define META_CACHE_N 4
static struct { char id[40]; char *body_text; unsigned use; } metaCache[META_CACHE_N];   // "series/tt..."
static unsigned metaClock;
static pthread_mutex_t metaLock = PTHREAD_MUTEX_INITIALIZER;

static char *metaCacheGet(const char *id) {
  char *r = NULL;
  pthread_mutex_lock(&metaLock);
  for (int i = 0; i < META_CACHE_N; i++)
    if (metaCache[i].body_text && !strcmp(metaCache[i].id, id)) {
      metaCache[i].use = ++metaClock;
      r = strdup(metaCache[i].body_text); /* o fio trabalha em copia estavel */
      break;
    }
  pthread_mutex_unlock(&metaLock);
  return r;
}

static void metaCacheStore(const char *id, const char *body_text) {
  int slot = 0;
  char *copy = strdup(body_text);
  if (!copy) return;
  pthread_mutex_lock(&metaLock);
  for (int i = 0; i < META_CACHE_N; i++) {
    if (metaCache[i].body_text && !strcmp(metaCache[i].id, id)) { slot = i; break; }
    if (!metaCache[i].body_text || metaCache[i].use < metaCache[slot].use) slot = i;
  }
  free(metaCache[slot].body_text);
  metaCache[slot].body_text = copy;
  metaCache[slot].use = ++metaClock;
  snprintf(metaCache[slot].id, sizeof metaCache[slot].id, "%s", id);
  pthread_mutex_unlock(&metaLock);
}

// Publica a parte critica antes de qualquer enriquecimento opcional. Assim a
// fileira de episodios aparece depois da primeira resposta, sem esperar pelas
// duas viagens ao TMDB usadas para foto e personagem do elenco.
// A resposta localizada de /tv/<id>/season/<n> traz nome, sinopse e nota de
// cada episodio. O Cinemeta fornece a lista rapidamente, mas seus textos sao
// em ingles. Complementar a lista pelo par temporada/episodio evita alterar
// outro episodio quando a ordem das duas fontes diverge. As opcoes `texto` e
// `notas` permitem usar a regra separadamente; o ajuste "Episódios" pede
// ambas. Funcao pura para tests/cateps.c; devolve quantos episodios mudaram.
int desc_tmdb_enrich_season(const char *json, CatEp *eps, int n,
                                   int season, int text, int ratings) {
  const char *p;
  int made_ones = 0, i;
  if (!json || !eps || n < 1) return 0;
  p = js_array(json, NULL, "episodes");
  while (p) {
    const char *f = js_end(p);
    int num = (int)js_num(p, f, "episode_number", -1);
    if (num >= 0) {
      for (i = 0; i < n; i++)
        if (eps[i].season == season && eps[i].episode2 == num) {
          int changed = 0;
          if (text) {
            char name_str[sizeof eps[i].name_str] = "";
            char synopsis[sizeof eps[i].synopsis] = "";
            char still[128] = "";
            js_text_root_em(p, f, "name", name_str, sizeof name_str);
            js_text_root_em(p, f, "overview", synopsis, sizeof synopsis);
            js_text_root_em(p, f, "still_path", still, sizeof still);
            if (name_str[0] && strcmp(eps[i].name_str, name_str)) {
              snprintf(eps[i].name_str, sizeof eps[i].name_str, "%s", name_str);
              changed = 1;
            }
            if (synopsis[0] && strcmp(eps[i].synopsis, synopsis)) {
              snprintf(eps[i].synopsis, sizeof eps[i].synopsis, "%s", synopsis);
              changed = 1;
            }
            if (still[0] == '/') {
              char thumb[sizeof eps[i].thumb];
              snprintf(thumb, sizeof thumb, "https://image.tmdb.org/t/p/w780%s", still);
              if (strcmp(eps[i].thumb, thumb)) {
                snprintf(eps[i].thumb, sizeof eps[i].thumb, "%s", thumb);
                changed = 1;
              }
            }
          }
          if (ratings) {
            double v = js_num(p, f, "vote_average", 0.0);
            if (v > 0.0) {
              int rating = (int)(v * 10.0 + 0.5);
              if (eps[i].rating != rating) { eps[i].rating = rating; changed = 1; }
            }
          }
          made_ones += changed;
          break;
        }
    }
    p = js_next(f);
  }
  return made_ones;
}

// O /meta do addon de metadados da conta pode trazer videos[] no idioma do
// perfil. A lista base ainda e a do Cinemeta (cobertura de temporadas); o
// addon so troca os textos dos pares que conhece. Nao substituir por vazio.
int desc_addon_enrich_episodes(const char *json, CatEp *eps, int n) {
  const char *p;
  int made_ones = 0;
  if (!json || !eps || n < 1) return 0;
  p = js_array(json, NULL, "videos");
  while (p) {
    const char *f = js_end(p);
    int season = (int)js_num(p, f, "season", -1);
    int episode2 = (int)js_num(p, f, "episode", -1);
    if (season > 0 && episode2 > 0)
      for (int i = 0; i < n; i++)
        if (eps[i].season == season && eps[i].episode2 == episode2) {
          char name_str[sizeof eps[i].name_str] = "";
          char synopsis[sizeof eps[i].synopsis] = "";
          int changed = 0;
          js_text_root_em(p, f, "name", name_str, sizeof name_str);
          if (!js_text_root_em(p, f, "overview", synopsis, sizeof synopsis))
            js_text_root_em(p, f, "description", synopsis, sizeof synopsis);
          if (name_str[0] && strcmp(eps[i].name_str, name_str)) {
            snprintf(eps[i].name_str, sizeof eps[i].name_str, "%s", name_str);
            changed = 1;
          }
          if (synopsis[0] && strcmp(eps[i].synopsis, synopsis)) {
            snprintf(eps[i].synopsis, sizeof eps[i].synopsis, "%s", synopsis);
            changed = 1;
          }
          made_ones += changed;
          break;
        }
    p = js_next(f);
  }
  return made_ones;
}

static int desc_addon_fetch_episodes(const char *series2, CatEp *eps, int n) {
  int addon = addonMetaPreferred(), made_ones = 0;
  char url[900], id[64] = "";
  char *body_text;
  const char *meta, *obj, *end_pos;
  if (addon < 0 || !series2 || !series2[0] || !eps || n < 1) return 0;
  if (snprintf(url, sizeof url, "%s/meta/series/%s.json",
               addons_base(addon), series2) >= (int)sizeof url) return 0;
  body_text = net_download(url, 5);
  if (!body_text) return 0;
  meta = strstr(body_text, "\"meta\"");
  obj = meta ? strchr(meta, '{') : NULL;
  end_pos = obj ? js_end(obj) : NULL;
  if (obj && end_pos) {
    js_text_root_em(obj, end_pos, "id", id, sizeof id);
    if (!id[0] || !strcmp(id, series2))
      made_ones = desc_addon_enrich_episodes(obj, eps, n);
  }
  free(body_text);
  return made_ones;
}

static void desc_name_episode_current(CatItem *item, const CatEp *eps, int n,
                                    const char *nameBefore) {
  if (!item || !eps || item->season < 1 || item->episode2 < 1) return;
  for (int i = 0; i < n; i++)
    if (eps[i].season == item->season &&
        eps[i].episode2 == item->episode2 && eps[i].name_str[0] &&
        strcmp(eps[i].name_str, nameBefore ? nameBefore : "")) {
      snprintf(item->nameEpisode, sizeof item->nameEpisode, "%s", eps[i].name_str);
      break;
    }
}

// Busca a temporada aberta antes das demais, sem repetir pedidos. A lista
// completa fica em memoria no chamador para que cada publicacao preserve as
// traducoes ja recebidas das temporadas anteriores.
static int desc_tmdb_fetch_seasons(CatEp *eps, int n, long tmdbId,
                                      const char *key2, int seasonIsOpen,
                                      int onlyIsOpen) {
  int made_ones = 0, i, j;
  for (i = 0; i < n; i++) {
    int s = eps[i].season, alreadyWas = 0;
    if ((s == seasonIsOpen) != onlyIsOpen) continue;
    for (j = 0; j < i; j++)
      if (eps[j].season == s) { alreadyWas = 1; break; }
    if (alreadyWas) continue;
    { char url[400];
      char *body_text;
      snprintf(url, sizeof url, "%s/tv/%ld/season/%d?api_key=%s&language=%s",
               TMDB, tmdbId, s, key2, desc_tmdb_lang());
      body_text = net_download(url, 15);
      if (body_text) {
        made_ones += desc_tmdb_enrich_season(body_text, eps, n, s, 1, 1);
        free(body_text);
      } }
  }
  return made_ones;
}

// Em que kind(s) perguntar o /meta do Cinemeta, na ordem. Filme e serie sao
// certos: um pedido so. Qualquer outro ("anime" dos catalogos do AIOMetadata,
// vazio de fonte que nao disse) e incerto: serie primeiro — anime e quase
// sempre serie, e so a resposta de serie tem como PROVAR o tipo (temporadas);
// a de filme e aceita sem prova, e foi assim que um anime virou "My Way Home".
int desc_meta_kinds(const char *kind, const char *out2[2]) {
  if (kind && !strcmp(kind, "series")) { out2[0] = "series"; return 1; }
  if (kind && !strcmp(kind, "movie"))  { out2[0] = "movie";  return 1; }
  out2[0] = "series";
  out2[1] = "movie";
  return 2;
}

// Chave do cache de /meta: tipo + id, nunca so o id.
void desc_meta_key(char *dst, size_t n, const char *kind, const char *id) {
  snprintf(dst, n, "%s/%s", kind ? kind : "", id ? id : "");
}

// A resposta do /meta tem ao menos um video com temporada > 0?
int desc_meta_has_seasons(const char *body_text) {
  const char *v = body_text ? js_array(body_text, NULL, "videos") : NULL;
  while (v) {
    const char *f = js_end(v);
    if ((int)js_num(v, f, "season", -1) > 0) return 1;
    v = js_next(f);
  }
  return 0;
}

static int publishEpisodes(const char *body_text, int targetItem, const char *title_text,
                             int seasonSource) {
// Em par com CAT_EP_MAX (catalog.c): um titulo que caiba no store nao pode
// truncar no parse, e um que nao caiba trunca aqui em vez de zerar os outros.
#define VIDEOS_MAX 1200
  CatEp *eps = malloc(sizeof(CatEp) * VIDEOS_MAX);
  int n = 0;
  if (!eps) return 0;
  const char *p = js_array(body_text, NULL, "videos");
  while (p && n < VIDEOS_MAX) {
    const char *f = js_end(p);
    int t = (int)js_num(p, f, "season", -1);
    if (t > 0 && (!seasonSource || t == seasonSource)) {
      CatEp *e = &eps[n];
      char d[24] = "";
      memset(e, 0, sizeof *e);
      e->season = seasonSource ? 1 : t;
      e->episode2 = (int)js_num(p, f, "episode", 0);
      js_text(p, f, "name", e->name_str, sizeof e->name_str);
      js_text(p, f, "overview", e->synopsis, sizeof e->synopsis);
      js_text(p, f, "thumbnail", e->thumb, sizeof e->thumb);
      js_text(p, f, "released", d, sizeof d);
      desc_data_long(d, e->data, sizeof e->data);
      n++;
    }
    p = js_next(f);
  }
  for (int i = 1; i < n; i++) {
    CatEp k = eps[i];
    int j;
    for (j = i - 1; j >= 0 &&
         (eps[j].season > k.season ||
          (eps[j].season == k.season && eps[j].episode2 > k.episode2)); j--)
      eps[j + 1] = eps[j];
    eps[j + 1] = k;
  }
  if (n) cat_set_episodes(targetItem, eps, n);
  free(eps);
  milestone("episodios na tela");
  printf("[desc] %s: %d episodes published before the extras\n", title_text, n);
  fflush(stdout);
  return n;
}

// Para IDs proprios de add-on (tmdb:, tvdb:, kitsu:...), a ficha de episodios
// deve vir de quem declara /meta/series. Cinemeta so aceita IDs IMDb. Validar
// o ID da resposta evita usar a ficha de outro titulo se um add-on reaproveitar
// a mesma rota ou responder com um fallback generico.
static char *metaSeriesOfAddons(const char *id) {
  int preferred = addonMetaPreferred();
  for (int step = -1; step < addons_n(); step++) {
    int i = step < 0 ? preferred : step;
    char url[ADD_URL_MAX + 96], replyId[64] = "";
    char *body_text;
    const char *meta, *obj, *end_pos;
    if (i < 0 || (step >= 0 && i == preferred) || !addons_has_meta(i) ||
        containsNoBox(addons_base(i), "cinemeta.strem.io")) continue;
    if (snprintf(url, sizeof url, "%s/meta/series/%s.json",
                 addons_base(i), id) >= (int)sizeof url) continue;
    body_text = net_download(url, 8);
    if (!body_text) continue;
    meta = strstr(body_text, "\"meta\"");
    obj = meta ? strchr(meta, '{') : NULL;
    end_pos = obj ? js_end(obj) : NULL;
    if (obj && end_pos) js_text_root_em(obj, end_pos, "id", replyId, sizeof replyId);
    if (obj && replyId[0] && !strcmp(replyId, id) &&
        desc_meta_has_seasons(body_text)) return body_text;
    free(body_text);
  }
  return NULL;
}

static void *fetchEps(void *u) {
  int targetItem = epItem;
  const CatItem *orig = cat_item(targetItem);
  CatItem base;
  const CatItem *it;
  char url[600], *body_text = NULL;
  char series2[64];
  char idArc[64] = "";
  int arc = series_alias_monster_card_season(orig);
  int bodyOfArc = 0;
  (void)u;
  if (!orig || !cat_id_source(orig)[0]) { threadEpLive = 0; return NULL; }
  // CANAL NAO PASSA AQUI. O Cinemeta so conhece filme/serie por id do IMDb
  // ("tt..."); id de canal e "cs:channel:<hash>". "ehMovie = tipo != series"
  // tratava canal como filme, pedia /meta/movie/<id> com um id que o
  // Cinemeta nunca teve, E o corte no primeiro ':' (abaixo, ao montar
  // `serie`) reduzia TODO canal a "cs" — a mesma chave de cache para todos,
  // entao o primeiro canal aberto "vazava" elenco/genero/nota para os
  // seguintes. Medido: nenhum canal tem tipo "movie" nem "series" (#37).
  if (ehChannel(orig->kind)) { threadEpLive = 0; return NULL; }
  // FILME TAMBEM PASSA AQUI. O /meta/movie traz elenco, direcao, generos e
  // nota — antes so os titulos enriquecidos no catalogo tinham elenco, e a
  // pagina do filme abria sem a fileira. O que e so de serie (episodios,
  // temporadas) e pulado abaixo.
  //
  // Cinemeta so conhece IDs IMDb. IDs proprios dos addons seguem para a rota
  // /meta/series deles; o prefixo ate ':' nao e um titulo nem chave de cache.
  // TIPO INCERTO ("anime" de catalogo do AIOMetadata, ou qualquer outro que
  // nao seja filme nem serie) NAO VIRA FILME POR PADRAO: pergunta como serie
  // e, sem temporada nenhuma, como filme. O que o /meta responder decide, e
  // o tipo resolvido e gravado no item (a pagina, os extras e o TMDB leem
  // dele). Ver desc_meta_kinds.
  const char *kinds[2];
  int nKinds = desc_meta_kinds(orig->kind, kinds), ti, ehMovie = 1;
  base = *orig;
  it = &base;
  if (arc) prog_content_id(idArc, sizeof idArc, orig->imdb, NULL, NULL);
  { const char *dp;
    snprintf(series2, sizeof series2, "%s", cat_id_source(it));
    dp = !strncmp(series2, "tt", 2) ? strchr(series2, ':') : NULL;
    if (dp) *(char *)dp = 0; }

  // A ficha do proprio arco traz seus episodios como temporada 1. Consultar
  // primeiro esse ID impede misturar as thumbs da serie mae na pagina.
  if (arc && idArc[0]) {
    body_text = metaSeriesOfAddons(idArc);
    if (body_text) { bodyOfArc = 1; ehMovie = 0; nKinds = 1; }
  }
  for (ti = 0; !body_text && !strncmp(series2, "tt", 2) && ti < nKinds; ti++) {
    char key2[40];
    int last = ti == nKinds - 1;
    // A CHAVE DO CACHE LEVA O TIPO. Era so o id, e /meta/movie/tt13293588 e
    // /meta/series/tt13293588 sao titulos DIFERENTES no Cinemeta: aberto uma
    // vez como filme, o corpo errado ficava no cache e a abertura seguinte,
    // ja como serie, lia "meta do cache" com 0 episodios (log 2043).
    desc_meta_key(key2, sizeof key2, kinds[ti], series2);
    snprintf(url, sizeof url, "%s/meta/%s/%s.json", CINEMETA, kinds[ti], series2);
    free(body_text);
    body_text = metaCacheGet(key2);
    milestone(body_text ? "episodios: meta do cache" : "episodios: baixando meta");
    if (!body_text) {
      body_text = net_download(url, 25);
      if (!body_text) { if (last) break; continue; }
      metaCacheStore(key2, body_text);
    }
    ehMovie = strcmp(kinds[ti], "series") != 0;
    if (last || desc_meta_has_seasons(body_text)) break;
  }
  if (strcmp(base.kind, "movie") &&
      (!body_text || !desc_meta_has_seasons(body_text))) {
    free(body_text);
    body_text = metaSeriesOfAddons(series2);
    if (body_text) { ehMovie = 0; nKinds = 1; }
  }
  if (!body_text) { threadEpLive = 0; return NULL; }
  if (!base.imdbSource[0]) {
    const char *m = strstr(body_text, "\"meta\"");
    const char *obj = m ? strchr(m, '{') : NULL;
    const char *end_pos = obj ? js_end(obj) : NULL;
    char imdbReal[sizeof base.imdbSource] = "";
    if (obj && end_pos &&
        js_text_root_em(obj, end_pos, "imdb_id", imdbReal, sizeof imdbReal) &&
        imdbReal[0] == 't' && imdbReal[1] == 't')
      snprintf(base.imdbSource, sizeof base.imdbSource, "%s", imdbReal);
  }
  if (nKinds > 1) {
    const char *resolved = ehMovie ? "movie" : "series";
    printf("[desc] %s: catalog type '%s' resolved as '%s' by /meta\n",
           it->title_text, orig->kind, resolved);
    snprintf(base.kind, sizeof base.kind, "%s", resolved);
    // Id do TMDB so vale com o tipo certo (/movie/94664 e /tv/94664 sao
    // obras diferentes); o /find abaixo o resolve de novo pelo tipo novo.
    base.tmdb = 0;
  }
  if (!ehMovie) {
    publishEpisodes(body_text, targetItem, it->title_text,
                      arc && !bodyOfArc ? arc : 0);
    // Temporada e data de cada episodio para a reserva do still: quando o
    // TMDB divide a serie em outras temporadas (One Piece), e por elas que o
    // still do TMDB e achado (art_fallback.h).
    if (!bodyOfArc) art_fallback_episodes(series2, body_text);
  }
  // O MAPA DE EPISODIOS VISTOS NAO E PEDIDO AQUI, e essa linha existe para dizer
  // por que: extras.c JA baixa /shows/<id>/progress/watched ao abrir o titulo,
  // e agora alimenta vistoep de la. Uma versao deste arquivo chegou a pedir de
  // novo — duas requisicoes identicas por titulo, para a segunda sobrescrever a
  // primeira com o mesmo dado.
  // A MESMA resposta traz elenco, direcao e a lista de temporadas. Buscar de
  // novo para cada uma seria tres viagens ao mesmo lugar.
  {
    CatItem edit = *it;
    if (arc && edit.season == arc) edit.season = 1;
    const char *c = js_array(body_text, NULL, "cast");
    int k = 0;
    while (c && k < CAT_CAST_MAX) {
      size_t n2 = 0;
      const char *p2 = c;
      if (*p2 != '"') break;
      p2++;
      while (*p2 && *p2 != '"' && n2 + 1 < sizeof edit.cast[k].name_str)
        edit.cast[k].name_str[n2++] = *p2++;
      edit.cast[k].name_str[n2] = 0;
      desc_undo_entities(edit.cast[k].name_str);   // "Ed O&apos;Neill"
      edit.cast[k].role[0] = 0;   // o Cinemeta nao diz o personagem
      edit.cast[k].photo[0] = 0;
      k++;
      p2++;
      while (*p2 == ' ') p2++;
      c = (*p2 == ',') ? p2 + 1 : NULL;
      while (c && *c == ' ') c++;
    }
    edit.nCast = k;
    { const char *dr = js_array(body_text, NULL, "director");
      if (dr && *dr == '"') {
        size_t n2 = 0;
        dr++;
        while (*dr && *dr != '"' && n2 + 1 < sizeof edit.direction)
          edit.direction[n2++] = *dr++;
        edit.direction[n2] = 0;
        desc_undo_entities(edit.direction);
      } }
    // GENEROS, NOTA E PAIS. Vinham so do CATALOGO, e o catalogo do Cinemeta nao
    // traz nenhum dos tres: a linha de meta ficava com o TIPO ("Programa de TV")
    // no lugar dos generos, sem selo do IMDb e sem pais. O /meta traz os tres, e
    // esta funcao ja tem a resposta na mao — deixar de ler era desperdicio de uma
    // viagem que ja foi paga.
    { const char *g = js_array(body_text, NULL, "genres");
      char list[160]; size_t n3 = 0;
      list[0] = 0;
      while (g && *g == '"' && n3 + 1 < sizeof list) {
        const char *p2 = g + 1;
        if (n3) { // separador do web: espaco, ponto medio, espaco
          if (n3 + 4 >= sizeof list) break;
          list[n3++] = ' '; list[n3++] = '\xc2'; list[n3++] = '\xb7'; list[n3++] = ' ';
        }
        while (*p2 && *p2 != '"' && n3 + 1 < sizeof list) list[n3++] = *p2++;
        list[n3] = 0;
        if (*p2 == '"') p2++;
        while (*p2 == ' ') p2++;
        g = (*p2 == ',') ? p2 + 1 : NULL;
        while (g && *g == ' ') g++;
      }
      if (list[0]) snprintf(edit.genre_name, sizeof edit.genre_name, "%s", list); }
    { double rating = js_num(body_text, NULL, "imdbRating", 0.0);
      // O campo vem como "8.1" (string ou numero); guardamos por 10 para caber
      // em int sem perder a casa decimal, como o resto do catalogo ja faz.
      if (rating > 0.0) {
        int n10 = (int)(rating * 10.0 + 0.5);
        if (n10 > 99) n10 /= 10;      // ja veio multiplicado
        edit.rating = n10;
      } }
    js_text(body_text, NULL, "country", edit.country, sizeof edit.country);
    // RELEASE DATE for the title page's "Full release date" (Roro, 07/12).
    // The hero only had TMDB's date, which exists when the TMDB enrichment
    // and its Details toggle are on; Cinemeta's /meta always has `released`.
    // Root of the meta object: the episodes in videos[] have their own.
    { const char *m = strstr(body_text, "\"meta\"");
      const char *obj = m ? strchr(m, '{') : NULL;
      const char *endO = obj ? js_end(obj) : NULL;
      char rel[40] = "";
      if (obj && endO) js_text_root_em(obj, endO, "released", rel, sizeof rel);
      pthread_mutex_lock(&lancLock);
      snprintf(lancImdb, sizeof lancImdb, "%.23s", edit.imdb);
      { char *dp = strchr(lancImdb, ':'); if (dp) *dp = 0; }
      snprintf(lancData, sizeof lancData, "%.10s", rel);
      pthread_mutex_unlock(&lancLock); }
    // Temporadas presentes, sem repetir e em ordem.
    { const char *v = js_array(body_text, NULL, "videos");
      edit.nSeasons = 0;
      while (v) {
        const char *fv = js_end(v);
        int t2 = (int)js_num(v, fv, "season", -1);
        if (t2 > 0) {
          int j, found = 0;
          for (j = 0; j < edit.nSeasons; j++)
            if (edit.seasons[j] == t2) { found = 1; break; }
          if (!found && edit.nSeasons < CAT_TEMP_MAX) edit.seasons[edit.nSeasons++] = t2;
        }
        v = js_next(fv);
      }
      { int i2, j2, tmp;
        for (i2 = 0; i2 < edit.nSeasons; i2++)
          for (j2 = i2 + 1; j2 < edit.nSeasons; j2++)
            if (edit.seasons[j2] < edit.seasons[i2]) {
              tmp = edit.seasons[i2];
              edit.seasons[i2] = edit.seasons[j2];
              edit.seasons[j2] = tmp;
            } } }
    if (arc) {
      edit.nSeasons = 1;
      edit.seasons[0] = 1;
    }
    // Publica texto, generos e temporadas antes do enriquecimento de imagens.
    cat_update_item(targetItem, &edit);
    milestone("detalhe: meta basico na tela");
    // Cinemeta fornece a lista base. Primeiro tenta os textos do addon de
    // metadados deste perfil (sem precisar de chave TMDB); depois complementa
    // a temporada aberta com o TMDB. As outras temporadas esperam a ficha da
    // serie, para nao atrasar seu titulo e sua arte.
    CatEp *epsLocalized = NULL;
    int nEpsLocalized = 0, tmdbIdResolved = 0;
    long tmdbIdSeries = 0;
    char nameBefore[sizeof edit.nameEpisode] = "";
    const char *keyEps = desc_key_tmdb();
    if (!ehMovie) {
      nEpsLocalized = cat_n_episodes(targetItem);
      if (nEpsLocalized > 0)
        epsLocalized = malloc(sizeof(CatEp) * (size_t)nEpsLocalized);
      if (epsLocalized) {
        for (int i2 = 0; i2 < nEpsLocalized; i2++) {
          const CatEp *e0 = cat_episode(targetItem, i2);
          if (e0) epsLocalized[i2] = *e0;
          else memset(&epsLocalized[i2], 0, sizeof epsLocalized[i2]);
          if (epsLocalized[i2].season == edit.season &&
              epsLocalized[i2].episode2 == edit.episode2)
            snprintf(nameBefore, sizeof nameBefore, "%s", epsLocalized[i2].name_str);
        }
        int changed = desc_addon_fetch_episodes(arc ? idArc : series2, epsLocalized,
                                                  nEpsLocalized);
        if (changed) {
          cat_set_episodes(targetItem, epsLocalized, nEpsLocalized);
          desc_name_episode_current(&edit, epsLocalized, nEpsLocalized,
                                   nameBefore);
          printf("[desc] %s: addon added %d episodes\n",
                 edit.title_text, changed);
          fflush(stdout);
        }
      }
    }
    if (epsLocalized && settings_tmdb_eps() && keyEps[0]) {
      // A temporada exibida e a da serie do arco. So ela pode fornecer
      // nomes e imagens de episodios para esta ficha.
      long tmdbId = arc && cat_id_lizzie(orig->imdb) ? 299939 :
                    arc || !edit.imdbSource[0] ? edit.tmdb : 0;
      const char *idTmdb = arc ? idArc : series2;
      if (tmdbId <= 0 && !strncmp(idTmdb, "tt", 2)) {
        char urlFind[400];
        char *respFind;
        snprintf(urlFind, sizeof urlFind,
                 "%s/find/%s?api_key=%s&external_source=imdb_id",
                 TMDB, idTmdb, keyEps);
        respFind = net_download(urlFind, 20);
        if (respFind) {
          const char *p3 = js_array(respFind, NULL, "tv_results");
          if (p3) tmdbId = (long)js_num(p3, js_end(p3), "id", 0.0);
          free(respFind);
        }
      }
      if (tmdbId > 0) {
        tmdbIdSeries = tmdbId;
        if (arc || !edit.imdbSource[0]) edit.tmdb = tmdbId;
        tmdbIdResolved = 1;
        int changed = desc_tmdb_fetch_seasons(
            epsLocalized, nEpsLocalized, tmdbId, keyEps,
            arc ? 1 : epTemp, 1);
        if (changed) {
          cat_set_episodes(targetItem, epsLocalized, nEpsLocalized);
          desc_name_episode_current(&edit, epsLocalized, nEpsLocalized,
                                   nameBefore);
        }
      }
    }
    { char idBase[24];
      const char *dp;
      snprintf(idBase, sizeof idBase, "%s", arc ? idArc : cat_id_source(it));
      dp = strchr(idBase, ':');
      if (dp) *(char *)dp = 0;
      if (!arc || !strncmp(idBase, "tt", 2))
        photosOfCast(&edit, idBase, !strcmp(it->kind, "series")); }
    cat_update_item(targetItem, &edit);
    printf("[desc] %s: %d actors, dir='%s', %d seasons\n",
           edit.title_text, edit.nCast, edit.direction, edit.nSeasons);
    fflush(stdout);
    if (epsLocalized && tmdbIdResolved) {
      int changed = desc_tmdb_fetch_seasons(
          epsLocalized, nEpsLocalized, tmdbIdSeries, keyEps,
          arc ? 1 : epTemp, 0);
      if (changed) {
        cat_set_episodes(targetItem, epsLocalized, nEpsLocalized);
        desc_name_episode_current(&edit, epsLocalized, nEpsLocalized,
                                 nameBefore);
        cat_update_item(targetItem, &edit);
        printf("[desc] %s: TMDB added %d more episodes\n",
               edit.title_text, changed);
        fflush(stdout);
      }
    }
    free(epsLocalized);
  }

  free(body_text);
  threadEpLive = 0;
  return NULL;
}

// Pedido AINDA NAO ATENDIDO, quando um chega com um fio em voo. Antes isto era
// `if (threadEpLive) return;` — o pedido era largado no chao, e trocar de
// temporada enquanto a anterior carregava deixava a lista na temporada ERRADA
// para sempre, sem nova tentativa. Guardar o ultimo (nao enfileirar todos) e o
// certo: o dono quer a temporada onde ele PAROU, nao as que ele atravessou.
static int pendItem = -1, pendTemp;

// --- VER TUDO ----------------------------------------------------------------
//
// Uma lista SEPARADA do catalogo da home, de proposito: a home guarda 12 por
// fileira e e ela que a biblioteca e a busca varrem. Despejar 200 itens de um
// catalogo ali dentro mudaria o que essas duas telas veem por causa de uma
// navegacao que o dono pode fechar no segundo seguinte.
#define VT_STEP 100        // `skipStep` padrao do web quando o addon nao diz

static CatItem  vtItems[VT_MAX];
static int      vtN;
static char     vtBase[ADD_URL_MAX], vtKind[8], vtCat[96], vtGenre[96];
static int      vtPage, vtEnd, vtThreadLive, vtError;
static unsigned vtGen;
// Fonte nao-addon aberta por desc_see_all_source (issue #44): vtProvider 1 e
// TMDB, 2 e Trakt; vtSource e uma copia zerada da ColSource para o memcmp de
// "mesma fonte" ser seguro (a struct tem preenchimento).
static ColSource vtSource;
static int      vtProvider;
static pthread_mutex_t vtLock = PTHREAD_MUTEX_INITIALIZER;

// Um item de resultado do TMDB (results[], items[], cast[], crew[],
// parts[]) vira CatItem. O id fica "tmdb:<n>" — nao e imdb, e quem abre
// resolve pelo desc_request_title_tmdb (vertudo checa o prefixo). O tipo vem
// do media_type do item quando ele existe (combined_credits mistura filme e
// serie); sem ele vale o tipo padrao da fonte.
static int ofMetaTmdb(const char *p, const char *f, const char *kindDefault,
                      CatItem *d) {
  char v[512];
  memset(d, 0, sizeof *d);
  long id = (long)js_num(p, f, "id", 0.0);
  if (id <= 0) return 0;
  if (!js_text(p, f, "title", d->title_text, sizeof d->title_text) &&
      !js_text(p, f, "name", d->title_text, sizeof d->title_text)) return 0;
  if (!js_text(p, f, "poster_path", v, sizeof v) || v[0] != '/') return 0;
  snprintf(d->poster, sizeof d->poster, "https://image.tmdb.org/t/p/w342%s", v);
  if (js_text(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    // w1280 e nao original: ver a conta do mesmo trecho em ofMeta — 33 MB
    // decodificados por arte no nucleo fraco da TV.
    snprintf(d->backdrop, sizeof d->backdrop, "https://image.tmdb.org/t/p/w1280%s", v);
  else snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (js_text(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
             "https://image.tmdb.org/t/p/w1280%s", v);
  { char mt[12] = "";
    js_text(p, f, "media_type", mt, sizeof mt);
    snprintf(d->kind, sizeof d->kind, "%s",
             !strcmp(mt, "tv") ? "series" : mt[0] ? "movie" : kindDefault); }
  snprintf(d->imdb, sizeof d->imdb, "tmdb:%ld", id);
  d->tmdb = id;
  { char dt[16] = "";
    if (!js_text(p, f, "release_date", dt, sizeof dt))
      js_text(p, f, "first_air_date", dt, sizeof dt);
    snprintf(d->meta, sizeof d->meta, "%.4s", dt); }
  snprintf(d->genre_name, sizeof d->genre_name, "%s", i18n(labelKindSing(d->kind)));
  d->rating = (int)(js_num(p, f, "vote_average", 0.0) * 10.0 + 0.5);
  js_text(p, f, "overview", d->synopsis, sizeof d->synopsis);
  series_alias_apply(d);
  return 1;
}

// Entrada de lista do Trakt ({type, movie:{...}} / {type, show:{...}}). So
// entra o que tem ids.imdb — sem ele nao ha como resolver o titulo em nenhum
// catalogo. O poster NAO vem na resposta da lista (o web le entity.images,
// que so chega com extended=full; mesmo assim nem toda lista os traz) — quem
// preenche e o trakt_decorate_batch depois do parse da pagina.
static int ofMetaTrakt(const char *p, const char *f, const char *media,
                       CatItem *d) {
  char raw[1400], ids[400], v[64];
  const char *e, *fe;
  int series2;
  memset(d, 0, sizeof *d);
  // O objeto do titulo fica sob "movie" ou "show"; a midia da fonte diz qual,
  // mas aceita os dois porque listas mistas existem. js_raw devolve o
  // objeto cru, com as chaves — o parse acontece sobre essa copia.
  series2 = !strcasecmp(media, "TV");
  if (!js_raw(p, f, series2 ? "show" : "movie", raw, sizeof raw)) {
    series2 = !series2;
    if (!js_raw(p, f, series2 ? "show" : "movie", raw, sizeof raw))
      return 0;
  }
  e = raw; fe = raw + strlen(raw);
  if (!js_raw(e, fe, "ids", ids, sizeof ids) ||
      !js_text(ids, ids + strlen(ids), "imdb", v, sizeof v) || !v[0])
      return 0;
  snprintf(d->imdb, sizeof d->imdb, "%s", v);
  if (!js_text(e, fe, "title", d->title_text, sizeof d->title_text) &&
      !js_text(e, fe, "name", d->title_text, sizeof d->title_text)) return 0;
  { long year = (long)js_num(e, fe, "year", 0.0);
    if (year) snprintf(d->meta, sizeof d->meta, "%ld", year); }
  snprintf(d->kind, sizeof d->kind, "%s", series2 ? "series" : "movie");
  snprintf(d->genre_name, sizeof d->genre_name, "%s", i18n(labelKindSing(d->kind)));
  return 1;
}

// Traduz o objeto "filters" do editor do site para parametros do /discover
// do TMDB — mesma lista de chaves que applyTmdbDiscoverFilters do web.
static void tmdbFilters(char *q, size_t n, const char *filters, int isTv) {
  const char *end_pos = filters ? filters + strlen(filters) : NULL;
  static const struct { const char *js, *url; int soTv; } M[] = {
    {"withGenres","with_genres",0}, {"withoutGenres","without_genres",0},
    {"voteAverageGte","vote_average.gte",0}, {"voteAverageLte","vote_average.lte",0},
    {"voteCountGte","vote_count.gte",0},
    {"withOriginalLanguage","with_original_language",0},
    {"withOriginCountry","with_origin_country",0},
    {"withKeywords","with_keywords",0}, {"withoutKeywords","without_keywords",0},
    {"withCompanies","with_companies",0}, {"withoutCompanies","without_companies",0},
    {"withNetworks","with_networks",1},
    {"withRuntimeGte","with_runtime.gte",0}, {"withRuntimeLte","with_runtime.lte",0},
  };
  char v[128];
  size_t u;
  if (!filters || *filters != '{') return;
  for (u = 0; u < sizeof M / sizeof *M; u++) {
    if (M[u].soTv && !isTv) continue;
    if (js_text(filters, end_pos, M[u].js, v, sizeof v) && v[0])
      snprintf(q + strlen(q), n - strlen(q), "&%s=%s", M[u].url, v);
  }
  if (js_text(filters, end_pos, "releaseDateGte", v, sizeof v) && v[0])
    snprintf(q + strlen(q), n - strlen(q), "&%s.gte=%s",
             isTv ? "first_air_date" : "release_date", v);
  if (js_text(filters, end_pos, "releaseDateLte", v, sizeof v) && v[0])
    snprintf(q + strlen(q), n - strlen(q), "&%s.lte=%s",
             isTv ? "first_air_date" : "release_date", v);
  { long year = (long)js_num(filters, end_pos, "year", 0.0);
    if (year > 0)
      snprintf(q + strlen(q), n - strlen(q), "&%s=%ld",
               isTv ? "first_air_date_year" : "year", year); }
  if (js_text(filters, end_pos, "withWatchProviders", v, sizeof v) && v[0]) {
    char reg[8] = "";
    js_text(filters, end_pos, "watchRegion", reg, sizeof reg);
    snprintf(q + strlen(q), n - strlen(q), "&watch_region=%s&with_watch_providers=%s",
             reg[0] ? reg : "US", v);
  }
}

// Monta a URL da pagina `pagina` da fonte TMDB. Espelha fetchTmdbSourceItems
// do web: COLLECTION, LIST, PERSON/DIRECTOR e discover. Devolve o nome do
// array de itens na resposta via `vetor` ("results", "items", "cast", "crew"
// ou "parts") e 0 quando falta a chave da API.
static const char *tmdbBuildUrl(const ColSource *f, int page,
                                 char *url, size_t n) {
  int isTv = !strcasecmp(f->media, "TV") || !strcasecmp(f->tmdbKind, "NETWORK");
  const char *mt = isTv ? "tv" : "movie";
  const char *key2 = desc_key_tmdb();
  if (!key2[0]) return NULL;
  if (!strcasecmp(f->tmdbKind, "COLLECTION") && f->tmdbId > 0) {
    snprintf(url, n, "%s/collection/%ld?api_key=%s&language=%s",
             TMDB, f->tmdbId, key2, desc_tmdb_lang());
    return "parts";
  }
  if (!strcasecmp(f->tmdbKind, "LIST") && f->tmdbId > 0) {
    snprintf(url, n, "%s/list/%ld?api_key=%s&language=%s&page=%d",
             TMDB, f->tmdbId, key2, desc_tmdb_lang(), page);
    return "items";
  }
  if ((!strcasecmp(f->tmdbKind, "PERSON") || !strcasecmp(f->tmdbKind, "DIRECTOR"))
      && f->tmdbId > 0) {
    snprintf(url, n, "%s/person/%ld/combined_credits?api_key=%s&language=%s",
             TMDB, f->tmdbId, key2, desc_tmdb_lang());
    return !strcasecmp(f->tmdbKind, "DIRECTOR") ? "crew" : "cast";
  }
  { char q[1400] = "";
    snprintf(q, sizeof q, "&sort_by=%s",
             f->sort[0] ? f->sort
                           : isTv ? "first_air_date.desc" : "popularity.desc");
    tmdbFilters(q, sizeof q, f->filters, isTv);
    if (!strcasecmp(f->tmdbKind, "COMPANY") && f->tmdbId > 0)
      snprintf(q + strlen(q), sizeof q - strlen(q), "&with_companies=%ld", f->tmdbId);
    else if (!strcasecmp(f->tmdbKind, "NETWORK") && f->tmdbId > 0) {
      // Rede: igual ao web — so o que ja saiu, e com_status exclui pilotos
      // cancelados e producoes sem data.
      char today[12] = "";
      { time_t t = time(NULL); struct tm tmv;
        if (localtime_r(&t, &tmv))
          snprintf(today, sizeof today, "%04d-%02d-%02d",
                   tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday); }
      snprintf(q + strlen(q), sizeof q - strlen(q),
               "&with_networks=%ld&first_air_date.lte=%s&with_status=0|3|4",
               f->tmdbId, today[0] ? today : "9999-12-31");
    } else if (f->tmdbId > 0)
      snprintf(q + strlen(q), sizeof q - strlen(q), "&%s=%ld",
               isTv ? "with_networks" : "with_companies", f->tmdbId);
    snprintf(url, n, "%s/discover/%s?api_key=%s&language=%s&page=%d%s",
             TMDB, mt, key2, desc_tmdb_lang(), page, q);
    return "results";
  }
}

static void *threadSeeAll(void *u) {
  (void)u;
  for (;;) {
  char url[ADD_REQUEST_URL_MAX], base[ADD_URL_MAX], type[8], id[96], genre[96], encoded[290], *body_text;
  int raw=0, skip, cap, prov;unsigned generation;
  ColSource source2;
  pthread_mutex_lock(&vtLock);
  skip=vtPage;generation=vtGen;prov=vtProvider;
  memset(&source2,0,sizeof source2);source2=vtSource;
  snprintf(base,sizeof base,"%s",vtBase);snprintf(type,sizeof type,"%s",vtKind);
  snprintf(id,sizeof id,"%s",vtCat);snprintf(genre,sizeof genre,"%s",vtGenre);
  pthread_mutex_unlock(&vtLock);

  // FONTE NAO-ADDON (issue #44): pasta de colecao do site cujo conteudo vem
  // do TMDB ou do Trakt, nao de um catalogo de addon. vtPage aqui e o
  // NUMERO da pagina (comeca em 1), nao o skip de itens.
  if (prov) {
    CatItem batch[48]; int nl=0, noMore=0, ok=0;
    body_text=NULL;
    if (prov==1) {
      const char *vec=tmdbBuildUrl(&source2,skip,url,sizeof url);
      if (vec) body_text=net_download(url,12);
      if (body_text) {
        const char *default_=!strcasecmp(source2.media,"TV")?"series":"movie";
        const char *p=js_array(body_text,NULL,vec);
        for(;p&&nl<48;p=js_next(js_end(p))) {
          const char *f=js_end(p);raw++;
          // DIRECTOR: a resposta e crew[] inteira e so entra quem tem
          // job=Director — o web filtra igual.
          if (!strcasecmp(source2.tmdbKind,"DIRECTOR")) {
            char job[48]="";
            js_text(p,f,"job",job,sizeof job);
            if (strcasecmp(job,"director")) continue;
          }
          if (ofMetaTmdb(p,f,default_,&batch[nl])) nl++;
        }
        if (!strcasecmp(source2.tmdbKind,"COLLECTION")||
            !strcasecmp(source2.tmdbKind,"PERSON")||
            !strcasecmp(source2.tmdbKind,"DIRECTOR")) noMore=1;
        else {
          long tp=(long)js_num(body_text,NULL,"total_pages",0);
          long pg=(long)js_num(body_text,NULL,"page",skip);
          if (!tp||pg>=tp||!nl) noMore=1;
        }
        ok=1;
      }
    } else {
      // Lista publica do Trakt: so precisa do client id do aplicativo, nao
      // do token da pessoa (o web faz igual — buildTraktHeaders).
      const char *cli=cloud_trakt_client();
      if (cli[0]) {
        char key2[160];
        const char *cab[]={"trakt-api-version: 2",NULL,NULL};
        snprintf(key2,sizeof key2,"trakt-api-key: %s",cli);
        cab[1]=key2;
        snprintf(url,sizeof url,
          "https://api.trakt.tv/lists/%ld/items/%s?page=%d&limit=40&sort_by=%s&sort_how=%s",
          source2.traktList,!strcasecmp(source2.media,"TV")?"show":"movie",
          skip,source2.sort[0]?source2.sort:"rank",
          source2.order[0]?source2.order:"asc");
        body_text=net_download_with(url,12,cab);
        if (body_text) {
          const char *p=*body_text=='['?js_root_array(body_text):NULL;
          for(;p&&nl<48;p=js_next(js_end(p))) {
            const char *f=js_end(p);raw++;
            if (ofMetaTrakt(p,f,source2.media,&batch[nl])) nl++;
          }
          // net_download nao devolve cabecalhos; menos que a pagina cheia e o
          // fim da lista (o web le X-Pagination-Page-Count, mesmo efeito).
          if (raw<40) noMore=1;
          ok=1;
        }
      }
    }
    free(body_text);
    // Itens do Trakt chegam sem poster: o lote inteiro ganha arte pelo
    // Cinemeta de uma vez, como a fileira "Continuar assistindo" ja faz.
    if (prov==2&&nl) trakt_decorate_batch(batch,nl);
    pthread_mutex_lock(&vtLock);
    if(generation!=vtGen){pthread_mutex_unlock(&vtLock);continue;}
    { int added=0;
      for(int i=0;i<nl&&vtN<VT_MAX;i++){
        int dup=0;
        for(int j=0;j<vtN;j++)
          if(batch[i].imdb[0]&&!strcmp(vtItems[j].imdb,batch[i].imdb)
             &&!strcmp(vtItems[j].kind,batch[i].kind)){dup=1;break;}
        if(!dup){vtItems[vtN++]=batch[i];added++;}
      }
      vtError=!ok;
      if(ok){if(noMore||!added||vtN>=VT_MAX)vtEnd=1;else vtPage=skip+1;}
      vtThreadLive=0; }
    pthread_mutex_unlock(&vtLock);
    return NULL;
  }

  // TRAKT HOME ROW ("See all" of a bn_trakt_ row): the whole list in one go,
  // newest first, straight from trakt.c. There is no second page to ask for.
  if (!strcmp(base, TRAKT_BASE)) {
    int nl = 0, resp = 0;
    CatItem *batch = malloc(sizeof(CatItem) * 200);
    if (batch && !skip) nl = trakt_row(id, type, batch, 200, &resp);
    pthread_mutex_lock(&vtLock);
    if (generation != vtGen) { pthread_mutex_unlock(&vtLock); free(batch); continue; }
    for (int i = 0; i < nl && vtN < VT_MAX; i++) vtItems[vtN++] = batch[i];
    vtError = batch && !skip && !resp;
    vtEnd = 1;
    vtThreadLive = 0;
    pthread_mutex_unlock(&vtLock);
    free(batch);
    return NULL;
  }

  int z=0;
  for(const unsigned char *c=(const unsigned char *)genre;*c&&z<(int)sizeof encoded-4;c++) {
    if((*c>='a'&&*c<='z')||(*c>='A'&&*c<='Z')||(*c>='0'&&*c<='9')||*c=='-'||*c=='_')encoded[z++]=*c;
    else {snprintf(encoded+z,4,"%%%02X",*c);z+=3;}
  }encoded[z]=0;
  char resource[512], xp[160];
  // A catalog with a required filter (Cinemeta "New": genre=<year>) keeps it
  // in "See all" when the person did not pick a genre.
  extraPadOf(base, type, id, xp, sizeof xp);
  if(genre[0])snprintf(resource,sizeof resource,"/catalog/%s/%s/genre=%s&skip=%d.json",type,id,encoded,skip);
  else if(xp[0]&&skip)snprintf(resource,sizeof resource,"/catalog/%s/%s/%s&skip=%d.json",type,id,xp,skip);
  else if(xp[0])snprintf(resource,sizeof resource,"/catalog/%s/%s/%s.json",type,id,xp);
  else if(skip)snprintf(resource,sizeof resource,"/catalog/%s/%s/skip=%d.json",type,id,skip);
  else snprintf(resource,sizeof resource,"/catalog/%s/%s.json",type,id);
  int built = 0;
  for (int a = 0; a < addons_n(); a++)
    if (!strcmp(addons_base(a), base)) {
      built = addons_build_url(a, resource, url, sizeof url);
      break;
    }
  if (!built) built = snprintf(url, sizeof url, "%s%s", base, resource) < (int)sizeof url;
  if (!built) { pthread_mutex_lock(&vtLock); vtError=1; vtThreadLive=0; pthread_mutex_unlock(&vtLock); return NULL; }
  body_text=net_download(url,10);
  cap=strstr(id,"top100")?100:strstr(id,"top250")?250:VT_MAX;
  pthread_mutex_lock(&vtLock);
  if(generation!=vtGen){pthread_mutex_unlock(&vtLock);free(body_text);continue;}
  pthread_mutex_unlock(&vtLock);
  const char *first=body_text?js_array(body_text,NULL,"metas"):NULL;
  int valid=body_text&&strstr(body_text,"\"metas\"");
  int added=0;
  for(const char *p=first;p;p=js_next(js_end(p))) {
    const char *f=js_end(p);raw++;
    CatItem it;
    if (ofMeta(p, f, type, &it)) {
      pthread_mutex_lock(&vtLock);
      int duplicate=0;
      for(int i=0;i<vtN;i++)if(it.imdb[0]&&!strcmp(vtItems[i].imdb,it.imdb)&&!strcmp(vtItems[i].kind,it.kind)){duplicate=1;break;}
      if(generation==vtGen&&vtN<cap&&!duplicate){vtItems[vtN++]=it;added++;}
      pthread_mutex_unlock(&vtLock);
    }
  }
  free(body_text);
  pthread_mutex_lock(&vtLock);
  if(generation!=vtGen){pthread_mutex_unlock(&vtLock);continue;}
  vtError=!valid;
  // Skip usa quantidade recebida, não 100 presumidos. Muitos addons entregam
  // 20/50 por página. Repetição sem novos ids também termina a paginação.
  if(valid){vtPage+=raw;if(!raw||!added||vtN>=cap)vtEnd=1;}
  vtThreadLive=0;
  pthread_mutex_unlock(&vtLock);
  return NULL;
  }
}

static void vtFire(void) {
  pthread_t t;
  pthread_attr_t at;
  pthread_mutex_lock(&vtLock);
  if (vtThreadLive || vtEnd || (!vtBase[0] && !vtProvider)) {pthread_mutex_unlock(&vtLock);return;}
  vtThreadLive = 1;
  vtError=0;
  // threadSeeAll empilha buffers grandes; no macOS o stack padrao do pthread
  // estoura (collections.sh: Bus error em ___chkstk_darwin).
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 2u * 1024u * 1024u);
  if (pthread_create(&t, &at, threadSeeAll, NULL) != 0) vtThreadLive = 0;
  else pthread_detach(t);
  pthread_attr_destroy(&at);
  pthread_mutex_unlock(&vtLock);
}

void desc_see_all_open(const char *base, const char *kind, const char *catId) {
  desc_see_all_filter(base,kind,catId,"");
}
void desc_see_all_filter(const char *base, const char *kind, const char *catId,const char *genre) {
  if (!base || !kind || !catId) return;
  pthread_mutex_lock(&vtLock);
  // Mesmo catalogo que ja esta aberto: mantem o que ja foi lido em vez de
  // recomecar do zero (o dono pode ter voltado e entrado de novo).
  if (!vtProvider && !strcmp(vtBase, base) && !strcmp(vtKind, kind) && !strcmp(vtCat, catId)
      && !strcmp(vtGenre,genre?genre:"") && vtN > 0) {
    pthread_mutex_unlock(&vtLock);
    return;
  }
  snprintf(vtBase, sizeof vtBase, "%s", base);
  snprintf(vtKind, sizeof vtKind, "%s", kind);
  snprintf(vtCat,  sizeof vtCat,  "%s", catId);
  snprintf(vtGenre,sizeof vtGenre,"%s",genre?genre:"");
  vtProvider=0;
  vtN = 0; vtPage = 0; vtEnd = 0;vtError=0;vtGen++;
  pthread_mutex_unlock(&vtLock);
  vtFire();
}

// Abre uma fonte nao-addon de pasta de colecao (issue #44): "tmdb" ou
// "trakt". Mesmo protocolo do catalogo de addon — geracao nova, memoria
// guardada entre aberturas da mesma fonte — so muda quem responde.
void desc_see_all_source(const ColSource *s) {
  ColSource copy;
  if (!s || !s->prov[0]) return;
  memset(&copy, 0, sizeof copy); copy = *s;
  pthread_mutex_lock(&vtLock);
  if (vtProvider && !memcmp(&vtSource, &copy, sizeof copy) && vtN > 0) {
    pthread_mutex_unlock(&vtLock); return;
  }
  vtSource = copy;
  vtProvider = !strcmp(s->prov, "trakt") ? 2 : 1;
  vtBase[0] = 0;
  vtN = 0; vtPage = 1; vtEnd = 0; vtError = 0; vtGen++;
  pthread_mutex_unlock(&vtLock);
  vtFire();
}

void desc_see_all_more(void) { vtFire(); }
int  desc_see_all_n(void) { pthread_mutex_lock(&vtLock);int n=vtN;pthread_mutex_unlock(&vtLock);return n; }
int  desc_see_all_loading(void) { pthread_mutex_lock(&vtLock);int n=vtThreadLive;pthread_mutex_unlock(&vtLock);return n; }
int  desc_see_all_end(void) { pthread_mutex_lock(&vtLock);int n=vtEnd;pthread_mutex_unlock(&vtLock);return n; }
int  desc_see_all_error(void) { pthread_mutex_lock(&vtLock);int n=vtError;pthread_mutex_unlock(&vtLock);return n; }
void desc_see_all_close(void) { /* guarda o que leu; ver desc_see_all_open */ }

int desc_see_all_item(int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&vtLock);
  if (dst && i >= 0 && i < vtN) { memcpy(dst, &vtItems[i], sizeof *dst); ok = 1; }
  pthread_mutex_unlock(&vtLock);
  return ok;
}

void desc_episodes(int indexItem, int season) {
  if (threadEpLive) { pendItem = indexItem; pendTemp = season; return; }
  // A lista agora e UNICA e cobre todas as temporadas, entao ter qualquer
  // episodio deste titulo ja basta — trocar de aba nao pede nada.
  (void)season;
  if (cat_n_episodes(indexItem) > 0) return;
  epItem = indexItem; epTemp = season;
  threadEpLive = 1;
  if (pthread_create(&threadEp, NULL, fetchEps, NULL) != 0) threadEpLive = 0;
  else pthread_detach(threadEp);
}

int desc_episodes_loading(int indexItem) {
  return (threadEpLive && epItem == indexItem) || pendItem == indexItem;
}

// Chamada por quadro por quem desenha, para o pedido guardado sair assim que o
// fio anterior desocupar.
void desc_episodes_pending(void) {
  int i, t;
  if (threadEpLive || pendItem < 0) return;
  i = pendItem; t = pendTemp;
  pendItem = -1;
  desc_episodes(i, t);
}

// --- TITULO SOB DEMANDA -------------------------------------------------------
//
// Abrir um credito da filmografia de um ator, ou um item de "Mais como este",
// exige meta de um titulo que o catalogo do dono NAO tem. Antes esses itens
// ficavam apagados e nao abriam, o que deixava a filmografia decorativa.
//
// O meta vem do Cinemeta, a mesma fonte do resto do catalogo, e o item entra no
// FIM do vetor (cat_append). O tipo nao e conhecido de antemao — o TMDB
// diz "movie"/"tv" no credito, mas o relacionado do Trakt nao —, entao tenta-se
// filme e, se nao houver, serie. Duas chamadas no pior caso, uma no comum.
static char underId[24];
static long underTmdb;          // quando > 0, o id do IMDb ainda precisa ser resolvido
static char underKind[8];
static int  underIndex = -1;   // resultado, consumido por desc_title_ready
static int  underThreadLive;
static pthread_t underThread;

static void *fetchTitle(void *arg) {
  char url[200], id[24], *body_text;
  int found = -1, step;
  (void)arg;
  snprintf(id, sizeof id, "%s", underId);

  // O credito de um ator chega com o id do TMDB, nao com o do IMDb — o
  // combined_credits nao traz imdb_id. `external_ids` faz a traducao, e e uma
  // chamada so, feita apenas quando o dono abre o credito.
  if (underTmdb > 0) {
    const char *key2 = desc_key_tmdb_fallback();   // opening a filmography credit
    id[0] = 0;
    if (key2 && key2[0]) {
      snprintf(url, sizeof url, "%s/%s/%ld/external_ids?api_key=%s", TMDB,
               strcmp(underKind, "tv") ? "movie" : "tv", underTmdb, key2);
      body_text = net_download(url, 15);
      if (body_text) { js_text(body_text, NULL, "imdb_id", id, sizeof id); free(body_text); }
    }
    if (!id[0] || id[0] != 't') {
      printf("[desc] on demand tmdb %ld -> no imdb\n", underTmdb); fflush(stdout);
      underIndex = -1; underThreadLive = 0; return NULL;
    }
    // Ja temos? Entao e so abrir.
    { int j = cat_index_by_imdb(id);
      if (j >= 0) { underIndex = j; underThreadLive = 0; return NULL; } }
  }

  for (step = 0; step < 2 && found < 0; step++) {
    // O TMDB ja informou se o credito e TV. Perguntar filme primeiro pode
    // trazer uma obra diferente com o mesmo numero no catalogo de filmes.
    const char *kind = underTmdb > 0 && !strcmp(underKind, "tv") ?
                       (step ? "movie" : "series") :
                       (step ? "series" : "movie");
    snprintf(url, sizeof url, "%s/meta/%s/%s.json", CINEMETA, kind, id);
    body_text = net_download(url, 20);
    if (!body_text) continue;
    { const char *m = strstr(body_text, "\"meta\"");
      CatItem it;
      if (m && ofMeta(m, NULL, kind, &it)) {
        if (it.imdb[0] && strcmp(it.imdb, id)) { free(body_text); continue; }
        // O id do proprio pedido manda: o Cinemeta as vezes devolve o campo
        // vazio, e sem ele o titulo entraria no catalogo sem chave e nao
        // poderia ser reaberto nem casar com progresso.
        if (!it.imdb[0]) snprintf(it.imdb, sizeof it.imdb, "%s", id);
        found = cat_append(&it);
      } }
    free(body_text);
  }
  printf("[desc] on demand %s -> index %d\n", id, found); fflush(stdout);
  underIndex = found;
  underThreadLive = 0;
  return NULL;
}

void desc_request_title_tmdb(long tmdbId, const char *kind) {
  if (tmdbId <= 0 || underThreadLive) return;
  underTmdb = tmdbId;
  snprintf(underKind, sizeof underKind, "%s", kind ? kind : "movie");
  underId[0] = 0;
  underIndex = -1;
  underThreadLive = 1;
  if (pthread_create(&underThread, NULL, fetchTitle, NULL) != 0) underThreadLive = 0;
  else pthread_detach(underThread);
}

void desc_request_title(const char *imdb) {
  char id[24];
  const char *dp;
  if (!imdb || imdb[0] != 't' || underThreadLive) return;
  // Corta o sufixo de episodio, se vier: o meta e do TITULO.
  dp = strchr(imdb, ':');
  if (dp) { size_t k = (size_t)(dp - imdb);
            if (k >= sizeof id) k = sizeof id - 1;
            memcpy(id, imdb, k); id[k] = 0; }
  else snprintf(id, sizeof id, "%s", imdb);
  if (cat_index_by_imdb(id) >= 0) return;   // ja temos
  snprintf(underId, sizeof underId, "%s", id);
  underTmdb = 0;
  underIndex = -1;
  underThreadLive = 1;
  if (pthread_create(&underThread, NULL, fetchTitle, NULL) != 0) underThreadLive = 0;
  else pthread_detach(underThread);
}

int desc_title_ready(void) { int v = underIndex; underIndex = -1; return v; }
int desc_title_fetching(void) { return underThreadLive; }

// Idioma dos textos do TMDB. Antes era so o idioma da interface; agora a
// conta pode escolher outro em Ajustes -> Integracoes (tmdb_language), e
// "Da interface" continua sendo o padrao — ver settings_tmdb_lang().
const char *desc_tmdb_lang(void) { return settings_tmdb_lang(); }
