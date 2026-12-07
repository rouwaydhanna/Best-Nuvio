#include "fileiras.h"
#include "dados.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// One row of the local choice. The ORDER of the vector IS the order of the home: there is no
// position field because an order number saved next to the index always ends up
// disagreeing with it — it is what the modern format of the account blob had to
// solve with a sort, and here it is enough to move the element.
typedef struct {
  char chave[FIL_CHAVE];
  char titulo[FIL_TITULO];
  int  oculta;
  int  tipo;    // FilTipo
  int  tam;     // FilTam
  // QUEUED BY CHOICE. Only what was ADDED with the home full stays on
  // beyond the limit; everything else that exceeds the limit becomes "off" when the
  // sheet opens (fil_normalizar). Without this mark there is no way to tell "the
  // person asked and is waiting for a slot" from "left over from the old file" or from
  // "the addon declared today and came in at the end, on". It goes to the file as the
  // fifth number, BEFORE the title; the reader accepts the line without it.
  int  fila;
  // Explicit activation on this TV beats hiding that comes from the account. A separate
  // field avoids treating every new catalog as the person's choice.
  int  ligadaLocal;
  // MEMORY ONLY — they do not go into the file. See the header of fil_registrar in
  // fileiras.h: the saved format has the title at the end of the line and adding
  // fields would make the file of whoever already uses the app be discarded entirely.
  char addon[48];      // name of the addon that declares the catalog; "" unknown
  char conteudo[8];    // "movie" | "series" | ""
  int  itens;          // titles the row has now; -1 unknown
  int  vista;          // registrada nesta sessao (descoberta ou home)
  int  naHome;         // was in the last list the home built
  int  doDisco;        // came from the file: the profile has seen this row before
} Linha;

static Linha linhas[FIL_MAX];
static int   nLinhas;
static int   limite = FIL_LIMITE_PADRAO;
// PROFILE THAT OWNS THIS CHOICE. Until now fileirasui.txt was ONE per device:
// whoever switched profile on the "Quem esta assistindo?" (Who's watching?) screen inherited the home the
// other one arranged. Now each profile has its own (fileirasui-p<N>.txt); 0 is the
// old name, which stays valid for whoever never chose a profile and serves as the
// SEED for PROFILE 1's first file only (see carregar) — nobody loses
// the order they already had on the day the separation came in, and nobody inherits profile 1's.
static int   perfil;
static const char *arquivoDoPerfil(void) {
  static char nome[48];
  if (perfil <= 0) return "fileirasui.txt";
  snprintf(nome, sizeof nome, "fileirasui-p%d.txt", perfil);
  return nome;
}
static int   ordemLocal;      // 1 = a pessoa MOVEU algo; ver fil_tem_ordem
static int   carregado;
static int   registroSujo;   // ver fil_gravar_registro
// SOURCE OF THE FEATURED TITLE. "" = automatic (the first titles of the catalog, which is
// what the home has always done), "*" = random pick from the catalog, anything else = the
// key of the row that feeds the featured title.
//
// It lives here and not in ajustes.txt because the value IS A ROW KEY: whoever
// knows if it still exists, whoever renames it and whoever prunes it when the addon leaves the
// account is this file. In ajustes.txt it would be loose text that nobody
// revisits.
static char  heroFonte[FIL_CHAVE];
static unsigned revisao;
// Reading happens on the DISCOVERY thread (montar) and writing on the drawing
// thread (Settings screen). They are the only two, and the critical section is a scan
// of 64 strings — simple mutex, no lock-free reading: a list being
// reordered in the middle of a scan would return the same row twice.
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// Labels in Portuguese. They go through i18n in text.c like every on-screen text; the
// en pairs are in idioma_tab.h.
static const char *TIPO_ROT[FIL_TIPO_N] = {
  "Automático", "Cartaz em pé", "Destaque largo", "Coleção", "Serviço", "Top 10",
  "Destaque 4:3"
};
static const char *TAM_ROT[FIL_TAM_N] = { "Compacto", "Padrão", "Grande" };
// 0.85 and 1.2 and not 0.5 and 2.0: the web card measures 212x322 and the row's step
// was sized for it. A factor larger than ~1.2 makes the lying-down row
// take more than the useful half of the screen and the one below fall out of the crop.
static const float TAM_ESC[FIL_TAM_N] = { 0.85f, 1.0f, 1.2f };

const char *fil_tipo_rotulo(int t) {
  return (t >= 0 && t < FIL_TIPO_N) ? TIPO_ROT[t] : TIPO_ROT[FIL_TIPO_AUTO];
}
const char *fil_tam_rotulo(int t) {
  return (t >= 0 && t < FIL_TAM_N) ? TAM_ROT[t] : TAM_ROT[FIL_TAM_PADRAO];
}
float fil_tam_escala(int t) {
  return (t >= 0 && t < FIL_TAM_N) ? TAM_ESC[t] : 1.0f;
}

// ------------------------------------------------------------------ origem

// THE KEY ALREADY SAYS WHERE THE ROW CAME FROM; this function only reads what is there.
//
// The current synthetic keys do not exist in any addon:
// "continue_watching" is the resume row and "last_session" is the post-player's
// "Retomar agora" (Resume now). "social_activity" stays recognized for legacy data. The prefix
// `collection_` is what col_chave_grupo builds, and is the same one the account uses in the
// catalog order (see colecoes.h). Everything else is homeCatalogKey —
// <addonId>_<type>_<catalogId> — and therefore an addon catalog.
//
// THERE IS NO "TRAKT LIST" ORIGIN, and the absence was checked: the Trakt watchlist and
// collection enter as catalog ITEMS (descoberta.c, trakt_lista),
// never as a row. Inventing a badge for an origin the home does not produce
// would be a lie on screen.
int fil_origem_de(const char *chave) {
  if (!chave || !chave[0]) return FIL_ORIGEM_APP;
  if (!strcmp(chave, "continue_watching") ||
      !strcmp(chave, "social_activity") ||
      !strcmp(chave, "last_session") ||
      !strcmp(chave, FIL_AGENDA_CHAVE)) return FIL_ORIGEM_APP;
  if (!strncmp(chave, "collection_", 11)) return FIL_ORIGEM_COLECAO;
  return FIL_ORIGEM_CATALOGO;
}

// SHORT labels: the badge is read at a glance, from 3 m, next to the row's name.
// The full sentence lives in fil_origem_ajuda and goes to the help area.
static const char *ORIGEM_ROT[FIL_ORIGEM_N] = { "Do app", "Coleção", "Catálogo" };
// REAL icons (SVG rasterized in art/icones), never a hand-drawn shape in the
// shader — see the note on gfx_icone in gfx.h. Only the Settings rows sheet
// uses this badge, so it is from the same Lucide (aj_*, tools/icones-lucide.sh) as
// the rest of the Settings: a filled "menu_home" next to the thin stroke of the
// featured-title row read as two apps on the same screen.
static const char *ORIGEM_ICONE[FIL_ORIGEM_N] = {
  "aj_house",      // fileira montada pelo proprio app
  "aj_folders",    // collection group (a folder of shortcuts)
  "aj_puzzle"      // addon catalog (the jigsaw-puzzle piece)
};
static const char *ORIGEM_AJUDA[FIL_ORIGEM_N] = {
  "Fileira montada pelo próprio app com o que você já assistiu ou salvou. Não vem de addon nenhum.",
  "Grupo de coleções: uma pasta de atalhos para catálogos, montada na sua conta.",
  "Catálogo de um addon. Cada fileira destas é um pedido pela rede quando a Home monta."
};

