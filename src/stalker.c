#include "stalker.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "perfis.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>

#define ST_ARQ_FMT     "stalker-p%d.txt"
#define ST_MAX_CANAL   1200
#define ST_PAGINA_MAX  64      // page cap; large portals stop earlier
#define ST_PRAZO_S     15
// Token renewal floor. The 401 is the real signal and it is what rules; this
// only covers the case where the portal accepts the old token for the LIST and
// refuses it for create_link — seen on portals that separate the two validations.
// Renewing before touching costs one request and keeps the zap from dying on the spot.
#define ST_TOKEN_VALIDO_S (55 * 60)

typedef struct { char id[80], cmd[192]; } StCmd;

static char portal[256];      // already-normalized base, no trailing slash
static char mac[32];
static char deviceId[80];
static char serial[64];
static char token[128];
static char caminho[64];      // endpoint que respondeu ("/server/load.php"...)
static time_t tokenEm;
static int   perfilLido = -1;
static int   lido;

static StCmd tabela[ST_MAX_CANAL];
static int   nTabela;

// ONE lock for the session (token/path) and another for the cmd table. There are
// two because the owners are different: the guide thread writes the table while
// the playback thread may be renewing the token. A single lock would make
// create_link wait for the end of a 1200-channel listing.
static pthread_mutex_t travaSessao = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t travaTabela = PTHREAD_MUTEX_INITIALIZER;

// ---------------------------------------------------------------- utilidades

// Percent-encode what goes in a query. The portal's `cmd` has spaces and ":" and
// "/" — without this create_link receives a command cut at the first space and
// returns another channel's link, or none.
static void urlenc(const char *s, char *dst, unsigned tam) {
  static const char *HEX = "0123456789ABCDEF";
  unsigned k = 0;
  if (!tam) return;
  for (; s && *s && k + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[k++] = (char)c;
    } else {
      dst[k++] = '%'; dst[k++] = HEX[c >> 4]; dst[k++] = HEX[c & 15];
    }
  }
  dst[k] = 0;
}

// Strips scheme, trailing slash and any path the person pasted along
// ("http://portal.tv:8080/c/" and "portal.tv:8080" must become the same thing).
static void normalizarPortal(const char *entrada, char *dst, unsigned tam) {
  const char *p = entrada ? entrada : "";
  const char *barra;
  char host[256];
  unsigned n;
  if (!strncmp(p, "http://", 7)) p += 7;
  else if (!strncmp(p, "https://", 8)) p += 8;
  barra = strchr(p, '/');
  n = barra ? (unsigned)(barra - p) : (unsigned)strlen(p);
  if (n >= sizeof host) n = sizeof host - 1;
  memcpy(host, p, n); host[n] = 0;
  while (n > 0 && (host[n - 1] == '/' || host[n - 1] == ' ')) host[--n] = 0;
  // The scheme comes back as http: a Stalker portal with TLS is rare, and when one exists
  // the host usually comes with an explicit port 443 — in which case whoever configured it
  // typed https and the normalization above removed it. Preferring http here is what
  // works on real portals; a broken https would show up as "no
  // response", which is the same diagnosis as a wrong portal.
  snprintf(dst, tam, "http://%s", host);
}

// ----------------------------------------------------------------- cadastro

static const char *arquivo(void) {
  static char nome[64];
  snprintf(nome, sizeof nome, ST_ARQ_FMT, perfis_ativo());
  return nome;
}

static void limparSessao(void) {
  token[0] = 0; caminho[0] = 0; tokenEm = 0;
}

// Body of the read, WITHOUT locking: the caller already holds travaSessao. It exists
// separately because the setters need to read-and-write in a single critical section.
static void carregarTravado(void) {
  int p = perfis_ativo();
  char *b, *linha, *fim;
  if (lido && p == perfilLido) return;
  perfilLido = p; lido = 1;
  portal[0] = mac[0] = deviceId[0] = serial[0] = 0;
  limparSessao();
  pthread_mutex_lock(&travaTabela); nTabela = 0; pthread_mutex_unlock(&travaTabela);
  b = dados_ler(arquivo());
  if (!b) return;
  for (linha = b; *linha; linha = fim) {
    char *sep;
    fim = strchr(linha, '\n');
    if (fim) *fim++ = 0; else fim = linha + strlen(linha);
    if (linha[0] == '#' || !linha[0]) continue;
    sep = strchr(linha, '\t');
    if (!sep) continue;
    *sep++ = 0;
    if (!strcmp(linha, "portal")) snprintf(portal, sizeof portal, "%s", sep);
    else if (!strcmp(linha, "mac")) snprintf(mac, sizeof mac, "%s", sep);
    else if (!strcmp(linha, "device")) snprintf(deviceId, sizeof deviceId, "%s", sep);
    else if (!strcmp(linha, "serial")) snprintf(serial, sizeof serial, "%s", sep);
  }
  free(b);
}

