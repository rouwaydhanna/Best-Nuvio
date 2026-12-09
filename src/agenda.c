#include "agenda.h"
#include "dados.h"
#include "perfis.h"
#include "catalogo.h"
#include "progresso.h"
#include "descoberta.h"
#include "idioma.h"
#include "rede.h"
#include "js.h"
#include "trakt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

// ---------------------------------------------------------------------------
// STATE
//
// Two files per profile, for the same reason as fileirasui-p<N>.txt: on a
// living-room TV one person's calendar is not another's, and the reminder
// even less so. Profile <= 0 (nobody has chosen yet) uses the name without a suffix.
//
//   agenda-p<N>.txt     CACHE of what TMDB said. Re-obtainable: losing it only
//                       costs one request. That is why it goes through dados_gravar_leve.
//   lembretes-p<N>.txt  THE OWNER'S INTENT. Not re-obtainable from anywhere —
//                       it goes through dados_gravar, the atomic one, like the session.
// ---------------------------------------------------------------------------
#define AG_CACHE_MAX 320

typedef struct {
  char imdb[24];
  char titulo[160];
  char poster[512];
  int  situacao;
  int  temporada, episodio;
  char nomeEp[120];
  char dataProx[12];
  char dataUlt[12];
  long long visto;        // time(NULL) do registro; 0 = nunca
  // The five from the same /tv/<id> body. See the note in agenda.h: they came in
  // because the Agenda screen needed more than title and day, and they came for free.
  char sinopse[400];
  char tipoEp[24];
  char rede[64];
  int  duracao;
  int  temporadas;
  // First genre of the series (TMDB genres[0].name or Cinemeta genres[0]). It
  // only shows on screen when the CATALOG does not have the item — the series
  // that came from progress or from a reminder and that, without this, was left
  // with an empty support line. Last field of the TSV line, per the gravarCache rule.
  char genero[48];
  // Season/episode of the LAST aired episode (dataUlt), for the Home's "New
  // episode" tag: with only the date, "did you watch it?" has no answer.
  // Appended after genero in the TSV line; older lines read 0 (unknown).
  int  ultT, ultE;
  // AIRING INSTANT of the next episode (UTC seconds), from Trakt's first_aired,
  // and the S/E it belongs to: valid only while temporada/episodio still match,
  // so a date that moved on (another source, the title page) never keeps a stale
  // time. estreiaT = -1: asked Trakt, it had no instant. TSV fields 19-21.
  long long estreia;
  int  estreiaT, estreiaE;
  // MOVIE record (fields 22-23): filme = 1, lanc = AgLanc of dataProx (or
  // AG_LANC_EM_CARTAZ with no dataProx). dataUlt = the latest release that passed.
  int  filme, lanc;
} AgReg;

static AgReg cache[AG_CACHE_MAX];
static int   nCache;
static int   cacheSujo;

// Reminder: the title, the date that was in effect when the owner asked, and
// whether the notice for that date has already been given. The date travels
// along on purpose — when TMDB postpones the episode, the reminder stays valid
// and "avisado" (notified) is zeroed because the date changed. Without it, a
// postponement would notify on the old day and never again.
typedef struct { char imdb[24]; char data[12]; int avisado; } AgLembrete;
#define AG_LEMB_MAX 120
static AgLembrete lembretes[AG_LEMB_MAX];
static int nLembretes;

static AgItem lista[AG_MAX];
static int    nLista;
// EVERYTHING FOLLOWED, before the Schedule's filter (ended shows, movies with
// no release to come). The lookup thread and the bell read this one, so an
// ended show is still refreshed (a revival) and its finale still rings.
static AgItem segue[AG_MAX];
static int    nSegue;

static int perfilCarregado = -1;
static char hojeForcado[12];
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static int fioVivo;

// ---------------------------------------------------------------------------
// datas
// ---------------------------------------------------------------------------
static int ehIso(const char *s) {
  int i;
  if (!s || strlen(s) < 10) return 0;
  for (i = 0; i < 10; i++) {
    if (i == 4 || i == 7) { if (s[i] != '-') return 0; }
    else if (s[i] < '0' || s[i] > '9') return 0;
  }
  return 1;
}

// Days since 1970-01-01 by the civil formula (Howard Hinnant). It does NOT use
// mktime on purpose: mktime interprets the date in the DEVICE's time zone, and
// on a TV the time zone is usually wrong — "premieres today" would become
// "premieres tomorrow" because of a badly configured -03:00. Here the
// computation is purely calendar, which is what a premiere date is.
static long diasCivis(int a, int m, int d) {
  long y = a;
  long era, yoe, doy, doe;
  y -= m <= 2;
  era = (y >= 0 ? y : y - 399) / 400;
  yoe = y - era * 400;                                    // [0, 399]
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;   // [0, 365]
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;            // [0, 146096]
  return era * 146097 + doe - 719468;
}

static long diasDeIso(const char *s) {
  int a, m, d;
  if (!ehIso(s)) return 0;
  a = (s[0]-'0')*1000 + (s[1]-'0')*100 + (s[2]-'0')*10 + (s[3]-'0');
  m = (s[5]-'0')*10 + (s[6]-'0');
  d = (s[8]-'0')*10 + (s[9]-'0');
  if (m < 1 || m > 12 || d < 1 || d > 31) return 0;
  return diasCivis(a, m, d);
}

void agenda_definir_hoje(const char *iso) {
  if (iso && ehIso(iso)) snprintf(hojeForcado, sizeof hojeForcado, "%.10s", iso);
  else hojeForcado[0] = 0;
}

const char *agenda_hoje(void) {
  static char hoje[12];
  static time_t ultimo;
  time_t agora;
  struct tm tmv;
  if (hojeForcado[0]) return hojeForcado;
  agora = time(NULL);
  // ONE CONVERSION PER SECOND. The Agenda screen calls agenda_dias/agenda_quando
  // dozens of times per frame and each one went through localtime_r, which in
  // the TV's libc looks up the time zone on every call; the day does not change
  // within the same second.
  if (agora == ultimo && hoje[0]) return hoje;
  ultimo = agora;
  // localtime is right HERE and only here: "today" for whoever is looking at the
  // TV is the day on its clock. The comparison between two dates is already civil (diasDeIso).
  if (!localtime_r(&agora, &tmv)) { hoje[0] = 0; return hoje; }
  snprintf(hoje, sizeof hoje, "%04d-%02d-%02d",
           tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
  return hoje;
}

int agenda_dias(const char *iso) {
  long a, b;
  if (!ehIso(iso)) return AG_SEM_DATA;
  a = diasDeIso(iso);
  b = diasDeIso(agenda_hoje());
  if (!a || !b) return AG_SEM_DATA;
  return (int)(a - b);
}

void agenda_quando(const char *iso, char *dst, size_t tam) {
  int d;
  if (!dst || !tam) return;
  dst[0] = 0;
  d = agenda_dias(iso);
  if (d == AG_SEM_DATA) return;
  // Near = a word; far = the full date. The cutoff at 7 days is the same as the
  // web's episode panel: within the week the day of the week does not help on a
  // TV (nobody checks the calendar), the COUNT does.
  if (d == 0)      snprintf(dst, tam, "%s", i18n("hoje"));
  else if (d == 1) snprintf(dst, tam, "%s", i18n("amanhã"));
  else if (d > 1 && d <= 7) snprintf(dst, tam, i18n("em %d dias"), d);
  else if (d == -1) snprintf(dst, tam, "%s", i18n("ontem"));
  // Full date — the SAME function as the rest of the app (descoberta.c), which
  // already translates the month and the word order. There is no second date
  // formatter here on purpose: two diverge, and they diverge silently.
  else desc_data_extenso(iso, dst, tam);
}

// ---------------------------------------------------------------------------
// the calendar pieces
//
// The timeline draws the day as a large numeral, the month as a section header
// and the day of the week as support. They are three cuts of the SAME date, and
// they live here for the reason agenda_quando already records: a second date
// formatter diverges, and it diverges silently.
// ---------------------------------------------------------------------------
int agenda_dia(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[8] - '0') * 10 + (iso[9] - '0');
}
int agenda_mes(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[5] - '0') * 10 + (iso[6] - '0');
}
int agenda_ano(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[0]-'0')*1000 + (iso[1]-'0')*100 + (iso[2]-'0')*10 + (iso[3]-'0');
}

int agenda_semana(const char *iso) {
  long d;
  if (!ehIso(iso)) return -1;
  d = diasDeIso(iso);
  if (!d) return -1;
  // 1970-01-01 was a THURSDAY (4, counting Sunday = 0). C's negative remainder
  // forces the "+ 7" before the second modulo — without it a date before 1970
  // would return a negative index and read outside the table of names.
  return (int)(((d % 7) + 4 + 7) % 7);
}

const char *agenda_mes_nome(int mes) {
  // THE SAME as desc_data_extenso, byte for byte: the translation table already
  // has these keys and a second list here would be the one that gets left behind.
  static const char *MES[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  if (mes < 1 || mes > 12) return "";
  return MES[mes - 1];
}

const char *agenda_semana_nome(int dia) {
  // ABBREVIATED on purpose: the full name does not fit under the day numeral and,
  // on the timeline, the day of the week is support — whoever looks for "when"
  // has already read "em 3 dias" (in 3 days) next to it.
  // The "\xc3\xa1" of "s\xc3\xa1b" closes in its OWN string: in C the hexadecimal escape is
  // greedy and "\xc3\xa1b" would be read as ONE character 0xA1B, not as "\xc3\xa1" plus 'b'.
  static const char *SEM[7] = { "dom", "seg", "ter", "qua", "qui", "sex", ("s\xc3\xa1" "b") };
  if (dia < 0 || dia > 6) return "";
  return SEM[dia];
}

void agenda_falta(const char *iso, char *dst, size_t tam) {
  int d;
  if (!dst || !tam) return;
  dst[0] = 0;
  d = agenda_dias(iso);
  if (d == AG_SEM_DATA || d < 0) return;
  if (d == 0)      { snprintf(dst, tam, "%s", i18n("hoje")); return; }
  if (d == 1)      { snprintf(dst, tam, "%s", i18n("amanh\xc3\xa3")); return; }
  // Under two weeks in days: "em 1 semanas" (in 1 weeks) read as a typo.
  if (d < 14)      { snprintf(dst, tam, i18n("em %d dias"), d); return; }
  // ROUNDS DOWN, and the exact date is drawn next to it in the numeral: what this
  // phrase does is give the SCALE of the wait from afar ("weeks" versus
  // "months"), not replace the day. Rounding to the nearest would make
  // "in 2 months" appear over a 45-day numeral, which reads as an error.
  if (d < 56)      { snprintf(dst, tam, i18n("em %d semanas"), d / 7); return; }
  { int m = d / 30;
    if (m < 2) m = 2;
    snprintf(dst, tam, i18n("em %d meses"), m); }
}

int agenda_marco(const AgItem *it, char *dst, size_t tam) {
  if (!dst || !tam) return 0;
  dst[0] = 0;
  if (!it || !it->tipoEp[0]) return 0;
  // TMDB's `episode_type` has four values and three of them are milestones. It is
  // NOT inferred from the episode number: a season with 8, 10 or 23 episodes has
  // no predictable "last", and a series that changes size between seasons would
  // make the inference lie precisely in the season the owner is on.
  if (!strcmp(it->tipoEp, "premiere"))
    snprintf(dst, tam, "%s", i18n("Estreia da temporada"));
  else if (!strcmp(it->tipoEp, "finale"))
    snprintf(dst, tam, "%s", i18n("Final da temporada"));
  else if (!strcmp(it->tipoEp, "mid_season"))
    snprintf(dst, tam, "%s", i18n("Volta da meia temporada"));
  else return 0;
  return 1;
}

void agenda_apoio(const AgItem *it, char *dst, size_t tam) {
  size_t u = 0;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!it) return;
  // " \xc2\xb7 " is the middle dot that the rest of the app uses as a meta separator.
  // The first piece goes in without it — always joining and then trimming the
  // start has already left an orphan separator on the left of another screen in
  // this repository.
  if (it->rede[0])
    u += (size_t)snprintf(dst + u, tam - u, "%s", it->rede);
  if (it->duracao > 0 && u + 1 < tam)
    u += (size_t)snprintf(dst + u, tam - u, "%s", u ? " \xc2\xb7 " : "");
  if (it->duracao > 0 && u < tam)
    u += (size_t)snprintf(dst + u, tam - u, i18n("%d min"), it->duracao);
  if (it->temporadas > 0 && u + 1 < tam)
    u += (size_t)snprintf(dst + u, tam - u, "%s", u ? " \xc2\xb7 " : "");
  if (it->temporadas > 0 && u < tam)
    snprintf(dst + u, tam - u,
             it->temporadas == 1 ? i18n("%d temporada") : i18n("%d temporadas"),
             it->temporadas);
}