const char *fil_origem_rotulo(int o) {
  return (o >= 0 && o < FIL_ORIGEM_N) ? ORIGEM_ROT[o] : ORIGEM_ROT[FIL_ORIGEM_APP];
}
const char *fil_origem_icone(int o) {
  return (o >= 0 && o < FIL_ORIGEM_N) ? ORIGEM_ICONE[o] : ORIGEM_ICONE[FIL_ORIGEM_APP];
}
const char *fil_origem_ajuda(int o) {
  return (o >= 0 && o < FIL_ORIGEM_N) ? ORIGEM_AJUDA[o] : ORIGEM_AJUDA[FIL_ORIGEM_APP];
}

// ------------------------------------------------------------------ arquivo

// SYNTHETIC keys and collection groups: their card shape is not a choice of
// this screen. See the header of fil_aceita_tipo in fileiras.h. It is the same
// question fil_origem_de answers, and that is why there is no second list of
// keys here: two lists diverge the day a new key is born.
static int formaFixa(const char *chave) {
  return fil_origem_de(chave) != FIL_ORIGEM_CATALOGO;
}

static int limita(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// WRITES THROUGH dados_gravar, AND NOT WITH A DIRECT fopen. The two things the direct
// fopen did not do are invisible on Mac and webOS and FATAL on Tizen:
//
//   1. IT DOES NOT MARK THE STORE AS DIRTY. On the Tizen target "gravar" writes to MEMFS, which
//      is RAM; what takes the file to IndexedDB is dados_sincronizar(), and it
//      only flushes when dados_gravar signaled that a write happened. Without that
//      signal the row choice lived until the reload and vanished — which is
//      exactly the report "I change the catalogs and they don't reload or save".
//   2. IT DOES NOT TAKE THE FILE SYSTEM LOCK. Emscripten's FS is a
//      JavaScript structure shared between the workers and is NOT safe between
//      threads; this function runs on the drawing thread (the Settings screen) while
//      discovery reads on its own thread. The documented symptom of ignoring this, in
//      dados.c, was the whole app FREEZING with no error at all.
//
// dados_gravar is already atomic (temp file + rename), already takes the lock and already marks the
// dirt. Building the text and handing it over ready is less code than what was here.
static void gravar(void) {
  // The main row is an optional "ligada <key>" row per catalog.
  // Old versions ignore that row and keep reading the same format.
  size_t cap = 192 + (size_t)FIL_MAX * (FIL_CHAVE * 2 + FIL_TITULO + 64);
  char *txt = malloc(cap);
  size_t k;
  int i;
  if (!txt) return;
  // The comment goes IN THE FILE: whoever finds it for the first time will
  // look for where it is synced from, and the answer is "from nowhere".
  k = (size_t)snprintf(txt, cap,
        "# Fileiras da Home, escolha DESTE aparelho. Nunca e enviada para\n"
        "# a conta: ver o cabecalho de src/fileiras.h.\n"
        "limite %d\nordem %d\n", limite, ordemLocal);
  // Own row and with a prefix, like `limite` and `ordem`: the reader ignores a
  // prefix it does not know, so a file written by this version stays
  // valid on an earlier one (it just does not see the featured title) and vice versa.
  if (heroFonte[0] && k < cap)
    k += (size_t)snprintf(txt + k, cap - k, "hero %s\n", heroFonte);
  for (i = 0; i < nLinhas && k < cap; i++) {
    // Tab and not space: a catalog title has spaces inside ("For You -
    // Filme") and Xperience's key carries the addon's whole id.
    k += (size_t)snprintf(txt + k, cap - k, "linha %s\t%d\t%d\t%d\t%d\t%s\n",
                          linhas[i].chave, linhas[i].oculta, linhas[i].tipo,
                          linhas[i].tam, linhas[i].fila, linhas[i].titulo);
    if (linhas[i].ligadaLocal && k < cap)
      k += (size_t)snprintf(txt + k, cap - k, "ligada %s\n", linhas[i].chave);
  }
  if (k < cap) dados_gravar(arquivoDoPerfil(), txt);
  free(txt);
  revisao++;
}

static void carregar(void) {
  char caminho[600], buf[900];
  FILE *f;
  carregado = 1;
  // CLEARS THE FEATURED-TITLE SOURCE BEFORE READING, and not only when the line is found.
  //
  // `heroFonte` is static and carregar() runs again on the PROFILE SWITCH. Without
  // this, a profile whose choice is automatic (file without the `hero` line)
  // inherited the row chosen by the previous profile — and Gustavo's featured title
  // would show up on Henrique's home with nobody having chosen anything. The test that
  // caught this uses a file from an earlier version, which is the same case: a missing
  // line must mean "automatic", never "what was in memory".
  heroFonte[0] = 0;
  if (!dados_caminho(caminho, sizeof caminho, arquivoDoPerfil())) return;
  f = fopen(caminho, "r");
  // Profile with no file of its own yet: ONLY PROFILE 1 starts from the old
  // device file. The first mutation writes its own.
  //
  // Before, ANY profile without a file seeded from fileirasui.txt — and that
  // file is the choice of whoever used the app before the separation, which always synced
  // profile 1 (perfis.h). Profile 2 opened with profile 1's order, limit and
  // featured title: the owner's report in C9, "profile 2 shows the same rows as 1".
  // The other profiles start from the default (automatic order).
  if (!f && perfil == 1 && dados_caminho(caminho, sizeof caminho, "fileirasui.txt"))
    f = fopen(caminho, "r");
  if (!f) return;
  while (fgets(buf, sizeof buf, f)) {
    char *fim = buf + strlen(buf);
    while (fim > buf && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    if (!buf[0] || buf[0] == '#') continue;
    if (!strncmp(buf, "limite ", 7)) {
      limite = limita(atoi(buf + 7), FIL_LIMITE_MIN, FIL_LIMITE_MAX);
    } else if (!strncmp(buf, "ordem ", 6)) {
      ordemLocal = atoi(buf + 6) ? 1 : 0;
    } else if (!strncmp(buf, "hero ", 5)) {
      snprintf(heroFonte, sizeof heroFonte, "%s", buf + 5);
    } else if (!strncmp(buf, "ligada ", 7)) {
      if (nLinhas > 0 && !strcmp(linhas[nLinhas - 1].chave, buf + 7))
        linhas[nLinhas - 1].ligadaLocal = 1;
    } else if (!strncmp(buf, "linha ", 6) && nLinhas < FIL_MAX) {
      char *p = buf + 6, *campo[4];
      int c;
      for (c = 0; c < 4; c++) {
        char *tab = strchr(p, '\t');
        // A truncated line (file from another version, or hand-edited) is
        // DISCARDED instead of applied halfway: half of it would put the key
        // of one row with the type of another.
        if (!tab) break;
        *tab = 0; campo[c] = p; p = tab + 1;
      }
      if (c < 4) continue;
      // The old social row is no longer part of the Home nor of the row
      // settings, including for whoever already had it saved in the local order.
      if (!strcmp(campo[0], "social_activity")) continue;
      memset(&linhas[nLinhas], 0, sizeof linhas[nLinhas]);
      // OPTIONAL FIFTH NUMBER (queue), before the title. An old file does not have
      // it, and then `p` is already the title. A title never starts with "digit+TAB".
      { char *tab = strchr(p, '\t');
        if (tab && tab > p && tab - p <= 2 && p[0] >= '0' && p[0] <= '9') {
          linhas[nLinhas].fila = atoi(p) ? 1 : 0;
          p = tab + 1;
        } }
      // -1 and not 0: "don't know yet" is different from "empty". A row read from the
      // file only gets a count when the home builds it in this session, and showing
      // "0 títulos" (0 titles) before that would accuse a full row of being empty.
      linhas[nLinhas].itens = -1;
      snprintf(linhas[nLinhas].chave,  FIL_CHAVE,  "%s", campo[0]);
      snprintf(linhas[nLinhas].titulo, FIL_TITULO, "%s", p);
      linhas[nLinhas].oculta = atoi(campo[1]) ? 1 : 0;
      linhas[nLinhas].tipo   = limita(atoi(campo[2]), 0, FIL_TIPO_N - 1);
      linhas[nLinhas].tam    = limita(atoi(campo[3]), 0, FIL_TAM_N - 1);
      if (formaFixa(linhas[nLinhas].chave)) linhas[nLinhas].tipo = FIL_TIPO_AUTO;
      linhas[nLinhas].doDisco = 1;
      nLinhas++;
    }
  }
  fclose(f);
  printf("[fileiras] escolha local: limite %d, %d fileira(s) conhecida(s)%s\n",
         limite, nLinhas, ordemLocal ? ", ordem propria" : "");
  fflush(stdout);
}

static void garantir(void) { if (!carregado) carregar(); }

// ------------------------------------------------------------------ limite

int fil_limite(void) {
  int v;
  pthread_mutex_lock(&trava);
  garantir();
  v = limite;
  pthread_mutex_unlock(&trava);
  return v;
}

// ----------------------------------------------------------------- destaque

const char *fil_hero_fonte(void) {
  static char copia[FIL_CHAVE];
  pthread_mutex_lock(&trava);
  garantir();
  snprintf(copia, sizeof copia, "%s", heroFonte);
  pthread_mutex_unlock(&trava);
  return copia;
}

void fil_definir_hero_fonte(const char *chave) {
  pthread_mutex_lock(&trava);
  garantir();
  if (strcmp(heroFonte, chave ? chave : "")) {
    snprintf(heroFonte, sizeof heroFonte, "%s", chave ? chave : "");
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

// The first `limite` ON rows, in local order, are the home; the ones turned on
// after that are the QUEUE (they come in on their own when someone leaves); the hidden ones are
// out. See fil_estado. Returns, for row i, how many ON rows there are before it.
static int posicaoLigada(int i) {
  int k, p = 0;
  for (k = 0; k < i && k < nLinhas; k++) if (!linhas[k].oculta) p++;
  return p;
}

void fil_definir_limite(int n) {
  pthread_mutex_lock(&trava);
  garantir();
  n = limita(n, FIL_LIMITE_MIN, FIL_LIMITE_MAX);
  if (n != limite) {
    // SMALLER LIMIT: whoever was left out BECOMES "off the home", and not queued. The owner's
    // decision ("they become off the home"): the queue is for whoever the person JUST
    // asked for and did not fit; whoever was pushed out by a smaller limit asked for
    // nothing, and re-entering on their own later would be the home changing by itself.
    if (n < limite) {
      int i, p = 0;
      for (i = 0; i < nLinhas; i++) {
        if (linhas[i].oculta) continue;
        if (p >= n) {
          linhas[i].oculta = 1; linhas[i].fila = 0;
          linhas[i].ligadaLocal = 0;
        }
        p++;
      }
    }
    limite = n; gravar();
  }
  pthread_mutex_unlock(&trava);
}

int fil_estado(int i) {
  int r = FIL_FORA;
  pthread_mutex_lock(&trava);
  garantir();
  if (i >= 0 && i < nLinhas && !linhas[i].oculta)
    r = posicaoLigada(i) < limite ? FIL_NA_HOME : FIL_NA_FILA;
  pthread_mutex_unlock(&trava);
  return r;
}

int fil_n_na_home(void) {
  int i, p = 0;
  pthread_mutex_lock(&trava);
  garantir();
  for (i = 0; i < nLinhas; i++) if (!linhas[i].oculta) p++;
  pthread_mutex_unlock(&trava);
  return p < limite ? p : limite;
}

int fil_n_fila(void) {
  int i, p = 0;
  pthread_mutex_lock(&trava);
  garantir();
  for (i = 0; i < nLinhas; i++) if (!linhas[i].oculta) p++;
  pthread_mutex_unlock(&trava);
  return p > limite ? p - limite : 0;
}

// ADD TO THE HOME: turns on and goes to the END of the on block. If it still fits in the
// limit, it enters the home; otherwise it enters the queue, behind whoever was already waiting — and
// moves up on its own when someone is removed, because the queue is just the order. Returns
// the row's new index (it may have moved) and writes the state into
// `estado`. Marks ordemLocal: putting something at the end is a choice of position.
int fil_adicionar(int i, int *estado) {
  int j, ultimo = -1;
  Linha tmp;
  pthread_mutex_lock(&trava);
  garantir();
  if (i < 0 || i >= nLinhas) { pthread_mutex_unlock(&trava); if (estado) *estado = FIL_FORA; return i; }
  linhas[i].oculta = 0;
  linhas[i].ligadaLocal = 1;
  for (j = nLinhas - 1; j >= 0; j--) if (!linhas[j].oculta && j != i) { ultimo = j; break; }
  // It is already after the last one on: there is nowhere to go.
  if (ultimo >= 0 && i < ultimo) {
    tmp = linhas[i];
    memmove(&linhas[i], &linhas[i + 1], sizeof(Linha) * (size_t)(ultimo - i));
    linhas[ultimo] = tmp;
    i = ultimo;
    ordemLocal = 1;
  }
  linhas[i].fila = posicaoLigada(i) < limite ? 0 : 1;
  if (estado) *estado = linhas[i].fila ? FIL_NA_FILA : FIL_NA_HOME;
  gravar();
  pthread_mutex_unlock(&trava);
  return i;
}

// NORMALIZES: on beyond the limit WITHOUT the queue mark becomes "off"; on
// within the limit loses the mark (it has already entered). Owner's decision: "whatever is
// outside the limit, put it off the home right away, to make it easier". Runs when the
// sheet opens and after each batch of registrations — and it is what keeps the old file
// (100 on, limit 14) from turning into a queue of 86.
//
// PROTECTION: a row the home IS drawing (naHome) is never hidden by
// this, even beyond the limit — it is the "slot guaranteed per addon" case, which
// discovery promotes into the window on its own.
void fil_normalizar(void) {
  int i, p = 0, mudou = 0;
  pthread_mutex_lock(&trava);
  garantir();
  for (i = 0; i < nLinhas; i++) {
    if (linhas[i].oculta) continue;
    if (p < limite) { if (linhas[i].fila) { linhas[i].fila = 0; mudou = 1; } }
    else if (!linhas[i].fila && !linhas[i].naHome) {
      linhas[i].oculta = 1; linhas[i].ligadaLocal = 0;
      mudou = 1; continue;
    }
    p++;
  }
  if (mudou) gravar();
  pthread_mutex_unlock(&trava);
}

// REMOVE FROM THE HOME: turns off. The position stays — if the person turns it back on, it returns to the
// end of the block via fil_adicionar. Whoever was in the queue moves up as a consequence.
void fil_remover(int i) {
  pthread_mutex_lock(&trava);
  garantir();
  if (i >= 0 && i < nLinhas && !linhas[i].oculta) {
    linhas[i].oculta = 1; linhas[i].fila = 0;
    linhas[i].ligadaLocal = 0; gravar();
  }
  pthread_mutex_unlock(&trava);
}

// GHOST PRUNING. An addon removed from the account leaves its catalogs in the
// list — and on the home, until the next login (report from @rawldon: "ghost
// entries... only disappear after I sign out and back in"). Called when
// ALL the manifests of the round have been read, with the ids and bases of the addons
// that exist NOW: a catalog whose key does not start with any of them, and that
// nobody registered in this session, belongs to an addon that is no longer on the account.
//
// Catalogs only: an app row and a collection group have no addon. Only `vista == 0`:
// what was seen in this session is alive by definition, and the double condition
// protects against calling this too early. Returns how many rows were removed.
//
// TWO MORE LOCKS, and both came from the owner's report on the C9 (24/09):
// "the rows of the addons I removed come back; I always remove them and they come back".
//
//   1. THE LIST MUST BE THE ONE FROM THIS PROFILE'S ACCOUNT. The first round of
//      startup reads the addons from the PACKAGE's art/addons.txt (4 addons, from 31/08),
//      and the one from profile 1's account (12) only arrives after the sync. The pruning ran on the
//      first: "16 fileira(s) de addon que ja nao existe sairam da lista",
//      all from addons that profile 1 HAS — Meu Futebol, Pluto TV, FrostView,
//      Bingecat. When the right list arrived, the rows came back at the end, in the
//      factory state: on. The person's "off the home" choice was
//      erased on EVERY startup. `perfilDaLista` is the profile whose account sent the
//      list (addons_perfil_da_lista); anything else — 0 (package, no
//      account) or the previous profile — prunes nothing.
//   2. A ROW WITH A CHOICE IS NOT A GHOST. Turned off, in the queue, with shape or
//      size chosen, or featured-title source: that is the person saying something
//      about the row, and the addon may come back (or the list may be wrong in
//      a way that lock 1 did not foresee). Pruning is for the untouched row, which
//      is the only @rawldon case: an ON ghost showing up on the home. A
//      turned-off row of an addon that left does not show up anywhere on the home.
// The catalog key starts with <manifest id>_ or, with no id, <base>_.
static int doAddon(const char *chave, const char *id, const char *base) {
  size_t li = id ? strlen(id) : 0, lb = base ? strlen(base) : 0;
  if (li && !strncmp(chave, id, li) && chave[li] == '_') return 1;
  if (lb && !strncmp(chave, base, lb) && chave[lb] == '_') return 1;
  return 0;
}

static int temEscolha(const Linha *l) {
  return l->oculta || l->fila || l->ligadaLocal || l->tipo != FIL_TIPO_AUTO ||
         l->tam != FIL_TAM_PADRAO || (heroFonte[0] && !strcmp(heroFonte, l->chave));
}

int fil_podar_catalogos(const char *const *ids, const char *const *bases, int n,
                        int perfilDaLista) {
  int i, w = 0, fora = 0;
  pthread_mutex_lock(&trava);
  garantir();
  if (perfilDaLista <= 0 || perfilDaLista != perfil) {
    pthread_mutex_unlock(&trava);
    printf("[fileiras] poda adiada: lista de addons %s\n",
           perfilDaLista <= 0 ? "nao veio da conta (pacote/arquivo)"
                              : "e de outro perfil");
    fflush(stdout);
    return 0;
  }
  for (i = 0; i < nLinhas; i++) {
    int vivo = 1;
    if (fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO && !linhas[i].vista &&
        !temEscolha(&linhas[i]) && !fil_eh_trakt(linhas[i].chave)) {
      int k;
      vivo = 0;
      for (k = 0; k < n && !vivo; k++)
        if (doAddon(linhas[i].chave, ids[k], bases[k])) vivo = 1;
    }
    if (vivo) { if (w != i) linhas[w] = linhas[i]; w++; }
    else fora++;
  }
  if (fora) { nLinhas = w; gravar(); }
  pthread_mutex_unlock(&trava);
  if (fora) { printf("[fileiras] %d fileira(s) de addon que ja nao existe sairam da lista\n", fora); fflush(stdout); }
  return fora;
}

// IS THE ADDON NEW FOR THIS PROFILE ON THIS TV? It is the question of the guaranteed slot
// (cota_vaga_garantida in cotacat.h). New = none of its rows came from this
// profile's file (it was only registered in this session) and none carries a
// choice.
int fil_addon_novo(const char *id, const char *base) {
  int i, novo = 1;
  pthread_mutex_lock(&trava);
  garantir();
  for (i = 0; i < nLinhas && novo; i++)
    if (fil_origem_de(linhas[i].chave) == FIL_ORIGEM_CATALOGO &&
        doAddon(linhas[i].chave, id, base) &&
        (linhas[i].doDisco || temEscolha(&linhas[i])))
      novo = 0;
  pthread_mutex_unlock(&trava);
  return novo;
}

// PROFILE SWITCH: drops the list and reads the new profile's file on the next
// query. Writes nothing here — the file of the profile that left is already up to date.
void fil_definir_perfil(int p) {
  pthread_mutex_lock(&trava);
  if (p < 0) p = 0;
  if (p != perfil) {
    perfil = p;
    nLinhas = 0; ordemLocal = 0; limite = FIL_LIMITE_PADRAO;
    memset(linhas, 0, sizeof linhas);
    carregado = 0;
    revisao++;
  }
  pthread_mutex_unlock(&trava);
}

// ------------------------------------------------------------------ registro

static int achar(const char *chave) {
  int i;
  for (i = 0; i < nLinhas; i++) if (!strcmp(linhas[i].chave, chave)) return i;
  return -1;
}

static void registrar(const char *chave, const char *titulo,
                      const char *addon, const char *conteudo, int itens,
                      int podeDespejar) {
  int i, grava = 0;
  if (!chave || !chave[0]) return;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i < 0 && !podeDespejar && nLinhas >= FIL_MAX) {
    // ONLY IF IT FITS: it is the registration of the catalogs that the declaration quota
    // left out (descoberta.c). They enter so they can be CHOSEN, and are not
    // worth evicting anything that is already in the list.
    pthread_mutex_unlock(&trava);
    return;
  }
  if (i < 0) {
    // A new key enters at the END, never in the middle: the same rule as the web's
    // ensureOrderKeysWithPrefs. A catalog the addon started declaring
    // today must not push down the row the person left at the top.
    // FULL TABLE: EVICT A DISPENSABLE ONE INSTEAD OF REFUSING THE NEW ONE.
    //
    // Refusing in silence was a real defect, measured on the C9 on 15/09/2026: the
    // account declares 279 catalogs, the file had the 192 rows of the ceiling at the
    // time, and SIX rows drawn on the home did not exist on the rows
    // screen — they could be neither moved nor turned off. The list must
    // always contain what the person is seeing; that is its purpose.
    //
    // WHAT MAY GO: only an entry that (a) is not on the home now, (b) was not
    // seen in this session, and (c) has everything at default — nobody turned it off,
    // nor chose shape or size. The person's configuration is never evicted
    // for lack of space; if there are only configured rows, the new one stays
    // out, but NOW WITH A LOG, which is what was missing for this to be diagnosable.
    //
    // THE LAST ELIGIBLE GOES, and not the first: position in the table carries the
    // home's order, and removing from the end is what disturbs the least what is already on top.
    //
    // FIXED on 20/09/2026, on the owner's C9: the file had 320 rows, 283
    // of them from Xperience (which declares 605 catalogs) with a chosen SHAPE
    // (type 2/3/4) and the rest hidden — NOTHING dispensable by the rule above. Two
    // consequences: (1) channels, AICat and collections that the home drew were left
    // out of the sheet ("several rows don't show up in the reorder"); (2) WORSE:
    // before filling up, the rule evicted "Continuar assistindo" (Continue watching) and "Amigos
    // assistindo" (Friends watching) — they are AUTO/default and at startup are not yet naHome nor
    // seen — and they came back in AT THE END of the list ("moved down"). Therefore:
    //   a. an APP row never goes (the social one was one of them at the time);
    //   b. second pass: with no purely dispensable one, the last one that is not
    //      on the home, was not seen and is not hidden goes EVEN with a shape/size
    //      chosen — the shape of a row that does not even show up is worth less
    //      than the person being able to touch the one that does. Hidden stays protected:
    //      evicting it would make the row come back.
    //   c. the first `limite` ON rows do not go either: they are the home by
    //      definition (fil_unir emits in this order and the home cuts at `limite`),
    //      even if naHome has not yet been marked in this startup —
    //      and startup is when discovery registers hundreds of keys.
    //   d. third pass, last resort: `vista` stops protecting. On the C9
    //      ALL 283 of the Xperience ones are declared at every startup (vista=1)
    //      and none is on the home — without this pass the row the person
    //      SEES was still left out of the sheet. The last one that is not on the home,
    //      is not an app one, is not at the top and is not hidden goes.
    if (nLinhas >= FIL_MAX) {
      int v = -1, k, passo, ligadas = 0, topo[FIL_MAX];
      for (k = 0; k < nLinhas; k++) {
        topo[k] = !linhas[k].oculta && ligadas < limite;
        if (!linhas[k].oculta) ligadas++;
      }
      for (passo = 0; passo < 3 && v < 0; passo++)
        for (k = nLinhas - 1; k >= 0 && v < 0; k--)
          if (!linhas[k].naHome && (passo == 2 || !linhas[k].vista) &&
              !linhas[k].oculta && !topo[k] &&
              fil_origem_de(linhas[k].chave) != FIL_ORIGEM_APP &&
              (passo >= 1 || (linhas[k].tipo == FIL_TIPO_AUTO &&
                              linhas[k].tam == FIL_TAM_PADRAO)))
            v = k;
      if (v < 0) {
        pthread_mutex_unlock(&trava);
        printf("[fileiras] tabela cheia (%d) e nada dispensavel: \"%s\" ficou "
               "fora da lista de fileiras\n", FIL_MAX, chave);
        fflush(stdout);
        return;
      }
      printf("[fileiras] tabela cheia (%d): \"%s\" saiu para \"%s\" entrar\n",
             FIL_MAX, linhas[v].titulo[0] ? linhas[v].titulo : linhas[v].chave,
             chave);
      fflush(stdout);
      if (v < nLinhas - 1)
        memmove(&linhas[v], &linhas[v + 1],
                sizeof(Linha) * (size_t)(nLinhas - 1 - v));
      nLinhas--;
    }
    i = nLinhas++;
    memset(&linhas[i], 0, sizeof linhas[i]);
    snprintf(linhas[i].chave, FIL_CHAVE, "%s", chave);
    linhas[i].tam = FIL_TAM_PADRAO;
    linhas[i].itens = -1;
    // Trakt rows and the Schedule are offered, not imposed: they arrive switched off.
    if (fil_opcional(chave)) linhas[i].oculta = 1;
    grava = 1;
  }
  linhas[i].vista = 1;
  // THE FIRST TO REGISTER RULES THE NAME, and not the last. There are two
  // registrars: discovery with the catalog's name (already with customTitles) and
  // the home with the name it draws, which for half a dozen known keys
  // is different ("Trending Movies" in place of "trending movies - Filme"). With
  // "the last one rules", each sync cycle switched the name back, the revision
  // went up and the list was rebuilt for nothing — and the name flickered on the Settings
  // screen. The catalog's name is what IDENTIFIES the row, so it stays.
  if (titulo && titulo[0] && !linhas[i].titulo[0]) {
    snprintf(linhas[i].titulo, FIL_TITULO, "%s", titulo);
    grava = 1;
  }
  // NONE OF THE THREE TOUCHES `grava`. They do not go into the file (see
  // fil_registrar in fileiras.h), and `itens` in particular changes on every sync
  // cycle: marking dirty here would rewrite fileirasui.txt and bump `revisao`
  // on every discovery round, which is the defect the flickering name already caused.
  //
  // Same "whoever knows first fills in" rule as the title, and for the same
  // reason: there are TWO registrars and only one of them knows the addon. Discovery
  // registers with the addon's name and the catalog type; home.c registers the final
  // list, where there are rows that no addon declared.
  if (addon && addon[0] && !linhas[i].addon[0])
    snprintf(linhas[i].addon, sizeof linhas[i].addon, "%s", addon);
  if (conteudo && conteudo[0] && !linhas[i].conteudo[0])
    snprintf(linhas[i].conteudo, sizeof linhas[i].conteudo, "%s", conteudo);
  // The count is the exception: the LAST to know rules, because it is a snapshot of
  // now. -1 means "don't know" and never erases an already known number.
  if (itens >= 0) linhas[i].itens = itens;
  // Marks, does not write: whoever sweeps registers dozens of keys in sequence and a
  // rewrite per key is flash writing for no reason. The flush is explicit, in
  // fil_gravar_registro. And it is "only when it CHANGED": discovery registers the same
  // ~16 keys on every sync cycle, and none of them is new.
  if (grava) registroSujo = 1;
  pthread_mutex_unlock(&trava);
}

void fil_registrar(const char *chave, const char *titulo,
                   const char *addon, const char *conteudo, int itens) {
  registrar(chave, titulo, addon, conteudo, itens, 1);
}

void fil_registrar_se_couber(const char *chave, const char *titulo,
                             const char *addon, const char *conteudo) {
  registrar(chave, titulo, addon, conteudo, -1, 0);
}

int fil_escolhida(const char *chave) {
  int i, r = -1;
  if (!chave || !chave[0]) return -1;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0 && !linhas[i].oculta) {
    int p = posicaoLigada(i);
    if (p < limite || linhas[i].fila) r = p;
  }
  pthread_mutex_unlock(&trava);
  return r;
}

void fil_gravar_registro(void) {
  pthread_mutex_lock(&trava);
  if (registroSujo) { registroSujo = 0; gravar(); }
  pthread_mutex_unlock(&trava);
}

int fil_n(void) { int v; pthread_mutex_lock(&trava); garantir(); v = nLinhas; pthread_mutex_unlock(&trava); return v; }

const char *fil_chave(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].chave : "";
}
const char *fil_titulo(int i) {
  // With no known title the screen shows the KEY, which is ugly but truthful.
  // Inventing "Fileira 3" (Row 3) would hide which catalog is being turned off.
  if (i < 0 || i >= nLinhas) return "";
  return linhas[i].titulo[0] ? linhas[i].titulo : linhas[i].chave;
}
int fil_linha_oculta(int i) { return (i >= 0 && i < nLinhas) ? linhas[i].oculta : 0; }
int fil_linha_tipo(int i)   { return (i >= 0 && i < nLinhas) ? linhas[i].tipo : FIL_TIPO_AUTO; }
int fil_linha_tam(int i)    { return (i >= 0 && i < nLinhas) ? linhas[i].tam : FIL_TAM_PADRAO; }

int fil_linha_origem(int i) {
  return fil_origem_de((i >= 0 && i < nLinhas) ? linhas[i].chave : "");
}
const char *fil_linha_addon(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].addon : "";
}
const char *fil_linha_conteudo(int i) {
  // Translates the protocol code into the on-screen word. "movie"/"series" is
  // what addons speak; nobody sitting on the couch needs to see that.
  const char *t = (i >= 0 && i < nLinhas) ? linhas[i].conteudo : "";
  if (!strcmp(t, "movie"))  return "Filmes";
  if (!strcmp(t, "series")) return "Séries";
  return "";
}
int fil_linha_itens(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].itens : -1;
}
int fil_linha_na_home(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].naHome : 0;
}
int fil_linha_vista(int i) {
  return (i >= 0 && i < nLinhas) ? linhas[i].vista : 0;
}
int fil_aceita_tipo(int i)  { return (i >= 0 && i < nLinhas) && !formaFixa(linhas[i].chave); }