// THE RECORD IS READ BY TWO THREADS: the guide's (which lists channels) and the
// draw thread's (which shows the masked portal in Settings). Without the lock, a
// profile switch would zero `portal` in the middle of a `chamar` that just copied it.
void stalker_carregar(void) {
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  pthread_mutex_unlock(&travaSessao);
}

static void gravar(void) {
  char txt[720];
  // THE COMMENT GOES IN THE FILE, as in listas.c: whoever finds it first
  // will be someone debugging another person's TV — and needs to know right away that
  // it is not configuration, it is a credential.
  snprintf(txt, sizeof txt,
           "# CREDENCIAL. O MAC autentica a assinatura de quem configurou este\n"
           "# portal, como uma senha. Nao versionar, nao empacotar, nao colar\n"
           "# em issue nem em log.\n"
           "portal\t%s\nmac\t%s\ndevice\t%s\nserial\t%s\n",
           portal, mac, deviceId, serial);
  dados_gravar(arquivo(), txt);
}

// TWO FIELDS, TWO SETTERS, and not one `definir` with everything. The Settings screen
// edits one at a time, and a single setter would force it to read the current MAC to
// rewrite it when changing only the address — that is, to hand the credential back
// in clear text to the draw layer just to be able to write it back.
void stalker_definir_portal(const char *p) {
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  normalizarPortal(p, portal, sizeof portal);
  limparSessao();
  gravar();
  pthread_mutex_unlock(&travaSessao);
  pthread_mutex_lock(&travaTabela); nTabela = 0; pthread_mutex_unlock(&travaTabela);
}

void stalker_definir_mac(const char *m) {
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  snprintf(mac, sizeof mac, "%s", m ? m : "");
  limparSessao();
  gravar();
  pthread_mutex_unlock(&travaSessao);
  pthread_mutex_lock(&travaTabela); nTabela = 0; pthread_mutex_unlock(&travaTabela);
}

void stalker_definir_aparelho(const char *d, const char *ser) {
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  snprintf(deviceId, sizeof deviceId, "%s", d ? d : "");
  snprintf(serial, sizeof serial, "%s", ser ? ser : "");
  limparSessao();
  gravar();
  pthread_mutex_unlock(&travaSessao);
}

void stalker_esquecer(void) {
  pthread_mutex_lock(&travaSessao);
  dados_apagar(arquivo());
  portal[0] = mac[0] = deviceId[0] = serial[0] = 0;
  limparSessao();
  lido = 1; perfilLido = perfis_ativo();
  pthread_mutex_unlock(&travaSessao);
  pthread_mutex_lock(&travaTabela); nTabela = 0; pthread_mutex_unlock(&travaTabela);
}

int stalker_configurado(void) {
  int ok;
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  ok = portal[0] && mac[0];
  pthread_mutex_unlock(&travaSessao);
  return ok;
}

const char *stalker_portal_curto(void) {
  static char curto[128];
  const char *p;
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  p = portal;
  if (!strncmp(p, "http://", 7)) p += 7;
  snprintf(curto, sizeof curto, "%s", p[0] ? p : "-");
  pthread_mutex_unlock(&travaSessao);
  return curto;
}

const char *stalker_mac_mascarado(void) {
  static char m[24];
  size_t n;
  pthread_mutex_lock(&travaSessao);
  carregarTravado();
  n = strlen(mac);
  // The last two octets are enough for the person to recognize WHICH record is
  // there without the screen (or a photo of it in an issue) giving away the whole value.
  if (n < 5) snprintf(m, sizeof m, "%s", mac[0] ? "··" : "-");
  else       snprintf(m, sizeof m, "··:··:··:··:%s", mac + n - 5);
  pthread_mutex_unlock(&travaSessao);
  return m;
}

// ------------------------------------------------------------------ sessao