// ---------------------------------------------------------------------------
// situacao
// ---------------------------------------------------------------------------
static int prefixoIgual(const char *s, const char *p) {
  size_t i;
  for (i = 0; p[i]; i++) {
    char a = s[i], b = p[i];
    if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
    if (a != b) return 0;
  }
  return 1;
}

AgSituacao agenda_situacao_de(const char *cru) {
  if (!cru || !cru[0]) return AG_DESCONHECIDA;
  // Both spellings: TMDB writes "Returning Series" and "Canceled"; Trakt writes
  // everything in lowercase and uses "canceled" too. "Cancelled" with two l's
  // shows up in old TMDB bodies — both go in.
  if (prefixoIgual(cru, "returning")) return AG_VOLTANDO;
  if (prefixoIgual(cru, "continuing")) return AG_VOLTANDO;   // grafia do Trakt
  if (prefixoIgual(cru, "cancel"))    return AG_CANCELADA;
  if (prefixoIgual(cru, "ended"))     return AG_ENCERRADA;
  if (prefixoIgual(cru, "in produc")) return AG_PRODUCAO;
  if (prefixoIgual(cru, "post produc")) return AG_PRODUCAO;   // filmes
  if (prefixoIgual(cru, "planned"))   return AG_PRODUCAO;
  if (prefixoIgual(cru, "upcoming"))  return AG_PRODUCAO;
  if (prefixoIgual(cru, "pilot"))     return AG_PRODUCAO;
  return AG_DESCONHECIDA;
}

// ---------------------------------------------------------------------------
// arquivos
// ---------------------------------------------------------------------------
static const char *arquivo(const char *base) {
  static char nome[64];
  int p = perfis_ativo();
  if (p <= 0) { snprintf(nome, sizeof nome, "%s.txt", base); return nome; }
  snprintf(nome, sizeof nome, "%s-p%d.txt", base, p);
  return nome;
}

// TSV field: tab and line break become a space. A title with a tab inside
// splits the line in two and the next file reads garbage.
static void limpo(char *dst, size_t tam, const char *s) {
  size_t i = 0;
  if (!tam) return;
  if (!s) { dst[0] = 0; return; }
  for (; s[i] && i + 1 < tam; i++)
    dst[i] = (s[i] == '\t' || s[i] == '\n' || s[i] == '\r') ? ' ' : s[i];
  dst[i] = 0;
}

// Next field of the line, up to the tab. Returns the pointer to after the
// separator, or NULL at the end of the line.
static const char *campo(const char *p, char *dst, size_t tam) {
  size_t i = 0;
  if (!tam) return NULL;
  if (!p) { dst[0] = 0; return NULL; }
  while (p[i] && p[i] != '\t' && p[i] != '\n') i++;
  { size_t n = i < tam - 1 ? i : tam - 1;
    memcpy(dst, p, n); dst[n] = 0; }
  if (p[i] == '\t') return p + i + 1;
  return NULL;
}

// THE NEW FIELDS GO AT THE END OF THE LINE, and that is not tidiness: `campo()`
// returns NULL when the line ends and the following readers receive "" without
// error. An agenda-p<N>.txt written by the previous version is still read — it
// loses the synopsis and gets it back on the thread's next pass. Inserting in
// the MIDDLE would silently shift all the following fields, and the symptom
// would be a date in place of the episode name.
#define AG_LINHA_BYTES 1600

static void gravarCache(void) {
  char *txt;
  size_t cap = (size_t)nCache * AG_LINHA_BYTES + 64, usado = 0;
  int i;
  if (!cacheSujo) return;
  txt = malloc(cap);
  if (!txt) return;
  txt[0] = 0;
  for (i = 0; i < nCache; i++) {
    char t[160], po[512], ne[120], si[400], re[64], ge[48];
    limpo(t, sizeof t, cache[i].titulo);
    limpo(po, sizeof po, cache[i].poster);
    limpo(ne, sizeof ne, cache[i].nomeEp);
    limpo(si, sizeof si, cache[i].sinopse);
    limpo(re, sizeof re, cache[i].rede);
    limpo(ge, sizeof ge, cache[i].genero);
    usado += (size_t)snprintf(txt + usado, cap - usado,
                              "%s\t%s\t%s\t%d\t%d\t%d\t%s\t%s\t%s\t%lld"
                              "\t%s\t%s\t%s\t%d\t%d\t%s\t%d\t%d"
                              "\t%lld\t%d\t%d\t%d\t%d\n",
                              cache[i].imdb, t, po, cache[i].situacao,
                              cache[i].temporada, cache[i].episodio, ne,
                              cache[i].dataProx, cache[i].dataUlt,
                              cache[i].visto,
                              si, cache[i].tipoEp, re,
                              cache[i].duracao, cache[i].temporadas, ge,
                              cache[i].ultT, cache[i].ultE,
                              cache[i].estreia, cache[i].estreiaT, cache[i].estreiaE,
                              cache[i].filme, cache[i].lanc);
    if (usado + AG_LINHA_BYTES >= cap) break;
  }
  dados_gravar_leve(arquivo("agenda"), txt);
  free(txt);
  cacheSujo = 0;
}