// ------------------------------------------------------------------ mutacao

void fil_alternar(int i) {
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) {
    linhas[i].oculta = !linhas[i].oculta;
    linhas[i].ligadaLocal = !linhas[i].oculta;
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

void fil_ciclar_tipo(int i) {
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas && !formaFixa(linhas[i].chave)) {
    linhas[i].tipo = (linhas[i].tipo + 1) % FIL_TIPO_N;
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

void fil_ciclar_tam(int i) {
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) {
    linhas[i].tam = (linhas[i].tam + 1) % FIL_TAM_N;
    gravar();
  }
  pthread_mutex_unlock(&trava);
}

// THE SETTINGS LIST FOLLOWS THE HOME UNTIL THE FIRST REORDERING.
//
// `linhas[]` used to be born in REGISTRATION order, which is the order in which each row
// first appeared — not the order in which the home draws it. While
// nobody reorders this does not show, because fil_unir returns the identity. But
// on the FIRST fil_mover `ordemLocal` becomes 1 and `linhas[]` starts to rule all at
// once: the whole home jumps from discovery order to registration order.
//
// On the TV the effect is the one in the report — "I touch the reordering and it screws up, throws
// the top one down": the fixed rows ("Continuar assistindo", "Amigos
// assistindo") are registered by home.c AFTER the catalog ones, so on the
// first move they collapsed to the end of the home.
//
// With this the Settings list already shows the real order of the home, and the first
// move moves ONE row instead of reshuffling them all.
//
// DOES NOT WRITE AND DOES NOT TOUCH `revisao`: it is called from the drawing thread on every
// rebuild, and bumping the revision here would make the home rebuild forever.
// Nothing is lost by not writing — while ordemLocal is 0 this order is
// recomputed from the home on every startup.
// THE LIST FOLLOWS THE HOME UNTIL THE FIRST REORDERING — and whoever the home does not have
// is marked, not erased nor reordered.
//
// Two absences have different destinations on purpose:
//
// - ABSENT STAYS WHERE IT IS. A row outside the home may be just NOT YET
//   BUILT — at startup the home publishes in ~16 steps and collections arrive
//   last. Moving the absent ones to the end (the obvious temptation) would rewrite the
//   position the person gave them, and on every boot a late collection
//   would reappear at the end. They stay put and the sheet marks them "Fora da
//   Home" (Off the Home); the pit of #30 does not come back because visibility does not depend on
//   position — fil_unir emits in the order of the list itself, absent or not.
//
// - A LIVE KEY WITHOUT A REGISTRATION ENTERS AT THE END. fil_registrar discards when the
//   table fills up (FIL_MAX=192 and the owner's file is full of dead keys
//   that AICat generates every cycle — "because_watched_v11201192"). That is how
//   FrostView's collection appeared on the home and never on the sheet. The rescue
//   takes the slot of a dead row WITH NO choice by the person (on,
//   default shape and size) — losing that registration loses nothing.
void fil_espelhar_ordem(const char *const *chaves,
                        const char *const *titulos, int n) {
  static Linha novo[FIL_MAX];
  char usado[FIL_MAX];
  int i, k = 0;
  if (!chaves || n < 1) return;
  pthread_mutex_lock(&trava);
  garantir();
  memset(usado, 0, sizeof usado);
  for (i = 0; i < n; i++) {
    // "last_session" does not even enter the map: it is player context, not a row
    // — home.c does not register it and it must not become a row of the sheet.
    int p = (chaves[i] && strcmp(chaves[i], "last_session"))
            ? achar(chaves[i]) : -1;
    if (p >= 0) usado[p] = 1;
  }
  // THE RESCUE. The title comes from the caller — the home has it at hand; without it the
  // row would show the raw key until the next registration. The slot comes from a dead
  // row with no choice, compacted out; with no dead one and no slot, it waits for
  // the next build.
  for (i = 0; i < n; i++) {
    int v;
    if (!chaves[i] || !strcmp(chaves[i], "last_session") ||
        achar(chaves[i]) >= 0) continue;
    if (nLinhas < FIL_MAX) {
      v = nLinhas++;
    } else {
      // Truly dead and NEVER seen in this session: a collection that only builds
      // late has vista=1 and naHome=0 in this round — without the !vista the rescue
      // stole its registration on the first partial publication of the home.
      for (v = 0; v < nLinhas; v++)
        if (!usado[v] && !linhas[v].vista && !linhas[v].oculta &&
            linhas[v].tipo == FIL_TIPO_AUTO && linhas[v].tam == FIL_TAM_PADRAO)
          break;
      if (v >= nLinhas) continue;
      memmove(linhas + v, linhas + v + 1,
              sizeof(Linha) * (size_t)(nLinhas - v - 1));
      nLinhas--;
      memset(usado, 0, sizeof usado);
      for (k = 0; k < n; k++) {
        int p = (chaves[k] && strcmp(chaves[k], "last_session"))
                ? achar(chaves[k]) : -1;
        if (p >= 0) usado[p] = 1;
      }
      v = nLinhas++;
    }
    memset(&linhas[v], 0, sizeof linhas[v]);
    snprintf(linhas[v].chave, FIL_CHAVE, "%s", chaves[i]);
    if (titulos && titulos[i])
      snprintf(linhas[v].titulo, FIL_TITULO, "%s", titulos[i]);
    linhas[v].tam = FIL_TAM_PADRAO;
    linhas[v].itens = -1;
    linhas[v].vista = 1;
    usado[v] = 1;
    registroSujo = 1;
  }
  for (i = 0; i < nLinhas; i++) linhas[i].naHome = usado[i] ? 1 : 0;
  if (ordemLocal) {
    // The order is the person's: DO NOT REORDER. The rescue above already puts the new key
    // at the end, which is where fil_unir would place it on the home.
    pthread_mutex_unlock(&trava);
    return;
  }
  if (nLinhas > 0) {
    // ONLY REORDERS WHAT THE SCREEN KNOWS, within the positions they already
    // occupy — whoever it did not mention stays exactly where it was. It is what
    // keeps a half-built home from demoting the collection that has not arrived yet.
    int slots[FIL_MAX], m = 0;
    char posto[FIL_MAX];
    k = 0;
    for (i = 0; i < nLinhas && m < FIL_MAX; i++)
      if (usado[i]) slots[m++] = i;
    memcpy(novo, linhas, sizeof(Linha) * (size_t)nLinhas);
    memset(posto, 0, sizeof posto);
    for (i = 0; i < n && k < m; i++) {
      int p = (chaves[i] && strcmp(chaves[i], "last_session"))
              ? achar(chaves[i]) : -1;
      if (p >= 0 && !posto[p]) { posto[p] = 1; novo[slots[k++]] = linhas[p]; }
    }
    memcpy(linhas, novo, sizeof(Linha) * (size_t)nLinhas);
  }
  pthread_mutex_unlock(&trava);
}

int fil_mover(int i, int direcao) {
  int j, ret = i;
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) {
    int dir = direcao > 0 ? 1 : -1;
    // A HIDDEN ROW IS TRANSPARENT: moving jumps over it and swaps with the
    // next ON one. The previous rule skipped whoever was NOT ON THE HOME
    // (naHome), and that broke the sheet in two tabs: the "Na Home" (On the Home) tab lists the
    // ON ones, and a just-added ON row (or one in the queue) still has naHome=0
    // until the home rebuilds — the move jumped over it, or
    // found no neighbor at all and got stuck ("I click the row and it gets stuck and
    // doesn't move, sometimes it moves only one"). In the tab, the visible neighbor is the next
    // ON one; it is also what the home understands, because it is the first N
    // ON ones in order.
    j = i + dir;
    while (j >= 0 && j < nLinhas && linhas[j].oculta) j += dir;
    if (j >= 0 && j < nLinhas) {
      Linha t = linhas[i]; linhas[i] = linhas[j]; linhas[j] = t;
      // From the first move on, the local order EXISTS and starts to beat
      // the account's. Before that the file only stores on/off and shape, and the
      // order stays the web app's — which is right for whoever never
      // touched it here.
      ordemLocal = 1;
      gravar();
      ret = j;
    }
  }
  pthread_mutex_unlock(&trava);
  return ret;
}