// Builds the STB headers. Kept together because they only make sense together:
// a portal that checks one of them usually checks all four.
static void cabecalhos(const char *portalLocal, const char *macLocal,
                       const char *cab[7], const char *tok,
                       char *linhaCookie, unsigned tamCookie,
                       char *linhaAuth, unsigned tamAuth, char *linhaRef,
                       unsigned tamRef) {
  int k = 0;
  snprintf(linhaCookie, tamCookie,
           "Cookie: mac=%s; stb_lang=en; timezone=Europe/Kiev", macLocal);
  snprintf(linhaRef, tamRef, "Referer: %s/c/", portalLocal);
  cab[k++] = linhaCookie;
  cab[k++] = linhaRef;
  cab[k++] = "User-Agent: Mozilla/5.0 (QtEmbedded; U; Linux; C) "
             "AppleWebKit/533.3 (KHTML, like Gecko) MAG200 stbapp ver: 2 "
             "rev: 250 Safari/533.3";
  cab[k++] = "X-User-Agent: Model: MAG250; Link: WiFi";
  cab[k++] = "Accept: */*";
  if (tok && tok[0]) {
    snprintf(linhaAuth, tamAuth, "Authorization: Bearer %s", tok);
    cab[k++] = linhaAuth;
  }
  cab[k] = NULL;
}

// One raw request, no re-handshake. Takes the route and token BY COPY on
// purpose: the HTTP takes seconds and runs OUTSIDE the lock, so reading the global `token` or
// `caminho` here would be reading them while another thread rewrites them.
static char *pedir(const char *portalLocal, const char *macLocal,
                   const char *rota, const char *tok, const char *consulta) {
  const char *cab[7];
  char url[2048], c1[128], c2[192], c3[320];
  cabecalhos(portalLocal, macLocal, cab, tok, c1, sizeof c1, c2, sizeof c2, c3, sizeof c3);
  snprintf(url, sizeof url, "%s%s?%s&JsHttpRequest=1-xml", portalLocal, rota, consulta);
  return rede_baixar_com(url, ST_PRAZO_S, cab);
}

// A useful response is one that carries the `js` object. A portal that refused the token returns
// an empty body, a login HTML, or a fake `js` — and none of them has the requested
// field. Treating "no js" as "token died" is what makes the renewal fire
// in the real case, where the 401 does not always come with a code.
static int temJs(const char *corpo) {
  return corpo && strstr(corpo, "\"js\"") != NULL;
}

// Known portal paths. The order is how often they appear.
static const char *ROTAS[] = {
  "/server/load.php", "/portal.php", "/stalker_portal/server/load.php", NULL
};

// Redoes the handshake and stores the token. ALWAYS called with travaSessao held.
static int handshakeTravado(void) {
  int i;
  token[0] = 0;
  for (i = 0; ROTAS[i]; i++) {
    char *corpo;
    // A route that already proved to work goes first on later attempts; on the
    // first, `caminho` is empty and the sweep follows the order above.
    const char *rota = caminho[0] ? caminho : ROTAS[i];
    corpo = pedir(portal, mac, rota, "", "type=stb&action=handshake&token=&prehash=0");
    if (temJs(corpo)) {
      char t[128];
      if (js_texto_raiz(corpo, "token", t, sizeof t) && t[0]) {
        snprintf(token, sizeof token, "%s", t);
        snprintf(caminho, sizeof caminho, "%s", rota);
        tokenEm = time(NULL);
        free(corpo);
        // get_profile confirms the MAC. A portal that refuses the signature answers
        // here, and not in the handshake — without this call the app would only find out at
        // create_link, with the person already looking at the loading screen.
        corpo = pedir(portal, mac, caminho, token, "type=stb&action=get_profile&hd=1&num_banks=2"
                                           "&stb_type=MAG250&image_version=218&auth_second_step=0");
        if (corpo) free(corpo);
        return 1;
      }
    }
    if (corpo) free(corpo);
    // The remembered route failed: forget it and sweep again from the start.
    if (caminho[0]) { caminho[0] = 0; i = -1; }
  }
  return 0;
}