static void lerCache(void) {
  char *s = dados_ler(arquivo("agenda"));
  const char *p;
  nCache = 0;
  if (!s) return;
  p = s;
  while (*p && nCache < AG_CACHE_MAX) {
    AgReg r;
    char n[24];
    const char *q = p;
    memset(&r, 0, sizeof r);
    q = campo(q, r.imdb, sizeof r.imdb);
    q = campo(q, r.titulo, sizeof r.titulo);
    q = campo(q, r.poster, sizeof r.poster);
    q = campo(q, n, sizeof n); r.situacao = atoi(n);
    q = campo(q, n, sizeof n); r.temporada = atoi(n);
    q = campo(q, n, sizeof n); r.episodio = atoi(n);
    q = campo(q, r.nomeEp, sizeof r.nomeEp);
    q = campo(q, r.dataProx, sizeof r.dataProx);
    q = campo(q, r.dataUlt, sizeof r.dataUlt);
    q = campo(q, n, sizeof n); r.visto = atoll(n);
    q = campo(q, r.sinopse, sizeof r.sinopse);
    q = campo(q, r.tipoEp, sizeof r.tipoEp);
    q = campo(q, r.rede, sizeof r.rede);
    q = campo(q, n, sizeof n); r.duracao = atoi(n);
    q = campo(q, n, sizeof n); r.temporadas = atoi(n);
    q = campo(q, r.genero, sizeof r.genero);
    q = campo(q, n, sizeof n); r.ultT = atoi(n);
    q = campo(q, n, sizeof n); r.ultE = atoi(n);
    q = campo(q, n, sizeof n); r.estreia = atoll(n);
    q = campo(q, n, sizeof n); r.estreiaT = atoi(n);
    q = campo(q, n, sizeof n); r.estreiaE = atoi(n);
    q = campo(q, n, sizeof n); r.filme = atoi(n);
    q = campo(q, n, sizeof n); r.lanc = atoi(n);
    (void)q;
    if (r.imdb[0]) cache[nCache++] = r;
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(s);
}

static void gravarLembretes(void) {
  char txt[AG_LEMB_MAX * 48 + 8];
  size_t usado = 0;
  int i;
  txt[0] = 0;
  for (i = 0; i < nLembretes; i++)
    usado += (size_t)snprintf(txt + usado, sizeof txt - usado, "%s\t%s\t%d\n",
                              lembretes[i].imdb, lembretes[i].data,
                              lembretes[i].avisado);
  dados_gravar(arquivo("lembretes"), txt);
}

static void lerLembretes(void) {
  char *s = dados_ler(arquivo("lembretes"));
  const char *p;
  nLembretes = 0;
  if (!s) return;
  p = s;
  while (*p && nLembretes < AG_LEMB_MAX) {
    AgLembrete l;
    char n[16];
    const char *q = p;
    memset(&l, 0, sizeof l);
    q = campo(q, l.imdb, sizeof l.imdb);
    q = campo(q, l.data, sizeof l.data);
    if (q) { campo(q, n, sizeof n); l.avisado = atoi(n); }
    if (l.imdb[0]) lembretes[nLembretes++] = l;
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(s);
}

void agenda_iniciar(void) {
  int p = perfis_ativo();
  if (p == perfilCarregado) return;
  pthread_mutex_lock(&trava);
  cacheSujo = 0;
  perfilCarregado = p;
  lerCache();
  lerLembretes();
  pthread_mutex_unlock(&trava);
  nLista = 0; nSegue = 0;
}

void agenda_esquecer(void) {
  int p;
  pthread_mutex_lock(&trava);
  nCache = 0; nLembretes = 0; nLista = 0; nSegue = 0; cacheSujo = 0;
  dados_apagar("agenda.txt");
  dados_apagar("lembretes.txt");
  for (p = 1; p <= 8; p++) {
    char nome[48];
    snprintf(nome, sizeof nome, "agenda-p%d.txt", p);    dados_apagar(nome);
    snprintf(nome, sizeof nome, "lembretes-p%d.txt", p); dados_apagar(nome);
  }
  perfilCarregado = -1;
  pthread_mutex_unlock(&trava);
}

// ---------------------------------------------------------------------------
// registro
// ---------------------------------------------------------------------------
static AgReg *acharTrancado(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return NULL;
  for (i = 0; i < nCache; i++)
    if (!strcmp(cache[i].imdb, imdb)) return &cache[i];
  return NULL;
}

// The id the app uses for an episode is composite ("tt123:4:9"). The agenda
// record is the SERIES' — cut at the first ':'.
static void serieDe(char *dst, size_t tam, const char *imdb) {
  size_t i = 0;
  if (!tam) return;
  if (!imdb) { dst[0] = 0; return; }
  while (imdb[i] && imdb[i] != ':' && i + 1 < tam) { dst[i] = imdb[i]; i++; }
  dst[i] = 0;
}

// The record for `id`, created when missing. Call with the lock held.
static AgReg *obterTrancado(const char *id) {
  AgReg *r = acharTrancado(id);
  if (r) return r;
  if (nCache >= AG_CACHE_MAX) {
    // Cap hit: discard the OLDEST record, which is the one that costs least to
    // fetch again. Without this rule the cache froze at the first full state
    // and new series never got in.
    int i, pior = 0;
    for (i = 1; i < nCache; i++)
      if (cache[i].visto < cache[pior].visto) pior = i;
    r = &cache[pior];
  } else {
    r = &cache[nCache++];
  }
  memset(r, 0, sizeof *r);
  snprintf(r->imdb, sizeof r->imdb, "%s", id);
  return r;
}

void agenda_registrar(const char *imdb, const char *titulo, const char *poster,
                      const char *statusCru, int temporada, int episodio,
                      const char *nomeEp, const char *dataProx,
                      const char *dataUlt) {
  char id[24];
  AgReg *r;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  r = obterTrancado(id);
  // An empty field does NOT erase what was already there: the detail parse may
  // arrive without a poster (the series came from Trakt) and the calendar would
  // lose the art it already had.
  if (titulo && titulo[0]) snprintf(r->titulo, sizeof r->titulo, "%s", titulo);
  if (poster && poster[0]) snprintf(r->poster, sizeof r->poster, "%s", poster);
  if (statusCru && statusCru[0]) r->situacao = (int)agenda_situacao_de(statusCru);
  // The next-episode block comes whole or not at all: when TMDB returns
  // next_episode_to_air = null the series STOPPED having a next one (it aired,
  // or ended), and keeping the old date is exactly the lie this module exists
  // not to tell.
  if (dataProx && ehIso(dataProx)) {
    snprintf(r->dataProx, sizeof r->dataProx, "%.10s", dataProx);
    r->temporada = temporada; r->episodio = episodio;
    if (nomeEp) snprintf(r->nomeEp, sizeof r->nomeEp, "%s", nomeEp);
  } else if (statusCru && statusCru[0]) {
    r->dataProx[0] = 0; r->nomeEp[0] = 0;
    r->temporada = 0; r->episodio = 0;
  }
  if (dataUlt && ehIso(dataUlt)) snprintf(r->dataUlt, sizeof r->dataUlt, "%.10s", dataUlt);
  r->visto = (long long)time(NULL);
  cacheSujo = 1;
  { // Postponement: if the reminder's date changed, the notice for that day is no
    // longer valid and goes back to being pending.
    int i;
    for (i = 0; i < nLembretes; i++)
      if (!strcmp(lembretes[i].imdb, id) &&
          strcmp(lembretes[i].data, r->dataProx)) {
        snprintf(lembretes[i].data, sizeof lembretes[i].data, "%s", r->dataProx);
        lembretes[i].avisado = 0;
      }
  }
  gravarCache();
  pthread_mutex_unlock(&trava);
}

void agenda_registrar_extra(const char *imdb, const char *sinopse,
                            const char *tipoEp, const char *rede,
                            const char *genero, int duracao, int temporadas) {
  char id[24];
  AgReg *r;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  // WITHOUT CREATING A RECORD. These fields are support: if agenda_registrar has
  // not passed through here yet, there is no date or status, and an agenda row
  // with a network and a runtime but no day is nothing the screen knows how to draw.
  if (!r) { pthread_mutex_unlock(&trava); return; }
  if (sinopse && sinopse[0]) snprintf(r->sinopse, sizeof r->sinopse, "%s", sinopse);
  if (tipoEp && tipoEp[0])   snprintf(r->tipoEp, sizeof r->tipoEp, "%s", tipoEp);
  if (rede && rede[0])       snprintf(r->rede, sizeof r->rede, "%s", rede);
  if (genero && genero[0])   snprintf(r->genero, sizeof r->genero, "%s", genero);
  if (duracao > 0)    r->duracao = duracao;
  if (temporadas > 0) r->temporadas = temporadas;
  cacheSujo = 1;
  gravarCache();
  pthread_mutex_unlock(&trava);
}

const AgItem *agenda_registro(const char *imdb) {
  static AgItem it;
  char id[24];
  AgReg *r;
  serieDe(id, sizeof id, imdb);
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  if (!r) { pthread_mutex_unlock(&trava); return NULL; }
  memset(&it, 0, sizeof it);
  snprintf(it.imdb, sizeof it.imdb, "%s", r->imdb);
  snprintf(it.titulo, sizeof it.titulo, "%s", r->titulo);
  snprintf(it.poster, sizeof it.poster, "%s", r->poster);
  it.situacao = r->situacao;
  it.temporada = r->temporada; it.episodio = r->episodio;
  snprintf(it.nomeEp, sizeof it.nomeEp, "%s", r->nomeEp);
  snprintf(it.dataProx, sizeof it.dataProx, "%s", r->dataProx);
  snprintf(it.dataUlt, sizeof it.dataUlt, "%s", r->dataUlt);
  snprintf(it.sinopse, sizeof it.sinopse, "%s", r->sinopse);
  snprintf(it.tipoEp, sizeof it.tipoEp, "%s", r->tipoEp);
  snprintf(it.rede, sizeof it.rede, "%s", r->rede);
  snprintf(it.genero, sizeof it.genero, "%s", r->genero);
  it.duracao = r->duracao; it.temporadas = r->temporadas;
  if (r->estreia > 0 && r->estreiaT == r->temporada && r->estreiaE == r->episodio)
    it.estreia = r->estreia;
  it.filme = r->filme; it.lanc = r->lanc;
  it.conhecido = 1;
  pthread_mutex_unlock(&trava);
  it.lembrete = agenda_lembrete(id);
  return &it;
}

// ---------------------------------------------------------------------------
// title page phrase
// ---------------------------------------------------------------------------
int agenda_frase(const char *imdb, char *dst, size_t tam) {
  const AgItem *r;
  char quando[64];
  if (!dst || !tam) return 0;
  dst[0] = 0;
  r = agenda_registro(imdb);
  if (!r) return 0;

  // A followed MOVIE: its next release, or "in theaters" while no streaming
  // date is out. A movie that is out everywhere says nothing.
  if (r->filme) {
    int d = r->dataProx[0] ? agenda_dias(r->dataProx) : AG_SEM_DATA;
    if (d != AG_SEM_DATA && d >= 0 &&
        (r->lanc == AG_LANC_CINEMA || r->lanc == AG_LANC_DIGITAL)) {
      agenda_quando(r->dataProx, quando, sizeof quando);
      if (!quando[0]) return 0;
      snprintf(dst, tam, r->lanc == AG_LANC_CINEMA ? i18n("Nos cinemas · %s")
                                                   : i18n("No streaming · %s"), quando);
      return 1;
    }
    if (r->lanc == AG_LANC_EM_CARTAZ) {
      snprintf(dst, tam, "%s", i18n("Nos cinemas · streaming sem data"));
      return 1;
    }
    return 0;
  }

  if (r->dataProx[0]) {
    int d = agenda_dias(r->dataProx);
    agenda_quando(r->dataProx, quando, sizeof quando);
    if (d == AG_SEM_DATA || !quando[0]) return 0;
    if (r->temporada > 0 && r->episodio > 0) {
      // The T/E is translated too: in English the abbreviation is S/E. Same rule as
      // the "Retomar T2E3" (Resume S2E3) label on the primary button (detail.c).
      if (d < 0) snprintf(dst, tam, i18n("T%dE%d foi ao ar em %s"),
                          r->temporada, r->episodio, quando);
      else snprintf(dst, tam, i18n("Próximo episódio T%dE%d · %s"),
                    r->temporada, r->episodio, quando);
    } else {
      snprintf(dst, tam, i18n("Próximo episódio · %s"), quando);
    }
    return 1;
  }

  // No date. There is only something to say when the STATUS is known — and then
  // the phrase is about the series having ended, never an invented date.
  switch (r->situacao) {
    case AG_ENCERRADA:
      if (r->dataUlt[0]) {
        agenda_quando(r->dataUlt, quando, sizeof quando);
        snprintf(dst, tam, i18n("Série encerrada · último episódio em %s"), quando);
      } else snprintf(dst, tam, "%s", i18n("Série encerrada"));
      return 1;
    case AG_CANCELADA:
      if (r->dataUlt[0]) {
        agenda_quando(r->dataUlt, quando, sizeof quando);
        snprintf(dst, tam, i18n("Série cancelada · último episódio em %s"), quando);
      } else snprintf(dst, tam, "%s", i18n("Série cancelada"));
      return 1;
    case AG_VOLTANDO:
      snprintf(dst, tam, "%s", i18n("Sem data anunciada para o próximo episódio"));
      return 1;
    case AG_PRODUCAO:
      snprintf(dst, tam, "%s", i18n("Em produção · sem data anunciada"));
      return 1;
    default:
      return 0;
  }
}

// ---------------------------------------------------------------------------
// lembretes
// ---------------------------------------------------------------------------
int agenda_lembrete(const char *imdb) {
  char id[24];
  int i, tem = 0;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < nLembretes; i++)
    if (!strcmp(lembretes[i].imdb, id)) { tem = 1; break; }
  pthread_mutex_unlock(&trava);
  return tem;
}

int agenda_pode_lembrar(const char *imdb) {
  const AgItem *r = agenda_registro(imdb);
  int d;
  if (!r || !r->dataProx[0]) return 0;
  d = agenda_dias(r->dataProx);
  return d != AG_SEM_DATA && d >= 0;
}

int agenda_alternar_lembrete(const char *imdb) {
  char id[24];
  int i, achou = -1, novo = 0;
  const AgItem *r;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return 0;
  r = agenda_registro(imdb);
  pthread_mutex_lock(&trava);
  for (i = 0; i < nLembretes; i++)
    if (!strcmp(lembretes[i].imdb, id)) { achou = i; break; }
  if (achou >= 0) {
    lembretes[achou] = lembretes[--nLembretes];
    novo = 0;
  } else if (r && r->dataProx[0] && nLembretes < AG_LEMB_MAX) {
    AgLembrete *l = &lembretes[nLembretes++];
    memset(l, 0, sizeof *l);
    snprintf(l->imdb, sizeof l->imdb, "%s", id);
    snprintf(l->data, sizeof l->data, "%s", r->dataProx);
    novo = 1;
  }
  gravarLembretes();
  pthread_mutex_unlock(&trava);
  return novo;
}

void agenda_marcar_avisado(const char *imdb) {
  char id[24];
  int i;
  serieDe(id, sizeof id, imdb);
  pthread_mutex_lock(&trava);
  for (i = 0; i < nLembretes; i++)
    if (!strcmp(lembretes[i].imdb, id)) { lembretes[i].avisado = 1; break; }
  gravarLembretes();
  pthread_mutex_unlock(&trava);
}

int agenda_devidos(const AgItem **saida, int max) {
  int i, n = 0;
  for (i = 0; i < nSegue && n < max; i++) {
    int d;
    if (!segue[i].lembrete || !segue[i].dataProx[0]) continue;
    { int j, avisado = 0;
      pthread_mutex_lock(&trava);
      for (j = 0; j < nLembretes; j++)
        if (!strcmp(lembretes[j].imdb, segue[i].imdb)) { avisado = lembretes[j].avisado; break; }
      pthread_mutex_unlock(&trava);
      if (avisado) continue; }
    d = agenda_dias(segue[i].dataProx);
    if (d == AG_SEM_DATA || d > 0) continue;
    saida[n++] = &segue[i];
  }
  return n;
}

int agenda_estreias(const AgItem **saida, const char **quando, int max, int dias) {
  int i, n = 0;
  for (i = 0; i < nSegue && n < max; i++) {
    const char *iso = NULL;
    int d;
    if (segue[i].lembrete || segue[i].filme) continue;
    d = segue[i].dataProx[0] ? agenda_dias(segue[i].dataProx) : AG_SEM_DATA;
    if (d != AG_SEM_DATA && d <= 0 && d >= -dias) iso = segue[i].dataProx;
    else if (segue[i].dataUlt[0]) {
      d = agenda_dias(segue[i].dataUlt);
      if (d != AG_SEM_DATA && d <= 0 && d >= -dias) iso = segue[i].dataUlt;
    }
    if (!iso) continue;
    saida[n] = &segue[i];
    quando[n] = iso;
    n++;
  }
  return n;
}

// ---------------------------------------------------------------------------
// montagem do calendario
// ---------------------------------------------------------------------------
static int ehSerieCat(const CatItem *ci) {
  return ci && (!strcmp(ci->tipo, "series") || ci->nTemporadas > 0);
}

static int jaSegue(const char *imdb) {
  int i;
  for (i = 0; i < nSegue; i++) if (!strcmp(segue[i].imdb, imdb)) return 1;
  return 0;
}

// Calendar order, and it is the whole screen:
//   1. what has a date, from nearest to furthest — including the ones that
//      already aired TODAY (d == 0), which are the reason the reminder exists;
//   2. what has no date, grouped by status (returning, in production,
//      unknown, ended, canceled) and then by title.
// A date that has passed does not go in: a calendar that shows yesterday is a history.
static int chaveOrdem(const AgItem *a) {
  if (a->dataProx[0]) {
    int d = agenda_dias(a->dataProx);
    if (d != AG_SEM_DATA && d >= 0) return d;
  }
  switch (a->situacao) {
    case AG_VOLTANDO:     return 100000;
    case AG_PRODUCAO:     return 100001;
    case AG_DESCONHECIDA: return 100002;
    case AG_ENCERRADA:    return 100003;
    case AG_CANCELADA:    return 100004;
  }
  return 100005;
}

// filme: 1 movie, 0 series, -1 = whatever the record says (a reminder).
// comecou: this source proves the owner STARTED the show (Continue watching,
// local progress, Trakt history) — a watchlist entry doesn't.
static void poe(const char *imdb, const char *titulo, const char *poster, int filme,
                int comecou) {
  AgItem *it;
  const AgItem *r;
  char id[24];
  int i;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  for (i = 0; i < nSegue; i++)
    if (!strcmp(segue[i].imdb, id)) { if (comecou) segue[i].comecou = 1; return; }
  if (nSegue >= AG_MAX) return;
  it = &segue[nSegue++];
  memset(it, 0, sizeof *it);
  it->filme = filme > 0;
  it->comecou = comecou;
  snprintf(it->imdb, sizeof it->imdb, "%s", id);
  if (titulo) snprintf(it->titulo, sizeof it->titulo, "%s", titulo);
  if (poster) snprintf(it->poster, sizeof it->poster, "%s", poster);
  r = agenda_registro(id);
  if (r) {
    it->situacao = r->situacao;
    it->temporada = r->temporada; it->episodio = r->episodio;
    snprintf(it->nomeEp, sizeof it->nomeEp, "%s", r->nomeEp);
    snprintf(it->dataProx, sizeof it->dataProx, "%s", r->dataProx);
    snprintf(it->dataUlt, sizeof it->dataUlt, "%s", r->dataUlt);
    snprintf(it->sinopse, sizeof it->sinopse, "%s", r->sinopse);
    snprintf(it->tipoEp, sizeof it->tipoEp, "%s", r->tipoEp);
    snprintf(it->rede, sizeof it->rede, "%s", r->rede);
    snprintf(it->genero, sizeof it->genero, "%s", r->genero);
    it->duracao = r->duracao; it->temporadas = r->temporadas;
    it->estreia = r->estreia;
    it->conhecido = 1;
    if (filme < 0) it->filme = r->filme;
    it->lanc = r->lanc;
    // The cache is what has the good title when the catalog has not published yet —
    // it is the first-startup case, in which the screen opens before discovery.
    if (!it->titulo[0] && r->titulo[0])
      snprintf(it->titulo, sizeof it->titulo, "%s", r->titulo);
    if (!it->poster[0] && r->poster[0])
      snprintf(it->poster, sizeof it->poster, "%s", r->poster);
  }
  it->lembrete = agenda_lembrete(id);
}

// Bumped only when what the list SAYS changes: agenda_montar runs every frame
// on the Home (agendaviso), and a counter of calls would rebuild the Home rows
// every frame. Today's date is in the hash so the Schedule row rolls at midnight.
static unsigned revLista, hashLista;
unsigned agenda_lista_revisao(void) { return revLista; }
static void hashMais(unsigned *h, const void *p, size_t n) {
  const unsigned char *b = (const unsigned char *)p;
  while (n--) *h = (*h ^ *b++) * 16777619u;
}

// WHAT THE SCHEDULE SHOWS of everything followed (Roro, 12/08/2026: "it
// shouldn't contain ended shows. Why would I need that in my schedule?" and
// "shows marked No date that I don't think will ever get a date").
//   - anything with a date still to come, always;
//   - a MOVIE only with a release to come, in theaters now (streaming date not
//     out yet) or still in production;
//   - ENDED / CANCELED series: no (they stay in `segue`, see above);
//   - "Returning" with no date: only while its last episode is under two years
//     old. TMDB keeps abandoned shows "Returning Series" for years; a real gap
//     between seasons is rarely longer (and a show actually being made says
//     "In Production", which always stays);
//   - unknown status: only while being looked up, or with an episode in the
//     last year.
#define AG_VOLTANDO_DIAS 730
#define AG_DESCONHECIDA_DIAS 365
#define AG_TRAKT_VISTAS 100
static int vistasCarregando;

// STARTED AND CAUGHT UP (Roro, 12/09: "if I am not up to date or haven't
// watched a single episode of a show then it's not relevant to show the next
// episode"). With Trakt: every aired episode watched — or the only unwatched
// ones are the latest drop (aired in the last 7 days, at most 3), so tonight's
// episode doesn't vanish from the Schedule the moment it airs. Without Trakt:
// started on this TV or in Continue watching. 0 = not known yet.
// -1 = waiting for Trakt's answer.
#define AG_EM_DIA_DIAS 7
static int emDia(const AgItem *it) {
  if (trakt_ativo()) {
    int a = 0, f = 0, r = trakt_serie_progresso(it->imdb, &a, &f);
    if (r == 1) return 1;
    if (r == 2) {
      int du = it->dataUlt[0] ? agenda_dias(it->dataUlt) : AG_SEM_DATA;
      return du != AG_SEM_DATA && du <= 0 && du >= -AG_EM_DIA_DIAS && a - f <= 3;
    }
    return r == 0 ? -1 : 0;
  }
  return it->comecou;
}

static int visivelSituacao(const AgItem *it) {
  int d = it->dataProx[0] ? agenda_dias(it->dataProx) : AG_SEM_DATA;
  int du = it->dataUlt[0] ? agenda_dias(it->dataUlt) : AG_SEM_DATA;
  if (d != AG_SEM_DATA && d >= 0) return 1;
  if (it->filme)
    return it->lanc == AG_LANC_EM_CARTAZ ||
           (it->situacao == AG_PRODUCAO && !it->dataUlt[0]);
  switch (it->situacao) {
    case AG_ENCERRADA:
    case AG_CANCELADA: return 0;
    case AG_PRODUCAO:  return 1;
    case AG_VOLTANDO:  return du == AG_SEM_DATA || du >= -AG_VOLTANDO_DIAS;
    default:
      return !it->conhecido || (du != AG_SEM_DATA && du >= -AG_DESCONHECIDA_DIAS);
  }
}

static int visivel(const AgItem *it) {
  if (!visivelSituacao(it)) return 0;
  // A reminder is the owner's explicit ask: it stays. Movies have no "caught up".
  if (it->filme || it->lembrete) return 1;
  return emDia(it) == 1;
}

int agenda_montar(void) {
  int i, n;
  nSegue = 0;

  // 1. The SINGLE "want to watch" mark (local saved + Trakt watchlist +
  //    account library). See salvos.h: there is ONE read destination.
  n = cat_n();
  for (i = 0; i < n && nSegue < AG_MAX; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci || !ci->naLista || !ehSerieCat(ci) || !ci->imdb[0]) continue;
    poe(ci->imdb, ci->titulo, ci->poster, 0, 0);
  }

  // 1b. The series in Continue watching / Up next. With Trakt (or the Nuvio
  //     account) as the source, what the owner watches on other devices has
  //     no local progress record, and those shows were missing here — Roro's
  //     Schedule row stayed empty on 1.5.76.
  { int r, nf = cat_n_fileiras();
    for (r = 0; r < nf && nSegue < AG_MAX; r++) {
      const CatFileira *cf = cat_fileira(r);
      int c;
      if (!cf || strcmp(cf->chave, "continue_watching")) continue;
      for (c = 0; c < cf->n && nSegue < AG_MAX; c++) {
        const CatItem *ci = cat_item(cf->ini + c);
        if (!ci || !ci->imdb[0] || !ehSerieCat(ci)) continue;
        poe(ci->imdb, ci->titulo, ci->poster, 0, 1);
      }
    } }

  // 1c. EVERY SHOW WATCHED ON TRAKT in the last three years (Roro, 12/09:
  //     Blue Eye Samurai, season 1 fully marked watched, only appeared after
  //     adding it to a Trakt list; Continue watching leaves out a show whose
  //     next episode has no date or is more than a week away, and that was the
  //     only door for Trakt history). Most recent first, at most AG_TRAKT_VISTAS.
  vistasCarregando = 0;
  if (trakt_ativo()) {
    static char ids[AG_TRAKT_VISTAS][24];
    int q = trakt_series_vistas(ids, AG_TRAKT_VISTAS, 3 * 365), k;
    if (q < 0) vistasCarregando = 1;
    for (k = 0; k < q && nSegue < AG_MAX; k++) {
      int idc = cat_indice_por_imdb(ids[k]);
      const CatItem *ci = idc >= 0 ? cat_item(idc) : NULL;
      poe(ids[k], ci ? ci->titulo : NULL, ci ? ci->poster : NULL, 0, 1);
    }
  }

  // 2. What the owner is WATCHING: progress stored in the active profile. Someone
  //    in the middle of season 3 follows the series without ever having pressed "+".
  { ProgRegistro regs[PROG_MAX];
    int q = prog_ler(regs, PROG_MAX), k;
    for (k = 0; k < q && nSegue < AG_MAX; k++) {
      int idc;
      const CatItem *ci;
      if (strcmp(regs[k].tipo, "series") && regs[k].temporada <= 0) continue;
      if (!regs[k].contentId[0]) continue;
      idc = cat_indice_por_imdb(regs[k].contentId);
      ci = idc >= 0 ? cat_item(idc) : NULL;
      poe(regs[k].contentId, ci ? ci->titulo : NULL, ci ? ci->poster : NULL, 0, 1);
    } }

  // 3. Series that only the CACHE knows (the catalog has not published yet, or
  //    the title left the list but the reminder remains). A reminder that
  //    disappears from the screen without the owner turning it off is worse
  //    than one extra row.
  { char ids[AG_LEMB_MAX][24];
    int k, q;
    pthread_mutex_lock(&trava);
    q = nLembretes;
    for (k = 0; k < q; k++) snprintf(ids[k], sizeof ids[k], "%s", lembretes[k].imdb);
    pthread_mutex_unlock(&trava);
    for (k = 0; k < q && nSegue < AG_MAX; k++) poe(ids[k], NULL, NULL, -1, 0); }

  // 4. MOVIES on the watchlist, last: a long watchlist must not push followed
  //    series out of the AG_MAX slots.
  for (i = 0; i < n && nSegue < AG_MAX; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci || !ci->naLista || ehSerieCat(ci) || !ci->imdb[0]) continue;
    if (strcmp(ci->tipo, "movie")) continue;
    poe(ci->imdb, ci->titulo, ci->poster, 1, 0);
  }

  nLista = 0;
  for (i = 0; i < nSegue; i++)
    if (visivel(&segue[i])) lista[nLista++] = segue[i];

  // Sorts by straight insertion: the list has dozens of items and it happens once
  // per screen opening.
  for (i = 1; i < nLista; i++) {
    AgItem chave = lista[i];
    int ck = chaveOrdem(&chave), j = i - 1;
    while (j >= 0) {
      int cj = chaveOrdem(&lista[j]);
      if (cj < ck || (cj == ck && strcmp(lista[j].titulo, chave.titulo) <= 0)) break;
      lista[j + 1] = lista[j];
      j--;
    }
    lista[j + 1] = chave;
  }
  { unsigned h = 2166136261u;
    const char *hj = agenda_hoje();
    hashMais(&h, hj, strlen(hj));
    for (i = 0; i < nLista; i++) {
      hashMais(&h, lista[i].imdb, strlen(lista[i].imdb));
      hashMais(&h, lista[i].dataProx, strlen(lista[i].dataProx));
      hashMais(&h, lista[i].titulo, strlen(lista[i].titulo));
      hashMais(&h, lista[i].poster, strlen(lista[i].poster));
      hashMais(&h, &lista[i].estreia, sizeof lista[i].estreia);
      hashMais(&h, &lista[i].temporada, sizeof lista[i].temporada);
      hashMais(&h, &lista[i].episodio, sizeof lista[i].episodio);
      hashMais(&h, &lista[i].lanc, sizeof lista[i].lanc);
    }
    // The followed set too: the lookup loop in app.c re-runs on a revision,
    // and a new watchlist movie (hidden until looked up) must start one.
    for (i = 0; i < nSegue; i++) hashMais(&h, segue[i].imdb, strlen(segue[i].imdb));
    if (h != hashLista || !revLista) { hashLista = h; revLista++; } }
  return nLista;
}