int fil_trocar_posicoes(int i, int j) {
  pthread_mutex_lock(&trava);
  garantir();
  if (i >= 0 && i < nLinhas && j >= 0 && j < nLinhas && i != j &&
      fil_origem_de(linhas[i].chave) != FIL_ORIGEM_APP &&
      fil_origem_de(linhas[j].chave) != FIL_ORIGEM_APP) {
    Linha t = linhas[i]; linhas[i] = linhas[j]; linhas[j] = t;
    ordemLocal = 1;
    gravar();
    i = j;
  }
  pthread_mutex_unlock(&trava);
  return i;
}

// A row's GROUP: the name of the addon that declared it, or "" for the app's fixed ones.
// Two rows with the same addon form a block, and the whole block moves
// together. See the comment on fil_registrar about the addon field.
// A row's "group" for the purposes of move-as-a-block: it is not just the name of the
// addon. App rows have an empty addon and so do COLLECTIONS — by the raw name the
// three things would become a single block, and moving a collection would drag
// "Continuar assistindo" along. So the group follows the key's ORIGIN:
// all the app's are one block, all the collections are another, and each addon is
// its own block — the same sections the Settings sheet draws.
static const char *grupoDe(int i) {
  static char app[] = "\x01" "app", col[] = "\x01" "col", vazio[] = "";
  int o;
  if (i < 0 || i >= nLinhas) return vazio;
  o = fil_origem_de(linhas[i].chave);
  if (o == FIL_ORIGEM_APP)      return app;
  if (o == FIL_ORIGEM_COLECAO)  return col;
  return linhas[i].addon;
}