// The ONLY exit door to the portal. Everything goes through here, which is why
// token renewal exists in one place only.
//
// The mutex is not excess zeal: the guide thread (list) and the playback thread
// (create_link) call concurrently. Two handshakes in parallel generate two
// tokens and the second invalidates the first — the symptom would be a list that
// loads and a channel that does not open, alternating, with no error at all in the log.
static char *chamar(const char *consulta, int renovarAntes) {
  char tok[128], rota[64];
  char portalLocal[256], macLocal[32];
  char *corpo;

  // THE LOCK COVERS THE TOKEN, NOT THE REQUEST. This was the most
  // important fix in this module: with `pedir` inside the lock, a create_link
  // fired by the zap sat waiting for the ENTIRE guide LISTING to finish —
  // up to 64 pages of 15 s — and the screen froze on "loading". What needs
  // to be serialized is the token renewal, which takes milliseconds, and not the
  // HTTP, which takes seconds.
  pthread_mutex_lock(&travaSessao);
  if (!portal[0] || !mac[0]) { pthread_mutex_unlock(&travaSessao); return NULL; }
  // The request keeps the record it found under the lock. It does not use global
  // copies: the guide may start another request while this HTTP waits.
  snprintf(portalLocal, sizeof portalLocal, "%s", portal);
  snprintf(macLocal, sizeof macLocal, "%s", mac);
  if (!token[0] ||
      (renovarAntes && tokenEm && time(NULL) - tokenEm > ST_TOKEN_VALIDO_S)) {
    if (!handshakeTravado()) { pthread_mutex_unlock(&travaSessao); return NULL; }
  }
  snprintf(tok, sizeof tok, "%s", token);
  snprintf(rota, sizeof rota, "%s", caminho);
  pthread_mutex_unlock(&travaSessao);

  corpo = pedir(portalLocal, macLocal, rota, tok, consulta);
  if (temJs(corpo)) return corpo;
  if (corpo) free(corpo);

  // ONE renewal and ONE retry. More than that becomes a loop against a portal that
  // is simply down, and each round costs two HTTP calls.
  //
  // Two threads arriving here together renew in line, not in parallel: the
  // second finds an ALREADY new token and does not redo the handshake — which is why
  // the comparison with `tok`, the token this request used. Without it, two
  // handshakes in a row would generate two tokens and the second would invalidate the
  // first.
  pthread_mutex_lock(&travaSessao);
  if (!strcmp(tok, token) && !handshakeTravado()) {
    pthread_mutex_unlock(&travaSessao);
    return NULL;
  }
  snprintf(tok, sizeof tok, "%s", token);
  snprintf(rota, sizeof rota, "%s", caminho);
  pthread_mutex_unlock(&travaSessao);

  corpo = pedir(portalLocal, macLocal, rota, tok, consulta);
  if (temJs(corpo)) return corpo;
  if (corpo) free(corpo);
  return NULL;
}

// ------------------------------------------------------------------ canais

static void tabelaPor(const char *id, const char *cmd) {
  int i;
  pthread_mutex_lock(&travaTabela);
  for (i = 0; i < nTabela; i++)
    if (!strcmp(tabela[i].id, id)) break;
  if (i == nTabela && nTabela < ST_MAX_CANAL) nTabela++;
  if (i < ST_MAX_CANAL) {
    snprintf(tabela[i].id, sizeof tabela[i].id, "%s", id);
    snprintf(tabela[i].cmd, sizeof tabela[i].cmd, "%s", cmd);
  }
  pthread_mutex_unlock(&travaTabela);
}

#define ST_MAX_GEN 64
typedef struct { char id[24], titulo[64]; } StGen;

static int lerGeneros(StGen *gen, int max) {
  char *corpo = chamar("type=itv&action=get_genres", 0);
  const char *p;
  int n = 0;
  if (!corpo) return 0;
  p = strstr(corpo, "\"js\"");
  p = p ? strchr(p, '[') : NULL;
  p = p ? p + 1 : NULL;
  while (p && *p && n < max) {
    const char *fim = js_fim(p);
    if (!fim) break;
    if (js_texto(p, fim, "id", gen[n].id, sizeof gen[n].id) &&
        js_texto(p, fim, "title", gen[n].titulo, sizeof gen[n].titulo))
      n++;
    p = js_prox(fim);
  }
  free(corpo);
  return n;
}

// Category name from the tv_genre_id. Genres are a short list (dozens)
// and linear search costs less than maintaining an index.
static const char *tituloDoGenero(const StGen *gen, int nGen, const char *id) {
  int i;
  for (i = 0; i < nGen; i++) if (!strcmp(gen[i].id, id)) return gen[i].titulo;
  return "Outros";
}