int agenda_n(void) { return nLista; }
const AgItem *agenda_lista(int i) {
  return (i >= 0 && i < nLista) ? &lista[i] : NULL;
}

// ---------------------------------------------------------------------------
// BACKGROUND UPDATE — this module's only network request
//
// One lookup per FOLLOWED series whose record is missing or older than 12 h.
// This IS a new request: without it the calendar would only know the series the
// owner opened on the title screen. The cost is proportional to the list of
// those followed, not to the catalog, and it happens when the Agenda screen
// opens — not at startup.
//
// A SINGLE, sequential thread on purpose: they are dozens of short requests and
// the TV has a modest network stack; firing them all together is what has
// already brought discovery down on an old device.
//
// THE THREE SOURCES (09/22/2026, report from the owner's Samsung: "lots of
// titles with no image and with 'TV show', and it isn't mapping the dates").
// Until now the thread only talked to TMDB and returned immediately without the
// key — and the TMDB setting comes OFF for whoever arrives from the web app
// (descoberta.c). Result: every series that was not in the catalog was left
// with the fallback name ("TV Show" in English, the i18n of "Serie" in
// agendaui.c), a gray rectangle and no date. Now:
//
//   1. TMDB /tv/<id>, with a key. It is the richest (network, status,
//      episode_type with the milestone, seasons) and it keeps being in charge
//      when it exists.
//   2. Trakt /shows/<imdb>/next_episode and /last_episode ?extended=full, with
//      Trakt linked. Gives season/number/title/overview/runtime/episode_type
//      and `first_aired`. 204 = there is no episode — and that IS an answer
//      (the series has no next one), different from a network failure. MEASURED
//      on 09/22/2026 with the application key: tt10986410 next -> 200 (T4E8,
//      first_aired 2026-09-23T01:00Z), tt0944947 next -> 204.
//   3. Cinemeta /meta/series/<imdb>.json, with no key and no account — the same
//      host that descoberta.c already uses, open CORS on Tizen. Gives name,
//      poster, status ("Continuing"/"Ended"), genres, runtime ("57 min") and
//      videos[] with season/episode/released. MEASURED on 09/22/2026:
//      tt10986410 has T4E8 on 2026-09-23T08:00Z; tt7631058 has T3E1..E4 all on
//      2026-11-11.
//
// Each following one only FILLS IN what the previous left empty. With TMDB
// answering nothing else is requested (it brings everything); without it,
// Trakt decides the dates and Cinemeta completes name, poster, status and
// genre — which the episode Trakt does not bring. Without Trakt, Cinemeta
// alone decides everything: ONE request per series.
// ---------------------------------------------------------------------------
#define AG_VALIDADE_S (12 * 3600)
#define AG_REDE_S 15