// Extent of the block that contains row `i`: walks backward and forward
// while the addon is the same. Returns [ini, fim] inclusive.
static void blocoDe(int i, int *ini, int *fim) {
  const char *addon = grupoDe(i);
  int a = i, b = i;
  for (; a > 0 && !strcmp(grupoDe(a - 1), addon); a--) {}
  for (; b < nLinhas - 1 && !strcmp(grupoDe(b + 1), addon); b++) {}
  *ini = a; *fim = b;
}

// Moves an addon's whole BLOCK up or down, swapping with the whole
// neighboring block (which may have several rows). Returns the new index
// of row `i` within the block, or `i` if it could not move.
//
// A GHOST BLOCK IS NOT WORTH A SWAP. A block entirely off the home (addon that left,
// catalog not yet built) swapped with a live block changed the sheet without
// changing the home — the same defect as fil_mover, one layer up. A live block
// jumps over as many ghost blocks as are in the way until the next live one;
// a ghost block swaps with the direct neighbor, live or not — its order
// only counts among the ghosts.
int fil_mover_grupo(int i, int direcao) {
  int ret = i;
  pthread_mutex_lock(&trava);
  garantir();
  if (i >= 0 && i < nLinhas) {
    int ini, fim, vIni, vFim, b, q, meuVivo = 0;
    blocoDe(i, &ini, &fim);
    // Same rule as fil_mover: a "live" block is a block with some ON row.
    for (q = ini; q <= fim; q++) if (!linhas[q].oculta) { meuVivo = 1; break; }
    if (direcao > 0) {
      b = fim + 1;
      if (b >= nLinhas) goto sair;
      blocoDe(b, &vIni, &vFim);
      while (meuVivo) {
        int vivo = 0;
        for (q = vIni; q <= vFim; q++) if (!linhas[q].oculta) { vivo = 1; break; }
        if (vivo) break;
        b = vFim + 1;
        if (b >= nLinhas) goto sair;
        blocoDe(b, &vIni, &vFim);
      }
      // Rotates [me][what I jumped over][neighbor] -> [middle][neighbor][me].
      { int tamMeu = fim - ini + 1, tamMeio = vFim - fim;
        static Linha tmp[FIL_MAX];
        memcpy(tmp, linhas + ini, sizeof(Linha) * (size_t)tamMeu);
        memmove(linhas + ini, linhas + fim + 1, sizeof(Linha) * (size_t)tamMeio);
        memcpy(linhas + ini + tamMeio, tmp, sizeof(Linha) * (size_t)tamMeu);
        ordemLocal = 1; gravar();
        ret = ini + tamMeio + (i - ini); }
    } else {
      b = ini - 1;
      if (b < 0) goto sair;
      blocoDe(b, &vIni, &vFim);
      while (meuVivo) {
        int vivo = 0;
        for (q = vIni; q <= vFim; q++) if (!linhas[q].oculta) { vivo = 1; break; }
        if (vivo) break;
        b = vIni - 1;
        if (b < 0) goto sair;
        blocoDe(b, &vIni, &vFim);
      }
      // Rotates [neighbor][what I passed under][me] -> [me][neighbor][middle].
      { int tamMeu = fim - ini + 1, tamMeio = ini - vIni;
        static Linha tmp[FIL_MAX];
        memcpy(tmp, linhas + ini, sizeof(Linha) * (size_t)tamMeu);
        memmove(linhas + vIni + tamMeu, linhas + vIni,
                sizeof(Linha) * (size_t)tamMeio);
        memcpy(linhas + vIni, tmp, sizeof(Linha) * (size_t)tamMeu);
        ordemLocal = 1; gravar();
        ret = vIni + (i - ini); }
    }
  }
sair:
  pthread_mutex_unlock(&trava);
  return ret;
}