int stalker_canais(StalkerCanal *saida, int max) {
  StGen gen[ST_MAX_GEN];
  int nGen, pagina, n = 0;
  if (!stalker_configurado() || !saida || max < 1) return 0;
  nGen = lerGeneros(gen, ST_MAX_GEN);

  // genre=* brings ALL channels in one paginated sweep, with each one's genre
  // in the item itself. Asking genre by genre would be one request per
  // category — on a portal with 40 genres, 40 round trips just to build the same list.
  for (pagina = 1; pagina <= ST_PAGINA_MAX && n < max; pagina++) {
    char consulta[128];
    char *corpo;
    const char *p;
    int noCiclo = 0;
    snprintf(consulta, sizeof consulta,
             "type=itv&action=get_ordered_list&genre=*&force_ch_link_check="
             "&fav=0&sortby=number&hd=0&p=%d", pagina);
    corpo = chamar(consulta, 0);
    if (!corpo) break;
    p = strstr(corpo, "\"data\"");
    p = p ? strchr(p, '[') : NULL;
    p = p ? p + 1 : NULL;
    while (p && *p && n < max) {
      const char *fim = js_fim(p);
      char id[48], cmd[192], genId[24];
      StalkerCanal c;
      if (!fim) break;
      memset(&c, 0, sizeof c);
      if (js_texto(p, fim, "id", id, sizeof id) &&
          js_texto(p, fim, "name", c.nome, sizeof c.nome)) {
        snprintf(c.id, sizeof c.id, "stalker:%s", id);
        js_texto(p, fim, "logo", c.logo, sizeof c.logo);
        if (!js_texto(p, fim, "tv_genre_id", genId, sizeof genId)) genId[0] = 0;
        snprintf(c.categoria, sizeof c.categoria, "%s",
                 tituloDoGenero(gen, nGen, genId));
        if (js_texto(p, fim, "cmd", cmd, sizeof cmd) && cmd[0])
          tabelaPor(c.id, cmd);
        saida[n++] = c;
        noCiclo++;
      }
      p = js_prox(fim);
    }
    free(corpo);
    if (!noCiclo) break;   // pagina vazia: acabou
  }
  // COUNT, and only the count. Portal, MAC and token do not go in the log: registro.c
  // reads the app's stdout and draws it ON SCREEN (see the note at the top of the header).
  printf("[stalker] portal ok, %d canal(is) em %d categoria(s)\n", n, nGen);
  return n;
}

// ------------------------------------------------------------- reproducao

int stalker_e_id(const char *id) {
  return id && !strncmp(id, "stalker:", 8);
}

static int cmdDe(const char *id, char *dst, unsigned tam) {
  int i, achou = 0;
  pthread_mutex_lock(&travaTabela);
  for (i = 0; i < nTabela; i++)
    if (!strcmp(tabela[i].id, id)) {
      snprintf(dst, tam, "%s", tabela[i].cmd);
      achou = 1;
      break;
    }
  pthread_mutex_unlock(&travaTabela);
  return achou;
}

int stalker_resolver(const char *id, char *url, unsigned n) {
  char cmd[192], enc[640], consulta[768];
  char *corpo;
  char bruto[1024];
  const char *p;
  if (!stalker_e_id(id) || !url || n < 2) return 0;
  if (!stalker_configurado()) return 0;
  if (!cmdDe(id, cmd, sizeof cmd)) return 0;
  urlenc(cmd, enc, sizeof enc);
  snprintf(consulta, sizeof consulta,
           "type=itv&action=create_link&cmd=%s&series=0&forced_storage=0"
           "&disable_ad=0&download=0", enc);
  // 1 in the second argument: THIS is the path that cannot fail from a stale
  // token. The list can be rebuilt without anyone noticing; a zap that dies is
  // the person staring at the screen.
  corpo = chamar(consulta, 1);
  if (!corpo) return 0;
  if (!js_texto_raiz(corpo, "cmd", bruto, sizeof bruto)) {
    free(corpo);
    return 0;
  }
  free(corpo);
  // The portal returns "ffmpeg http://..." (or "auto http://...") in most
  // cases: the first token is the player the STB should use, not part of the
  // URL. Passing that to the pipeline would give an invalid URL with no readable error.
  p = strstr(bruto, "http://");
  if (!p) p = strstr(bruto, "https://");
  if (!p) return 0;
  snprintf(url, n, "%s", p);
  // A space after the URL (some portals append STB parameters) ends
  // the address: the pipeline does not understand them and they are not missed.
  { char *esp = strchr(url, ' '); if (esp) *esp = 0; }
  return url[0] != 0;
}