// The next episode's airing instant (see AgReg.estreia). Thread-safe.
static void registrarEstreia(const char *imdb, long long inst, int t, int e) {
  char id[24];
  AgReg *r;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  if (r && (r->estreia != inst || r->estreiaT != t || r->estreiaE != e)) {
    r->estreia = inst; r->estreiaT = t; r->estreiaE = e; cacheSujo = 1;
    gravarCache();
  }
  pthread_mutex_unlock(&trava);
}

// How long a record stays fresh. 12 h for anything that can still move; an
// ENDED show is only checked weekly (for a revival), and a movie that is out
// everywhere every two weeks — a long watchlist would otherwise cost a lookup
// per movie twice a day for nothing.
static long long validade(const AgReg *r) {
  if (r->filme) {
    if (r->dataProx[0]) {
      int d = agenda_dias(r->dataProx);
      return (d != AG_SEM_DATA && d > 14) ? 3 * 24 * 3600 : AG_VALIDADE_S;
    }
    if (r->lanc == AG_LANC_EM_CARTAZ || r->situacao == AG_PRODUCAO) return AG_VALIDADE_S;
    return 14 * 24 * 3600;
  }
  if (!r->dataProx[0] && (r->situacao == AG_ENCERRADA || r->situacao == AG_CANCELADA))
    return 7 * 24 * 3600;
  return AG_VALIDADE_S;
}

static int precisaBuscar(const char *imdb) {
  AgReg *r;
  int precisa;
  pthread_mutex_lock(&trava);
  r = acharTrancado(imdb);
  precisa = !r || (long long)time(NULL) - r->visto > validade(r);
  // Records cached before the last episode's NUMBER was kept (ultT == 0): one
  // early refresh when that episode is recent, so the Home's "New episode" tag
  // doesn't wait out the 12 h validity.
  if (r && !precisa && !r->filme && !r->ultT && r->dataUlt[0]) {
    int d = agenda_dias(r->dataUlt);
    if (d != AG_SEM_DATA && d <= 0 && d >= -14) precisa = 1;
  }
  // Records cached before the airing TIME was kept: one early refresh for an
  // episode in the next 14 days, so the Home's Schedule row gets its times
  // without waiting out the 12 h. estreiaT -1 = Trakt was asked and had none.
  if (r && !precisa && !r->filme && !r->estreiaT && r->dataProx[0] && r->temporada > 0 &&
      trakt_ativo()) {
    int d = agenda_dias(r->dataProx);
    if (d != AG_SEM_DATA && d >= 0 && d <= 14) precisa = 1;
  }
  pthread_mutex_unlock(&trava);
  return precisa;
}

static AgBaixar baixarTeste;
void agenda_rede_teste(AgBaixar f) { baixarTeste = f; }

// GET with the code. Returns the body only for 2xx: 4xx/5xx become NULL as in
// rede_baixar, but the caller still sees the code — and Trakt's 204 ("there is
// no next one") is the only response in this module that is information with no body.
static char *baixar(const char *url, const char *const *cab, int *st) {
  int s = 0;
  char *c = baixarTeste ? baixarTeste(url, AG_REDE_S, cab, &s)
                        : rede_baixar_st(url, AG_REDE_S, cab, &s);
  if (st) *st = s;
  if (c && (s < 200 || s >= 300)) { free(c); c = NULL; }
  return c;
}

// What the sources gathered for ONE series, before going to the cache. Same
// fields as AgReg; `prox`/`ult` = some source has already ASSERTED the
// next/last episode (including "there is none"), and the following ones no
// longer touch it.
typedef struct {
  char titulo[160], poster[512], status[32];
  int  temp, ep;
  char nomeEp[120], dataProx[16], dataUlt[16];
  char sinopse[400], tipoEp[24], rede[64], genero[48];
  int  duracao, temporadas;
  int  ultT, ultE;
  long long estreia;       // UTC seconds of the next episode; 0 = no instant
  int  estreiaT, estreiaE, estreiaPedida;
  int  prox, ult;
  const char *fonte;       // quem decidiu o proximo; NULL = ninguem
  // Movies: first theatrical and first digital release day (ISO), and whether
  // the source KNOWS about digital releases at all (TMDB release_dates, Trakt
  // releases). Without it "in theaters, no streaming date" can't be said.
  char cinema[16], digital[16];
  int  sabeDigital;
} AgBusca;

static void copiaSeVazio(char *dst, size_t tam, const char *src) {
  if (!dst[0] && src && src[0]) snprintf(dst, tam, "%s", src);
}

// --- 1. TMDB ----------------------------------------------------------------
//
// Reads status / next_episode_to_air / last_episode_to_air from a /tv/<id> body.
// Same shape as the parse in extras.c — whoever changes one must look at the other.
// THE WHOLE BODY, and not just the date.
//
// Until this revision this parse read four fields and discarded the rest — and
// the rest is exactly what the Agenda screen was missing: the episode synopsis,
// whether it is a premiere or season finale, how long it runs, which network
// it airs on and how many seasons the series has. All of that was already
// inside the SAME body, which this module's thread had already paid for.
// Reading more costs no request; the alternative was to ask for news or a
// quote from an API this app does not have.
// Returns 1 when the body brought `status` or a date — it is what authorizes
// the record; a TMDB error body has neither.
static int tmdbLer(AgBusca *b, const char *corpo) {
  const char *fim = corpo + strlen(corpo);
  const char *bl;
  js_texto(corpo, fim, "status", b->status, sizeof b->status);
  bl = strstr(corpo, "\"next_episode_to_air\"");
  if (bl) {
    const char *o = strchr(bl, '{');
    // `null` comes before any following '{' when there is no next one — the
    // guard is the comma/line break between the key and the object.
    const char *nulo = strstr(bl, "null");
    if (o && (!nulo || nulo > o)) {
      const char *of = js_fim(o);
      b->temp = (int)js_num(o, of, "season_number", 0.0);
      b->ep   = (int)js_num(o, of, "episode_number", 0.0);
      js_texto(o, of, "air_date", b->dataProx, sizeof b->dataProx);
      js_texto(o, of, "name", b->nomeEp, sizeof b->nomeEp);
      js_texto(o, of, "overview", b->sinopse, sizeof b->sinopse);
      js_texto(o, of, "episode_type", b->tipoEp, sizeof b->tipoEp);
      b->duracao = (int)js_num(o, of, "runtime", 0.0);
    }
  }
  bl = strstr(corpo, "\"last_episode_to_air\"");
  if (bl) {
    const char *o = strchr(bl, '{');
    const char *nulo = strstr(bl, "null");
    if (o && (!nulo || nulo > o)) {
      const char *of = js_fim(o);
      js_texto(o, of, "air_date", b->dataUlt, sizeof b->dataUlt);
      b->ultT = (int)js_num(o, of, "season_number", 0.0);
      b->ultE = (int)js_num(o, of, "episode_number", 0.0);
      // SYNOPSIS OF THE LAST only when there is no next one: the ended series and the
      // one that waited for an announcement are the two rows on the screen that
      // would be left with only the name, and what can be said of them truthfully
      // is the episode that HAS already aired.
      if (!b->sinopse[0]) js_texto(o, of, "overview", b->sinopse, sizeof b->sinopse);
      if (!b->tipoEp[0])  js_texto(o, of, "episode_type", b->tipoEp, sizeof b->tipoEp);
      if (b->duracao <= 0) b->duracao = (int)js_num(o, of, "runtime", 0.0);
    }
  }
  b->temporadas = (int)js_num(corpo, fim, "number_of_seasons", 0.0);
  // THE NETWORK is the first of networks[]. A series may have several
  // (co-production), and the first is the one TMDB treats as the main one — and
  // it is the same one that the logo row on the title screen draws first.
  // js_texto_raiz_em and not js_texto: inside the network object there is
  // "logo_path" and "origin_country" before the "name" in some bodies, and the
  // raw read would pick the wrong field if a nested "name" ever shows up.
  { const char *o = js_array(corpo, fim, "networks");
    if (o) js_texto_raiz_em(o, js_fim(o), "name", b->rede, sizeof b->rede); }
  // THE GENRE by the same path: genres[0].name, already in the language requested in the URL.
  { const char *o = js_array(corpo, fim, "genres");
    if (o && *o == '{') js_texto_raiz_em(o, js_fim(o), "name", b->genero, sizeof b->genero); }
  // `episode_run_time` is an ARRAY of integers ("[52]") and serves as a fallback
  // when the episode object does not bring its own runtime — TMDB only fills in
  // the episode's runtime after it airs, and the agenda talks about an episode
  // that has NOT aired yet.
  if (b->duracao <= 0) {
    const char *k = strstr(corpo, "\"episode_run_time\"");
    if (k) { const char *c = strchr(k, '['); if (c) b->duracao = atoi(c + 1); }
  }
  // NAME AND POSTER FROM THE BODY ITSELF (a followed series that is not in the
  // catalog): without this the Agenda drew "Serie" and a gray rectangle for a
  // series with the right season, episode and network (C9 photo, 09/21/2026).
  // `name` and `poster_path` are at the root of /tv.
  { char pp[200] = "";
    js_texto_raiz_em(corpo, fim, "name", b->titulo, sizeof b->titulo);
    js_texto_raiz_em(corpo, fim, "poster_path", pp, sizeof pp);
    if (pp[0] == '/') snprintf(b->poster, sizeof b->poster, "https://image.tmdb.org/t/p/w342%s", pp); }
  // `status` always comes in the TMDB body; it is what authorizes erasing an old
  // date in agenda_registrar. Without it nothing can be concluded.
  if (!b->status[0] && !b->dataProx[0]) return 0;
  b->prox = b->ult = 1;
  b->fonte = "tmdb";
  return 1;
}

static int tmdbBuscar(AgBusca *b, const char *imdb, long idT, const char *chave) {
  char url[400];
  char *corpo;
  int ok;
  if (idT <= 0) {
    // Same path as extras.c: the TMDB id only exists in the catalog after
    // enrichment, and /find resolves by IMDb with no translation in between.
    snprintf(url, sizeof url,
             "https://api.themoviedb.org/3/find/%s?api_key=%s"
             "&external_source=imdb_id", imdb, chave);
    corpo = baixar(url, NULL, NULL);
    if (corpo) {
      const char *v = js_array(corpo, NULL, "tv_results");
      if (v) idT = (long)js_num(v, js_fim(v), "id", 0.0);
      free(corpo);
    }
    if (idT <= 0) return 0;
  }
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/tv/%ld?api_key=%s&language=%s",
           idT, chave, desc_tmdb_idioma());
  corpo = baixar(url, NULL, NULL);
  if (!corpo) return 0;
  ok = tmdbLer(b, corpo);
  free(corpo);
  return ok;
}