// ------------------------------------------------------------------ consulta

int fil_oculta(const char *chave) {
  int i, v = 0;
  if (!chave || !chave[0]) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) v = linhas[i].oculta;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_eh_trakt(const char *chave) {
  return chave && !strncmp(chave, FIL_TRAKT_PREFIXO, sizeof FIL_TRAKT_PREFIXO - 1);
}

int fil_opcional(const char *chave) {
  return fil_eh_trakt(chave) || (chave && !strcmp(chave, FIL_AGENDA_CHAVE));
}

int fil_ligada_local(const char *chave) {
  int i, v = 0;
  if (!chave || !chave[0]) return 0;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) v = !linhas[i].oculta && linhas[i].ligadaLocal;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_tipo(const char *chave) {
  int i, v = FIL_TIPO_AUTO;
  if (!chave || !chave[0]) return FIL_TIPO_AUTO;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) v = linhas[i].tipo;
  pthread_mutex_unlock(&trava);
  return v;
}

float fil_escala(const char *chave) {
  int i;
  float v = 1.0f;
  if (!chave || !chave[0]) return 1.0f;
  pthread_mutex_lock(&trava);
  garantir();
  i = achar(chave);
  if (i >= 0) v = fil_tam_escala(linhas[i].tam);
  pthread_mutex_unlock(&trava);
  return v;
}

unsigned fil_revisao(void) {
  unsigned v;
  pthread_mutex_lock(&trava);
  garantir();
  v = revisao;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_tem_ordem(void) {
  int v;
  pthread_mutex_lock(&trava);
  garantir();
  v = ordemLocal && nLinhas > 0;
  pthread_mutex_unlock(&trava);
  return v;
}

int fil_unir(const char *const *chaves, int n, int *saida, int max) {
  int q = 0, i, j;
  char usado[FIL_MAX * 8];
  if (!chaves || !saida || n < 1) return 0;
  if (n > (int)sizeof usado) n = (int)sizeof usado;
  pthread_mutex_lock(&trava);
  garantir();
  memset(usado, 0, (size_t)n);
  if (ordemLocal) {
    for (i = 0; i < nLinhas; i++)
      for (j = 0; j < n && q < max; j++)
        if (!usado[j] && chaves[j] && !strcmp(chaves[j], linhas[i].chave)) {
          saida[q++] = j; usado[j] = 1; break;
        }
  }
  // WHAT THE LOCAL CHOICE DOES NOT KNOW IS NOT LOST: it goes to the end, in the order in
  // which it already was (which is the account's, applied before this point). Same rule and
  // same reason as catordem_unir — without this loop, a catalog installed after
  // the local order was saved would vanish from the home.
  for (j = 0; j < n && q < max; j++) if (!usado[j]) saida[q++] = j;
  pthread_mutex_unlock(&trava);
  return q;
}

void fil_esquecer(void) {
  pthread_mutex_lock(&trava);
  nLinhas = 0;
  ordemLocal = 0;
  limite = FIL_LIMITE_PADRAO;
  carregado = 1;   // do not re-read the file of whoever left
  memset(linhas, 0, sizeof linhas);
  gravar();
  pthread_mutex_unlock(&trava);
}

#ifdef FIL_TESTE
// Test seam: esquecer() MUST NOT re-read the file (it erased the one of whoever
// left), but the full-table test needs truly "dead" rows —
// loaded from disk, with vista=0, which is what the rescue looks for.
void fil_teste_recarregar(void) { carregado = 0; }
// Clears the "seen in this session" mark of ONE row. The full-table eviction
// can only remove whoever was not seen, and in a test they have all just been
// registered — without this seam the path the C9 defect took cannot be exercised
// (old rows, read from disk, with vista=0).
void fil_teste_esquecer_vista(int i) {
  if (i >= 0 && i < nLinhas) linhas[i].vista = 0;
}
#endif

// SORTS THE LIST BY ADDON: first the app's fixed rows, then collections, then
// the catalogs grouped by addon name. Within each addon the relative order
// is preserved — the function is a stable sort.
//
// The person calls this when the list is mixed up and they want to see "what is from
// Xperience together". Since it changes the order, `ordemLocal` becomes 1 — the sort is
// their choice, not a side effect.
void fil_ordenar_por_addon(void) {
  static Linha novo[FIL_MAX];
  int i, k = 0;
  pthread_mutex_lock(&trava);
  garantir();
  // Step 1: app and collection first, in the order they already are.
  for (i = 0; i < nLinhas; i++)
    if (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO)
      novo[k++] = linhas[i];
  // Step 2: catalogs grouped by addon, in order of first appearance.
  { char vistos[FIL_MAX][48]; int nV = 0;
    for (i = 0; i < nLinhas; i++) {
      const char *a = linhas[i].addon;
      int j;
      if (fil_origem_de(linhas[i].chave) != FIL_ORIGEM_CATALOGO) continue;
      for (j = 0; j < nV; j++) if (!strcmp(vistos[j], a)) break;
      if (j < nV) continue;   // addon has already had its turn
      if (nV < FIL_MAX) snprintf(vistos[nV], 48, "%s", a);
      nV++;
      for (j = i; j < nLinhas; j++)
        if (fil_origem_de(linhas[j].chave) == FIL_ORIGEM_CATALOGO &&
            !strcmp(linhas[j].addon, a))
          novo[k++] = linhas[j];
    }
  }
  memcpy(linhas, novo, sizeof(Linha) * (size_t)k);
  nLinhas = k;
  ordemLocal = 1;
  gravar();
  pthread_mutex_unlock(&trava);
}