// --- 2. TRAKT ---------------------------------------------------------------
//
// `first_aired` is a UTC INSTANT ("2026-09-23T01:00:00.000Z" is the night of the
// 22nd in New York and 10 pm on the 22nd in Brasilia). The date the Agenda draws
// is the DAY ON THE TV'S CLOCK — the same localtime as agenda_hoje(), otherwise
// tonight's episode would show up as "tomorrow". Cutting the first 10
// characters would be the day in Greenwich, wrong for all of Brazil after 9 pm.
static void diaLocalDeUtc(const char *iso, char *dst, size_t tam) {
  long long ms = js_ms_iso(iso);
  time_t t;
  struct tm tmv;
  dst[0] = 0;
  if (ms <= 0) return;
  t = (time_t)(ms / 1000);
  if (!localtime_r(&t, &tmv)) return;
  snprintf(dst, tam, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
}

// Trakt's `episode_type` has seven values; agenda_marco knows TMDB's three.
// "mid_season_*" becomes "mid_season" (the return of the mid-season), any
// "*_premiere" becomes "premiere" and any "*_finale" becomes "finale".
static void tipoDoTrakt(const char *cru, char *dst, size_t tam) {
  dst[0] = 0;
  if (!cru[0]) return;
  if (!strncmp(cru, "mid_season", 10))   snprintf(dst, tam, "mid_season");
  else if (strstr(cru, "premiere"))      snprintf(dst, tam, "premiere");
  else if (strstr(cru, "finale"))        snprintf(dst, tam, "finale");
  else                                   snprintf(dst, tam, "%s", cru);
}

// A Trakt episode. -1 = failed (network, 4xx: nothing is concluded); 0 = 204,
// the series HAS NO such episode; 1 = read. `data` comes out as the local day.
static int traktEpisodio(const char *imdb, const char *qual, const char *const *cab,
                         int *temp, int *ep, char *nome, size_t tNome,
                         char *sinopse, size_t tSin, char *tipo, size_t tTipo,
                         int *duracao, char *data, size_t tData,
                         long long *instante) {
  char url[200], cru[40] = "", tipoCru[32] = "";
  char *c;
  int st = 0;
  const char *fim;
  snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/%s?extended=full", imdb, qual);
  c = baixar(url, cab, &st);
  if (st == 204) { free(c); return 0; }
  if (!c) return -1;
  fim = c + strlen(c);
  if (*c != '{') { free(c); return st >= 200 && st < 300 ? 0 : -1; }
  // ROOT keys: "title" and "overview" do not appear nested in this body (only
  // `ids` is an object), but js_texto_raiz_em costs the same and does not
  // depend on that remaining true.
  *temp = (int)js_num(c, fim, "season", 0.0);
  *ep   = (int)js_num(c, fim, "number", 0.0);
  if (nome)    js_texto_raiz_em(c, fim, "title", nome, tNome);
  if (sinopse) js_texto_raiz_em(c, fim, "overview", sinopse, tSin);
  js_texto_raiz_em(c, fim, "episode_type", tipoCru, sizeof tipoCru);
  if (tipo) tipoDoTrakt(tipoCru, tipo, tTipo);
  if (duracao) *duracao = (int)js_num(c, fim, "runtime", 0.0);
  js_texto_raiz_em(c, fim, "first_aired", cru, sizeof cru);
  diaLocalDeUtc(cru, data, tData);
  if (instante) { long long ms = js_ms_iso(cru); *instante = ms > 0 ? ms / 1000 : 0; }
  free(c);
  return 1;
}

static void traktBuscar(AgBusca *b, const char *imdb, const char *hoje) {
  const char *cab[3];
  char chave[160];
  int r;
  // Only with Trakt LINKED (owner's request), but with the PUBLIC headers:
  // /shows/<id>/next_episode answers with just the application key, and the
  // person's token on a 401 would trigger traktauth's renewal for a request that
  // did not even need it.
  if (!trakt_ativo() || !trakt_cabecalhos_publicos(cab, chave, sizeof chave)) return;
  if (!b->prox) {
    int t = 0, e = 0, dur = 0;
    char nome[120] = "", sin[400] = "", tipo[24] = "", data[16] = "";
    long long inst = 0;
    r = traktEpisodio(imdb, "next_episode", cab, &t, &e, nome, sizeof nome,
                      sin, sizeof sin, tipo, sizeof tipo, &dur, data, sizeof data,
                      &inst);
    if (r >= 0) { b->prox = 1; b->fonte = "trakt"; b->estreiaPedida = 1; }
    if (r == 1 && ehIso(data) && inst > 0) {
      b->estreia = inst; b->estreiaT = t; b->estreiaE = e;
    }
    // An episode WITHOUT first_aired (announced, no day) is not a date: it stays
    // "sem data anunciada" (no date announced) by status, as TMDB does with a null air_date.
    if (r == 1 && ehIso(data)) {
      b->temp = t; b->ep = e;
      snprintf(b->dataProx, sizeof b->dataProx, "%s", data);
      snprintf(b->nomeEp, sizeof b->nomeEp, "%s", nome);
      copiaSeVazio(b->sinopse, sizeof b->sinopse, sin);
      copiaSeVazio(b->tipoEp, sizeof b->tipoEp, tipo);
      if (b->duracao <= 0) b->duracao = dur;
    }
  }
  // THE AIRING TIME for the Home's Schedule row. TMDB, when it decided the next
  // episode, only has the DAY; Trakt's first_aired is the real instant. One
  // extra request, and only for an episode in the next 14 days (the row's
  // horizon), only when it is the SAME S/E TMDB named.
  if (b->prox && !b->estreiaPedida && b->dataProx[0] && b->temp > 0 && hoje) {
    long d = diasDeIso(b->dataProx) - diasDeIso(hoje);
    if (diasDeIso(hoje) && d >= -1 && d <= 14) {
      int t = 0, e = 0;
      char data[16] = "";
      long long inst = 0;
      r = traktEpisodio(imdb, "next_episode", cab, &t, &e, NULL, 0, NULL, 0,
                        NULL, 0, NULL, data, sizeof data, &inst);
      if (r >= 0) b->estreiaPedida = 1;
      if (r == 1 && inst > 0 && t == b->temp && e == b->ep) {
        b->estreia = inst; b->estreiaT = t; b->estreiaE = e;
      }
    }
  }
  if (!b->ult) {
    int t = 0, e = 0, dur = 0;
    char sin[400] = "", tipo[24] = "", data[16] = "";
    r = traktEpisodio(imdb, "last_episode", cab, &t, &e, NULL, 0,
                      sin, sizeof sin, tipo, sizeof tipo, &dur, data, sizeof data,
                      NULL);
    if (r >= 0) b->ult = 1;
    if (r == 1 && ehIso(data)) {
      snprintf(b->dataUlt, sizeof b->dataUlt, "%s", data);
      b->ultT = t; b->ultE = e;
      // Same rule as TMDB: the synopsis of the LAST only when there is no next one.
      if (!b->dataProx[0]) copiaSeVazio(b->sinopse, sizeof b->sinopse, sin);
      if (!b->dataProx[0]) copiaSeVazio(b->tipoEp, sizeof b->tipoEp, tipo);
      if (b->duracao <= 0) b->duracao = dur;
    }
  }
}

// --- 3. CINEMETA ------------------------------------------------------------
//
// `released` is a UTC instant like Trakt's, but it is NOT the airing time:
// Cinemeta puts the TVDB date at a fixed time per series (05:00Z, 08:00Z,
// 11:00Z in the 09/22 measurements). Converting to the TV's time zone would
// feign a precision the field does not have; the DAY is what it truly says, so
// it is the first 10 characters. In the Americas' time zones the result is the same.
//
// Season 0 (specials) is left out of both dates: Severance has T0E15 in
// 2025, and a behind-the-scenes special is nobody's "next episode".
// Date tie (season released all on the same day, Rings of Power T3): the next
// one is the one with the lowest season/episode.
//
// `hoje` comes from the caller, and not from agenda_dias(): this parse runs on
// the THREAD, and agenda_hoje() rewrites a static buffer once per second on the
// main thread. ISO compares by strcmp, so there is no computation to do.
static int cinemetaLer(AgBusca *b, const char *corpo, const char *hoje) {
  const char *m = strstr(corpo, "\"meta\"");
  const char *fim, *v;
  char s[160];
  int achouAlgo = 0;
  int pT = 0, pE = 0, maxT = 0;
  char pData[12] = "", pNome[120] = "", pSin[400] = "", uData[12] = "";
  int uT = 0, uE = 0;
  if (!m || !(m = strchr(m, '{'))) return 0;
  fim = js_fim(m);
  s[0] = 0;
  if (js_texto_raiz_em(m, fim, "name", s, sizeof s) && s[0]) {
    copiaSeVazio(b->titulo, sizeof b->titulo, s); achouAlgo = 1; }
  s[0] = 0;
  if (!b->poster[0] && js_texto_raiz_em(m, fim, "poster", b->poster, sizeof b->poster)) {
    // The metahub "small" becomes "medium": it is the SAME URL that the Library,
    // social and Continue already request (contalib.c, social.c, trakt.c), so
    // the poster comes out of the texture cache instead of being a second copy.
    char *k = strstr(b->poster, "/poster/small/");
    if (k) {
      char resto[512];
      snprintf(resto, sizeof resto, "%s", k + strlen("/poster/small/"));
      snprintf(k, sizeof b->poster - (size_t)(k - b->poster), "/poster/medium/%s", resto);
    }
  }
  if (!b->status[0]) js_texto_raiz_em(m, fim, "status", b->status, sizeof b->status);
  if (!b->genero[0]) {
    const char *g = js_array(m, fim, "genres");
    if (g && *g == '"') {
      size_t n = 0;
      for (g++; *g && *g != '"' && n + 1 < sizeof b->genero; g++) b->genero[n++] = *g;
      b->genero[n] = 0;
    }
  }
  if (b->duracao <= 0) {
    if (js_texto_raiz_em(m, fim, "runtime", s, sizeof s)) b->duracao = atoi(s);
  }
  for (v = js_array(m, fim, "videos"); v && v < fim; ) {
    const char *vf = js_fim(v);
    char rel[40] = "", dia[12];
    int t = (int)js_num(v, vf, "season", 0.0);
    int e = (int)js_num(v, vf, "episode", 0.0);
    if (t > maxT) maxT = t;
    js_texto_raiz_em(v, vf, "released", rel, sizeof rel);
    if (t > 0 && ehIso(rel) && ehIso(hoje)) {
      snprintf(dia, sizeof dia, "%.10s", rel);
      if (strcmp(dia, hoje) >= 0) {
        int c = pData[0] ? strcmp(dia, pData) : -1;
        if (c < 0 || (c == 0 && (t < pT || (t == pT && e < pE)))) {
          snprintf(pData, sizeof pData, "%s", dia);
          pT = t; pE = e;
          pNome[0] = 0; pSin[0] = 0;
          js_texto_raiz_em(v, vf, "name", pNome, sizeof pNome);
          js_texto_raiz_em(v, vf, "overview", pSin, sizeof pSin);
        }
      } else if (strcmp(dia, uData) > 0 ||
                 (!strcmp(dia, uData) && (t > uT || (t == uT && e > uE)))) {
        snprintf(uData, sizeof uData, "%s", dia);
        uT = t; uE = e;
      }
    }
    v = js_prox(vf);
  }
  if (b->temporadas <= 0) b->temporadas = maxT;
  // The video list is the whole grid that Cinemeta knows: none in the future in
  // it IS the assertion that there is no next one — as long as a `videos` came
  // (a body without it asserts nothing).
  if (js_array(m, fim, "videos")) {
    if (!b->prox) {
      b->prox = 1; b->fonte = "cinemeta";
      if (pData[0]) {
        snprintf(b->dataProx, sizeof b->dataProx, "%s", pData);
        b->temp = pT; b->ep = pE;
        snprintf(b->nomeEp, sizeof b->nomeEp, "%s", pNome);
        copiaSeVazio(b->sinopse, sizeof b->sinopse, pSin);
      }
    }
    if (!b->ult) {
      b->ult = 1;
      if (uData[0]) {
        snprintf(b->dataUlt, sizeof b->dataUlt, "%s", uData);
        b->ultT = uT; b->ultE = uE;
      }
    }
    achouAlgo = 1;
  }
  return achouAlgo || b->status[0];
}

static void cinemetaBuscar(AgBusca *b, const char *imdb, const char *hoje) {
  char url[160];
  char *corpo;
  snprintf(url, sizeof url, "https://v3-cinemeta.strem.io/meta/series/%s.json", imdb);
  corpo = baixar(url, NULL, NULL);
  if (!corpo) return;
  cinemetaLer(b, corpo, hoje);
  free(corpo);
}

// From AgBusca to the cache. The caller's `titulo` (the catalog's) wins over
// what the source brought. Nothing useful = nothing written: with no record,
// precisaBuscar tries again on the next opening instead of freezing an empty
// series for 12 h.
static int gravarBusca(const char *imdb, const char *titulo, const AgBusca *b) {
  if (!b->status[0] && !b->dataProx[0] && !b->dataUlt[0] &&
      !b->titulo[0] && !b->poster[0]) return 0;
  agenda_registrar(imdb, (titulo && titulo[0]) ? titulo : b->titulo,
                   b->poster[0] ? b->poster : NULL, b->status, b->temp, b->ep,
                   b->nomeEp, b->dataProx, b->dataUlt);
  agenda_registrar_extra(imdb, b->sinopse, b->tipoEp, b->rede, b->genero,
                         b->duracao, b->temporadas);
  if (b->estreiaPedida) {
    if (b->estreia > 0) registrarEstreia(imdb, b->estreia, b->estreiaT, b->estreiaE);
    else registrarEstreia(imdb, 0, -1, -1);
  }
  // -1 = "asked, the source had no number": stops precisaBuscar re-asking.
  if (b->dataUlt[0])
    agenda_registrar_ult(imdb, b->ultT > 0 ? b->ultT : -1, b->ultE > 0 ? b->ultE : -1);
  return 1;
}

// The earlier /tv parse, with the same signature: tests/agenda.c calls it with
// the TMDB fixtures.
static void lerCorpoTv(const char *imdb, const char *titulo, const char *corpo) {
  AgBusca b;
  memset(&b, 0, sizeof b);
  if (tmdbLer(&b, corpo)) gravarBusca(imdb, titulo, &b);
}

// One series, through the three sources, and the record in the cache.
static void buscarSerie(const char *imdb, const char *titulo, const char *poster,
                        long idT, const char *chave, const char *hoje) {
  AgBusca b;
  memset(&b, 0, sizeof b);
  if (chave && chave[0]) tmdbBuscar(&b, imdb, idT, chave);
  traktBuscar(&b, imdb, hoje);
  // Cinemeta comes in when the DATE is missing, or when what the screen draws is
  // missing and neither the catalog nor the previous source gave it (name,
  // poster) or the `status` that authorizes erasing an old date. With TMDB
  // answering, none of that is missing.
  if (!b.prox || !b.ult || !b.status[0] ||
      (!(titulo && titulo[0]) && !b.titulo[0]) ||
      (!(poster && poster[0]) && !b.poster[0]))
    cinemetaBuscar(&b, imdb, hoje);
  // ONE LINE PER SERIES, and it is what the Samsung's next log has to show:
  // where the date came from and what it was. `fonte=nenhuma` (source=none) =
  // all three failed (no network, or a series none of them knows).
  printf("[agenda] %s: fonte=%s prox=%s ult=%s\n", imdb,
         b.fonte ? b.fonte : "nenhuma",
         b.dataProx[0] ? b.dataProx : "nenhum",
         b.dataUlt[0] ? b.dataUlt : "nenhum");
  gravarBusca(imdb, titulo, &b);
}


// ---------------------------------------------------------------------------
// MOVIES (Roro, 12/08/2026: "the schedule only shows me upcoming shows and not
// movies"). A followed movie's "next episode" is its next RELEASE: in theaters,
// then on streaming. Same three sources, same order, each filling what the
// previous left empty.
// ---------------------------------------------------------------------------

// The country whose release dates count: the one the Discover tab uses
// (vitrine-regiao.txt), else the US — streaming addons mostly follow US dates.
static void regiaoFilmes(char out[3]) {
  char *s = dados_ler("vitrine-regiao.txt");
  out[0] = 'U'; out[1] = 'S'; out[2] = 0;
  if (s && s[0] && s[1] && s[0] != '\n') {
    out[0] = (char)(s[0] >= 'a' && s[0] <= 'z' ? s[0] - 32 : s[0]);
    out[1] = (char)(s[1] >= 'a' && s[1] <= 'z' ? s[1] - 32 : s[1]);
  }
  free(s);
}

// Keeps the EARLIEST valid ISO day in dst.
static void maisCedo(char *dst, size_t tam, const char *iso) {
  if (!iso || !ehIso(iso)) return;
  if (!dst[0] || strncmp(iso, dst, 10) < 0) snprintf(dst, tam, "%.10s", iso);
}

// /movie/<id>?append_to_response=release_dates. release_dates.results[] has
// one object per country, each with release_dates[] of {release_date, type}:
// 1 premiere, 2 limited theatrical, 3 theatrical, 4 digital, 5 physical, 6 TV.
// The region's dates win, then the US's, then the earliest anywhere.
static int tmdbFilmeLer(AgBusca *b, const char *corpo, const char *regiao) {
  const char *fim = corpo + strlen(corpo);
  char pp[200] = "", rel[40] = "";
  char cR[16] = "", dR[16] = "", cU[16] = "", dU[16] = "", cA[16] = "", dA[16] = "";
  const char *bl, *o;
  js_texto_raiz_em(corpo, fim, "status", b->status, sizeof b->status);
  js_texto_raiz_em(corpo, fim, "title", b->titulo, sizeof b->titulo);
  js_texto_raiz_em(corpo, fim, "overview", b->sinopse, sizeof b->sinopse);
  js_texto_raiz_em(corpo, fim, "poster_path", pp, sizeof pp);
  if (pp[0] == '/') snprintf(b->poster, sizeof b->poster, "https://image.tmdb.org/t/p/w342%s", pp);
  js_texto_raiz_em(corpo, fim, "release_date", rel, sizeof rel);
  b->duracao = (int)js_num(corpo, fim, "runtime", 0.0);
  { const char *g = js_array(corpo, fim, "genres");
    if (g && *g == '{') js_texto_raiz_em(g, js_fim(g), "name", b->genero, sizeof b->genero); }
  bl = strstr(corpo, "\"release_dates\"");
  o = bl ? js_array(bl, fim, "results") : NULL;
  if (o) b->sabeDigital = 1;
  for (; o && o < fim; ) {
    const char *of = js_fim(o), *d;
    char pais[8] = "";
    js_texto_raiz_em(o, of, "iso_3166_1", pais, sizeof pais);
    for (d = js_array(o, of, "release_dates"); d && d < of; ) {
      const char *df = js_fim(d);
      char dia[40] = "";
      int tipo = (int)js_num(d, df, "type", 0.0);
      js_texto_raiz_em(d, df, "release_date", dia, sizeof dia);
      if (tipo == 2 || tipo == 3) {
        if (!strcmp(pais, regiao)) maisCedo(cR, sizeof cR, dia);
        if (!strcmp(pais, "US"))   maisCedo(cU, sizeof cU, dia);
        maisCedo(cA, sizeof cA, dia);
      } else if (tipo == 4) {
        if (!strcmp(pais, regiao)) maisCedo(dR, sizeof dR, dia);
        if (!strcmp(pais, "US"))   maisCedo(dU, sizeof dU, dia);
        maisCedo(dA, sizeof dA, dia);
      }
      d = js_prox(df);
    }
    o = js_prox(of);
  }
  snprintf(b->cinema, sizeof b->cinema, "%s", cR[0] ? cR : cU[0] ? cU : cA);
  snprintf(b->digital, sizeof b->digital, "%s", dR[0] ? dR : dU[0] ? dU : dA);
  if (!b->cinema[0] && ehIso(rel)) snprintf(b->cinema, sizeof b->cinema, "%.10s", rel);
  if (!b->status[0] && !b->titulo[0]) return 0;
  b->fonte = "tmdb";
  return 1;
}

static int tmdbFilmeBuscar(AgBusca *b, const char *imdb, long idT, const char *chave,
                           const char *regiao) {
  char url[400];
  char *corpo;
  int ok;
  if (idT <= 0) {
    snprintf(url, sizeof url,
             "https://api.themoviedb.org/3/find/%s?api_key=%s"
             "&external_source=imdb_id", imdb, chave);
    corpo = baixar(url, NULL, NULL);
    if (corpo) {
      const char *v = js_array(corpo, NULL, "movie_results");
      if (v) idT = (long)js_num(v, js_fim(v), "id", 0.0);
      free(corpo);
    }
    if (idT <= 0) return 0;
  }
  snprintf(url, sizeof url,
           "https://api.themoviedb.org/3/movie/%ld?api_key=%s&language=%s"
           "&append_to_response=release_dates", idT, chave, desc_tmdb_idioma());
  corpo = baixar(url, NULL, NULL);
  if (!corpo) return 0;
  ok = tmdbFilmeLer(b, corpo, regiao);
  free(corpo);
  return ok;
}

// Trakt: /movies/<imdb>?extended=full ("released" = the US theatrical day,
// status, runtime) and /movies/<imdb>/releases/<country> with release_type
// theatrical/digital/physical.
static void traktFilmeBuscar(AgBusca *b, const char *imdb, const char *regiao) {
  const char *cab[3];
  char chave[160], url[200], pais[3];
  char *c;
  int st = 0;
  if (!trakt_ativo() || !trakt_cabecalhos_publicos(cab, chave, sizeof chave)) return;
  if (!b->status[0] || !b->cinema[0]) {
    snprintf(url, sizeof url, "https://api.trakt.tv/movies/%s?extended=full", imdb);
    c = baixar(url, cab, &st);
    if (c && *c == '{') {
      const char *fim = c + strlen(c);
      char rel[40] = "";
      if (!b->fonte) b->fonte = "trakt";
      if (!b->status[0]) js_texto_raiz_em(c, fim, "status", b->status, sizeof b->status);
      if (!b->titulo[0]) js_texto_raiz_em(c, fim, "title", b->titulo, sizeof b->titulo);
      if (!b->sinopse[0]) js_texto_raiz_em(c, fim, "overview", b->sinopse, sizeof b->sinopse);
      if (b->duracao <= 0) b->duracao = (int)js_num(c, fim, "runtime", 0.0);
      js_texto_raiz_em(c, fim, "released", rel, sizeof rel);
      if (!b->cinema[0] && ehIso(rel)) snprintf(b->cinema, sizeof b->cinema, "%.10s", rel);
    }
    free(c);
  }
  if (b->sabeDigital) return;
  pais[0] = (char)(regiao[0] + 32); pais[1] = (char)(regiao[1] + 32); pais[2] = 0;
  { int volta;
    for (volta = 0; volta < 2 && !b->sabeDigital; volta++) {
      const char *v;
      char cin[16] = "", dig[16] = "";
      if (volta == 1) { if (!strcmp(pais, "us")) break; snprintf(pais, sizeof pais, "us"); }
      snprintf(url, sizeof url, "https://api.trakt.tv/movies/%s/releases/%s", imdb, pais);
      c = baixar(url, cab, &st);
      if (!c) continue;
      for (v = js_raiz_array(c); v; ) {
        const char *vf = js_fim(v);
        char tipo[24] = "", dia[40] = "";
        js_texto_raiz_em(v, vf, "release_type", tipo, sizeof tipo);
        js_texto_raiz_em(v, vf, "release_date", dia, sizeof dia);
        if (!strcmp(tipo, "theatrical") || !strcmp(tipo, "limited")) maisCedo(cin, sizeof cin, dia);
        else if (!strcmp(tipo, "digital")) maisCedo(dig, sizeof dig, dia);
        v = js_prox(vf);
      }
      if (cin[0] || dig[0]) {
        b->sabeDigital = 1;
        if (cin[0]) snprintf(b->cinema, sizeof b->cinema, "%s", cin);
        snprintf(b->digital, sizeof b->digital, "%s", dig);
      }
      free(c);
    }
  }
}

// Cinemeta /meta/movie: name, poster, "released" (theatrical) and, sometimes,
// "dvdRelease". It doesn't know streaming dates well, so it never says
// "in theaters now".
static void cinemetaFilmeBuscar(AgBusca *b, const char *imdb) {
  char url[160], rel[40] = "", dvd[40] = "";
  char *corpo;
  const char *m, *fim;
  snprintf(url, sizeof url, "https://v3-cinemeta.strem.io/meta/movie/%s.json", imdb);
  corpo = baixar(url, NULL, NULL);
  if (!corpo) return;
  m = strstr(corpo, "\"meta\"");
  if (m && (m = strchr(m, '{'))) {
    fim = js_fim(m);
    if (!b->fonte) b->fonte = "cinemeta";
    if (!b->titulo[0]) js_texto_raiz_em(m, fim, "name", b->titulo, sizeof b->titulo);
    if (!b->poster[0]) js_texto_raiz_em(m, fim, "poster", b->poster, sizeof b->poster);
    js_texto_raiz_em(m, fim, "released", rel, sizeof rel);
    js_texto_raiz_em(m, fim, "dvdRelease", dvd, sizeof dvd);
    if (!b->cinema[0] && ehIso(rel)) snprintf(b->cinema, sizeof b->cinema, "%.10s", rel);
    if (!b->digital[0] && ehIso(dvd)) snprintf(b->digital, sizeof b->digital, "%.10s", dvd);
  }
  free(corpo);
}

// How long a theatrical run counts as "in theaters now" while no streaming
// date is out.
#define AG_EM_CARTAZ_DIAS 120

// From the two release days to what the Schedule draws. The NEAREST release
// still to come is next; the latest one that passed is dataUlt.
static void decidirFilme(const AgBusca *b, const char *hoje, char *prox, int *lanc,
                         char *ult) {
  long h = diasDeIso(hoje);
  long c = b->cinema[0] ? diasDeIso(b->cinema) : 0;
  long d = b->digital[0] ? diasDeIso(b->digital) : 0;
  prox[0] = 0; ult[0] = 0; *lanc = AG_LANC_NENHUM;
  if (c && c >= h && (!d || d < h || c <= d)) { snprintf(prox, 12, "%s", b->cinema); *lanc = AG_LANC_CINEMA; }
  else if (d && d >= h) { snprintf(prox, 12, "%s", b->digital); *lanc = AG_LANC_DIGITAL; }
  if (c && c < h) snprintf(ult, 12, "%s", b->cinema);
  if (d && d < h && (!ult[0] || strcmp(b->digital, ult) > 0)) snprintf(ult, 12, "%s", b->digital);
  if (!prox[0] && c && c < h && h - c <= AG_EM_CARTAZ_DIAS && !d && b->sabeDigital)
    *lanc = AG_LANC_EM_CARTAZ;
}

static void registrarFilme(const char *imdb, const char *titulo, const AgBusca *b,
                           const char *hoje) {
  char prox[12], ult[12];
  int lanc;
  AgReg *r;
  if (!b->fonte && !b->titulo[0] && !b->cinema[0]) return;
  decidirFilme(b, hoje, prox, &lanc, ult);
  pthread_mutex_lock(&trava);
  r = obterTrancado(imdb);
  r->filme = 1;
  if (titulo && titulo[0]) snprintf(r->titulo, sizeof r->titulo, "%s", titulo);
  else if (b->titulo[0]) snprintf(r->titulo, sizeof r->titulo, "%s", b->titulo);
  if (b->poster[0]) snprintf(r->poster, sizeof r->poster, "%s", b->poster);
  r->situacao = (int)agenda_situacao_de(b->status);
  snprintf(r->dataProx, sizeof r->dataProx, "%s", prox);
  snprintf(r->dataUlt, sizeof r->dataUlt, "%s", ult);
  r->lanc = lanc;
  r->temporada = r->episodio = 0;
  r->nomeEp[0] = 0;
  if (b->sinopse[0]) snprintf(r->sinopse, sizeof r->sinopse, "%s", b->sinopse);
  if (b->genero[0])  snprintf(r->genero, sizeof r->genero, "%s", b->genero);
  if (b->duracao > 0) r->duracao = b->duracao;
  r->visto = (long long)time(NULL);
  cacheSujo = 1;
  { // A reminder follows the release day, like a series' postponement.
    int i;
    for (i = 0; i < nLembretes; i++)
      if (!strcmp(lembretes[i].imdb, imdb) && prox[0] && strcmp(lembretes[i].data, prox)) {
        snprintf(lembretes[i].data, sizeof lembretes[i].data, "%s", prox);
        lembretes[i].avisado = 0;
      }
  }
  gravarCache();
  pthread_mutex_unlock(&trava);
}

static void buscarFilme(const char *imdb, const char *titulo, long idT,
                        const char *chave, const char *hoje, const char *regiao) {
  AgBusca b;
  char prox[12], ult[12];
  int lanc;
  memset(&b, 0, sizeof b);
  if (chave && chave[0]) tmdbFilmeBuscar(&b, imdb, idT, chave, regiao);
  traktFilmeBuscar(&b, imdb, regiao);
  if (!b.cinema[0] || !b.titulo[0] || !b.poster[0]) cinemetaFilmeBuscar(&b, imdb);
  decidirFilme(&b, hoje, prox, &lanc, ult);
  printf("[agenda] %s (filme): fonte=%s cinema=%s digital=%s -> %s %d\n", imdb,
         b.fonte ? b.fonte : "nenhuma", b.cinema[0] ? b.cinema : "-",
         b.digital[0] ? b.digital : "-", prox[0] ? prox : "sem", lanc);
  registrarFilme(imdb, titulo, &b, hoje);
}

// THE QUEUE IS COPIED ON THE MAIN THREAD, before the thread is born. Until now
// the thread read `lista` directly, and agenda_montar (main thread, on every
// alternating reminder) rewrites the same list — the copy at the start of the
// thread raced against it. fioVivo guarantees only one queue at a time, so the
// vectors can be static.
static char filaImdb[AG_MAX][24];
static char filaTit[AG_MAX][160];
static char filaPoster[AG_MAX][512];
static long filaTmdb[AG_MAX];
static int  filaFilme[AG_MAX];
static int  nFila;
static char filaHoje[12];
static char filaRegiao[3];
static int  versaoFio;

static void *fioAgenda(void *arg) {
  int i;
  // THE AGENDA USES THE TMDB KEY EVEN WITH THE "TMDB" SETTING OFF (owner's
  // decision, 09/22). The setting exists so the CATALOG does not turn into TMDB
  // for whoever came from the web app; here TMDB only enriches the list of
  // followed series — network, season milestone, next-episode date — and
  // without it half the rows were left with nothing on the Samsung. A package
  // with no key at all falls back to Trakt and Cinemeta as before.
  const char *chave = desc_chave_tmdb_reserva();
  (void)arg;
  for (i = 0; i < nFila; i++) {
    if (filaFilme[i])
      buscarFilme(filaImdb[i], filaTit[i], filaTmdb[i], chave, filaHoje, filaRegiao);
    else
      buscarSerie(filaImdb[i], filaTit[i], filaPoster[i], filaTmdb[i], chave, filaHoje);
  }
  pthread_mutex_lock(&trava);
  fioVivo = 0;
  versaoFio++;
  pthread_mutex_unlock(&trava);
  return NULL;
}

// TRIED IN THIS RUN: a series queued in the last 10 minutes is not queued
// again, and does not count as pending. A series no source knows (or no
// network) stayed "stale" forever: the Home's startup hold would wait for it
// on every launch, and each new list revision would fetch it again.
#define AG_TENTADOS 256
static struct { char imdb[24]; long long em; } tentados[AG_TENTADOS];
static int nTentados;
static int tentadoRecente(const char *imdb) {
  int i;
  long long agora = (long long)time(NULL);
  for (i = 0; i < nTentados; i++)
    if (!strcmp(tentados[i].imdb, imdb)) return agora - tentados[i].em < 600;
  return 0;
}
static void marcarTentado(const char *imdb) {
  int i;
  for (i = 0; i < nTentados; i++) if (!strcmp(tentados[i].imdb, imdb)) break;
  if (i == nTentados) {
    if (nTentados < AG_TENTADOS) nTentados++;
    else i = (int)(time(NULL) % AG_TENTADOS);
  }
  snprintf(tentados[i].imdb, sizeof tentados[i].imdb, "%s", imdb);
  tentados[i].em = (long long)time(NULL);
}

void agenda_atualizar_seguidas(void) {
  pthread_t f;
  int i;
  // WITHOUT THE KEY GUARD: Cinemeta asks for no key at all, and it was this line
  // that left the Agenda empty with the TMDB setting off. The tests do not
  // touch the network because they swap the GET for agenda_rede_teste.
  pthread_mutex_lock(&trava);
  if (fioVivo) { pthread_mutex_unlock(&trava); return; }
  pthread_mutex_unlock(&trava);
  nFila = 0;
  snprintf(filaHoje, sizeof filaHoje, "%s", agenda_hoje());
  regiaoFilmes(filaRegiao);
  for (i = 0; i < nSegue && nFila < AG_MAX; i++) {
    int idc;
    const CatItem *ci;
    if (!precisaBuscar(segue[i].imdb) || tentadoRecente(segue[i].imdb)) continue;
    marcarTentado(segue[i].imdb);
    snprintf(filaImdb[nFila], sizeof filaImdb[nFila], "%s", segue[i].imdb);
    snprintf(filaTit[nFila], sizeof filaTit[nFila], "%s", segue[i].titulo);
    snprintf(filaPoster[nFila], sizeof filaPoster[nFila], "%s", segue[i].poster);
    idc = cat_indice_por_imdb(segue[i].imdb);
    ci = idc >= 0 ? cat_item(idc) : NULL;
    filaTmdb[nFila] = ci ? ci->tmdb : 0;
    filaFilme[nFila] = segue[i].filme;
    nFila++;
  }
  // Nothing to fetch = no thread. It is also what keeps the captures (cache all
  // "fresh") away from the network.
  if (!nFila) return;
  pthread_mutex_lock(&trava);
  fioVivo = 1;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&f, NULL, fioAgenda, NULL) != 0) {
    pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava);
    return;
  }
  pthread_detach(f);
}

int agenda_versao(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = versaoFio;
  pthread_mutex_unlock(&trava);
  return v;
}

int agenda_pendentes(void) {
  int i, q = vistasCarregando;
  for (i = 0; i < nSegue; i++) {
    if (precisaBuscar(segue[i].imdb) && !tentadoRecente(segue[i].imdb)) q++;
    // Trakt's "caught up?" answer still on its way (the Home's startup hold).
    else if (!segue[i].filme && !segue[i].lembrete && visivelSituacao(&segue[i]) &&
             emDia(&segue[i]) < 0) q++;
  }
  return q;
}

int agenda_atualizando(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = fioVivo;
  pthread_mutex_unlock(&trava);
  return v;
}

// ---------------------------------------------------------------------------
// LAST AIRED EPISODE NUMBER and the "New episode" question (agenda.h)
// ---------------------------------------------------------------------------
void agenda_registrar_ult(const char *imdb, int temporada, int episodio) {
  char id[24];
  AgReg *r;
  if (!temporada || !episodio) return;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  if (r && (r->ultT != temporada || r->ultE != episodio)) {
    r->ultT = temporada; r->ultE = episodio; cacheSujo = 1;
    gravarCache();
  }
  pthread_mutex_unlock(&trava);
}

int agenda_ep_recente(const char *imdb, int dias, int *temporada, int *episodio) {
  char id[24];
  AgReg *r;
  int ok = 0;
  serieDe(id, sizeof id, imdb);
  if (!id[0]) return 0;
  pthread_mutex_lock(&trava);
  r = acharTrancado(id);
  if (r) {
    // The NEXT episode's day has come (the record is from before it aired), or
    // the LAST one aired within the window. Same two cases as agenda_estreias.
    int d = r->dataProx[0] ? agenda_dias(r->dataProx) : AG_SEM_DATA;
    if (d != AG_SEM_DATA && d <= 0 && d >= -dias && r->temporada > 0 && r->episodio > 0) {
      *temporada = r->temporada; *episodio = r->episodio; ok = 1;
    } else if (r->dataUlt[0] && r->ultT > 0 && r->ultE > 0) {
      d = agenda_dias(r->dataUlt);
      if (d != AG_SEM_DATA && d <= 0 && d >= -dias) {
        *temporada = r->ultT; *episodio = r->ultE; ok = 1;
      }
    }
  }
  pthread_mutex_unlock(&trava);
  return ok;
}
