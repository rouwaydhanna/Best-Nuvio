// The source chosen by hand, remembered per title and per profile. See the long note
// in fontepref.h — in particular the matching order (bingeGroup declared by the
// addon, then provider + audio track), why the key cannot be the
// url, and why the preference wins.
#include "fontepref.h"
#include "dados.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static FontePref tabela[FONTEPREF_MAX];
static int nTab;
static int carregado;
static int perfil;

// ONE FILE PER PROFILE (fontepref-p<N>.txt), like fileirasui-p<N>.txt in
// fileiras.c and for the same reason: without the separation, one profile's audio choice
// would rule over the other's playback — which is the defect the separation of the
// rows existed to fix. p0 is "nobody has chosen a profile yet", which is
// the case of whoever has no account.
//
// FONTEPREF_PERFIS is how far fontepref_esquecer sweeps. CONTA_PERFIL_MAX is 8
// today (perfis.h); 16 covers double at no cost — they are dados_apagar on a file
// that does not exist.
#define FONTEPREF_PERFIS 16

static const char *arquivoDoPerfil(void) {
  static char nome[48];
  snprintf(nome, sizeof nome, "fontepref-p%d.txt", perfil);
  return nome;
}

// --- language/audio signature -----------------------------------------------
//
// A FLAG IS TWO LETTERS, and that is why it is decoded instead of
// compared as text. 🇧🇷 is two "regional indicator" characters: U+1F1E7 U+1F1F7, in
// UTF-8 F0 9F 87 A7 and F0 9F 87 B7. The last byte minus 0xA6 gives the ASCII letter.
// Decoding turns the flag into a comparable code ("BR") instead of
// requiring a table of 250 byte sequences.
#define RI_BASE 0xA6

static int bandeira(const unsigned char *p, char *dst) {
  if (p[0] != 0xF0 || p[1] != 0x9F || p[2] != 0x87) return 0;
  if (p[3] < 0xA6 || p[3] > 0xBF) return 0;
  if (p[4] != 0xF0 || p[5] != 0x9F || p[6] != 0x87) return 0;
  if (p[7] < 0xA6 || p[7] > 0xBF) return 0;
  dst[0] = (char)('A' + (p[3] - RI_BASE));
  dst[1] = (char)('A' + (p[7] - RI_BASE));
  dst[2] = 0;
  return 1;
}

// WRITTEN TERMS. The list is short on purpose: each extra entry is a
// chance for two sources that were equal to stop matching because of a
// word that only one of them carries. The marks that addons actually write in
// `name`/`description` and that a person would notice swapped go in.
//
// "dublado" becomes DUB and not POR: dublado says that a dub EXISTS, not in what
// language. "nacional", in Portuguese release jargon, says the language.
//
// ALL WITHOUT ACCENTS on purpose: the source text goes through normalizar() first,
// which lowers "Portugues"/"Português"/"PORTUGUÊS" to a single form. Without that, the
// same source advertised with and without an accent in two episodes would generate two different
// signatures and the match would fail with nobody understanding why.
static const struct { const char *termo; const char *cod; } TERMOS[] = {
  { "dual audio",  "DUAL" }, { "dual-audio", "DUAL" }, { "dualaudio", "DUAL" },
  { "multi audio", "MULTI" }, { "multi-audio", "MULTI" }, { "multiaudio", "MULTI" },
  { "multi-subs",  "MULTI" },
  { "dublado",     "DUB"  }, { "dublagem",  "DUB" }, { "dubbed", "DUB" },
  { "nacional",    "POR"  },
  { "portuguese",  "POR"  }, { "portugues", "POR" },
  { "brazilian",   "POR"  }, { "brasileiro", "POR" },
  { "pt-br",       "POR"  }, { "ptbr", "POR" }, { "pt_br", "POR" },
  { "english",     "ENG"  }, { "ingles", "ENG" },
  { "spanish",     "SPA"  }, { "espanol", "SPA" },
  { "latino",      "SPA"  }, { "castellano", "SPA" },
  { "french",      "FRA"  }, { "frances", "FRA" }, { "francais", "FRA" },
  { "german",      "GER"  }, { "deutsch", "GER" }, { "alemao", "GER" },
  { "italian",     "ITA"  }, { "italiano", "ITA" },
  { "japanese",    "JPN"  }, { "japones", "JPN" },
  { "korean",      "KOR"  }, { "coreano", "KOR" },
  { "hindi",       "HIN"  }, { "tamil", "TAM" }, { "telugu", "TEL" },
  { "russian",     "RUS"  }, { "russo", "RUS" },
  { "legendado",   "LEG"  }, { "subbed", "LEG" }
};
#define N_TERMOS ((int)(sizeof TERMOS / sizeof *TERMOS))

// LOWERCASE AND WITHOUT ACCENTS. Addons write the same thing three ways
// ("Dual Audio", "DUAL AUDIO", "Dual Áudio") and what the signature needs is for
// the three to become the same text. Only the Latin range of UTF-8 (0xC3 0x80..0xBF) is
// lowered: it is where the accents of Portuguese, Spanish and French live. The
// rest of the bytes pass through intact — including the flags, which are 0xF0 and do not
// fall in this range.
static void normalizar(const char *src, char *dst, size_t tam) {
  static const char *BASE = "aaaaaaaceeeeiiiidnooooo*ouuuuy";  /* C0..DE */
  size_t k = 0;
  if (!tam) return;
  for (; src && *src && k + 1 < tam; src++) {
    unsigned char c = (unsigned char)*src;
    if (c == 0xC3 && (unsigned char)src[1] >= 0x80 && (unsigned char)src[1] <= 0xBE) {
      unsigned char d = (unsigned char)src[1];
      // 0x80..0x9E is the uppercase half, 0xA0..0xBE the lowercase: the same
      // index serves both.
      unsigned idx = (d >= 0xA0 ? d - 0xA0 : d - 0x80);
      if (idx < 30) { dst[k++] = BASE[idx]; src++; continue; }
    }
    dst[k++] = (char)tolower(c);
  }
  dst[k] = 0;
}

// Isolated token, the same discipline as stream_parse.c: "dub" must not match
// inside "Dubai", and "leg" must not match inside "legacy". The boundary is
// ASCII alphanumeric.
static int tokenEm(const char *s, const char *t) {
  size_t n = strlen(t);
  const char *p;
  for (p = s; *p; p++)
    if ((p == s || !isalnum((unsigned char)p[-1])) &&
        !strncmp(p, t, n) && !isalnum((unsigned char)p[n])) return 1;
  return 0;
}

#define TRILHA_MARCAS 10

static int jaTem(char marcas[][6], int n, const char *cod) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(marcas[i], cod)) return 1;
  return 0;
}

void fontepref_trilha(const Stream *s, char *dst, unsigned tam) {
  char texto[6000];
  char marcas[TRILHA_MARCAS][6];
  int n = 0, i, j, len;
  unsigned k = 0;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!s) return;
  // LABEL + DESCRIPTION + FILE, in this order, because each addon writes the
  // language in a different place: Torrentio sends the flags in `title` (which becomes
  // description), AIOStreams writes "Dual Audio" in `name`, and some groups only
  // leave the mark in the file name.
  { char bruto[6000];
    snprintf(bruto, sizeof bruto, "%s %s %s", s->rotulo, s->descricao, s->arquivo);
    normalizar(bruto, texto, sizeof texto); }
  len = (int)strlen(texto);

  for (i = 0; i < len && n < TRILHA_MARCAS; i++) {
    char cod[4];
    // 8 bytes ahead: bandeira() reads the whole pair. Without this guard it would read
    // past the NUL on the last flag of the string. The length is measured ONCE:
    // strlen inside the loop on a 6 KB text is quadratic work in a
    // function called per source of the list.
    if ((unsigned char)texto[i] == 0xF0 && i + 8 <= len &&
        bandeira((const unsigned char *)texto + i, cod)) {
      if (!jaTem(marcas, n, cod)) snprintf(marcas[n++], 6, "%s", cod);
      i += 7;
    }
  }
  for (j = 0; j < N_TERMOS && n < TRILHA_MARCAS; j++)
    if (tokenEm(texto, TERMOS[j].termo) && !jaTem(marcas, n, TERMOS[j].cod))
      snprintf(marcas[n++], 6, "%s", TERMOS[j].cod);

  // SORTED: the signature must be the same when the marks arrive in a different
  // order, and they do — the same group writes "🇧🇷 / 🇺🇸" in one episode and
  // "🇺🇸 / 🇧🇷" in the next. Insertion, because there are at most ten.
  for (i = 1; i < n; i++) {
    char tmp[6];
    snprintf(tmp, sizeof tmp, "%s", marcas[i]);
    for (j = i; j > 0 && strcmp(marcas[j - 1], tmp) > 0; j--)
      snprintf(marcas[j], 6, "%s", marcas[j - 1]);
    snprintf(marcas[j], 6, "%s", tmp);
  }
  for (i = 0; i < n && k + 1 < tam; i++)
    k += (unsigned)snprintf(dst + k, tam - k, "%s%s", i ? "+" : "", marcas[i]);
}

// --- tabela -----------------------------------------------------------------

void fontepref_id_base(const char *id, char *dst, unsigned tam) {
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!id) return;
  snprintf(dst, tam, "%.*s", (int)strcspn(id, ":"), id);
}

static int achar(const char *base) {
  int i;
  if (!base || !base[0]) return -1;
  for (i = 0; i < nTab; i++) if (!strcmp(tabela[i].id, base)) return i;
  return -1;
}

// Strips TAB and control characters. Torrentio's label is "Torrentio\n1080p" — with the
// line break inside, the one-line-per-title file would become two and the next
// read would lose half the table in silence.
static void limpar(char *s) {
  for (; *s; s++) if ((unsigned char)*s < 32) *s = ' ';
}

static char *campo(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

// The bingeGroup WENT AT THE END OF THE LINE, after the label, and not in the middle.
//
// The 1.0.55 file has six fields. Wedging the seventh in before the label would make
// reading the already-existing file land the LABEL inside the bingeGroup —
// silently, because a missing field becomes empty and the line stays
// valid. At the end, the old file reads exactly the same and just has no bingeGroup, which is
// the truth: 1.0.55 did not know what that was.
//
// The label stops being "the field that may contain anything" and is now
// separated by TAB like the others. It can: limpar() already replaces EVERY byte below
// 32 with a space before writing, and TAB is one of them. The last field is now the
// bingeGroup, which goes through the same limpar().
static void gravar(void) {
  size_t cap = (size_t)FONTEPREF_MAX * 560u + 64u;
  char *buf = (char *)malloc(cap);
  size_t k = 0;
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio fontes v1\n");
  for (i = 0; i < nTab && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "%s\t%lld\t%d\t%s\t%s\t%s\t%s\n",
                          tabela[i].id, tabela[i].quandoS, tabela[i].altura,
                          tabela[i].trilha, tabela[i].provedor, tabela[i].rotulo,
                          tabela[i].bingeGroup);
  dados_gravar(arquivoDoPerfil(), buf);
  free(buf);
}

void fontepref_iniciar(void) {
  char *b, *linha, *prox;
  if (carregado) return;
  carregado = 1;
  nTab = 0;
  b = dados_ler(arquivoDoPerfil());
  if (!b) return;
  for (linha = b; linha && *linha && nTab < FONTEPREF_MAX; linha = prox) {
    char *p, *id, *quando, *altura, *trilha, *provedor, *rotulo, *binge;
    char *fim = strchr(linha, '\n');
    prox = fim ? fim + 1 : NULL;
    if (fim) *fim = 0;
    if (linha[0] == '#' || !linha[0]) continue;
    p = linha;
    id       = campo(&p);
    quando   = campo(&p);
    altura   = campo(&p);
    trilha   = campo(&p);
    provedor = campo(&p);
    rotulo   = campo(&p);
    // The bingeGroup IS THE LAST field, like the title in salvos.txt: being the
    // last it needs no separator after it. A missing field becomes empty
    // and the line stays valid — which is exactly what happens when reading the
    // six-field file written by 1.0.55, and is right: that version
    // read no bingeGroup at all.
    binge = p ? p : (char *)"";
    if (strncmp(id, "tt", 2)) continue;
    if (!provedor[0]) continue;      // with no provider the line matches nothing
    { FontePref *f = &tabela[nTab++];
      memset(f, 0, sizeof *f);
      snprintf(f->id, sizeof f->id, "%s", id);
      snprintf(f->trilha, sizeof f->trilha, "%s", trilha);
      snprintf(f->provedor, sizeof f->provedor, "%s", provedor);
      snprintf(f->rotulo, sizeof f->rotulo, "%s", rotulo);
      snprintf(f->bingeGroup, sizeof f->bingeGroup, "%s", binge);
      f->quandoS = atoll(quando);
      f->altura = atoi(altura); }
  }
  free(b);
  printf("[fonte] %d preferencia(s) de fonte no perfil %d\n", nTab, perfil);
  fflush(stdout);
}

void fontepref_definir_perfil(int p) {
  if (p < 0) p = 0;
  if (p == perfil && carregado) return;
  perfil = p;
  nTab = 0;
  carregado = 0;
}

void fontepref_esquecer(void) {
  int p;
  // DELETES THE FILE OF ALL PROFILES, and not only the current profile's. When
  // signing out of the account the profiles go away with it (perfis_esquecer), so a
  // profile-3 file left behind would be read by the next person who
  // ended up as profile 3 of their account.
  for (p = 0; p <= FONTEPREF_PERFIS; p++) {
    char nome[48];
    snprintf(nome, sizeof nome, "fontepref-p%d.txt", p);
    dados_apagar(nome);
  }
  nTab = 0;
  carregado = 1;   // we already know what is on disk: nothing
}

// EXPIRED? See FONTEPREF_VALIDADE_S in fontepref.h for the deadline and the why.
// Here are the two edges, which are the ones that bite on a TV:
//
//   quandoS <= 0  valid forever. A row without a stamp is a row that came from
//                 a file that did not have the column, or from an atoll that failed.
//                 Treating a missing date as "very old" would erase everyone's
//                 choice on the first startup of the next version — the
//                 wrong side to err on.
//   agora < quandoS  (preference "from the future") ALSO valid. The web app refuses
//                 that case; here it does not, on purpose: this TV starts up with the
//                 wrong clock and only gets it right when the network comes up, so "from
//                 the future" is the NORMAL state of the first seconds of use. One
//                 preference honored too many costs one source; expiring the whole
//                 table every time the plug is pulled from the wall costs the feature.
static int venceu(const FontePref *f) {
  long long agora = (long long)time(NULL);
  if (!f || f->quandoS <= 0) return 0;
  if (agora <= f->quandoS) return 0;
  return agora - f->quandoS > FONTEPREF_VALIDADE_S;
}

const FontePref *fontepref_do_titulo(const char *id) {
  char base[24];
  int k;
  if (!carregado) fontepref_iniciar();
  fontepref_id_base(id, base, sizeof base);
  k = achar(base);
  if (k < 0) return NULL;
  if (venceu(&tabela[k])) {
    // Does not erase and does not write: see the note in fontepref.h. The row dies on its own
    // at the next choice (rewrite) or when the table fills up (the oldest
    // goes first, and an expired one is old by definition).
    printf("[fonte] preferencia de %s venceu (%lld dias); perguntando de novo\n",
           tabela[k].id,
           ((long long)time(NULL) - tabela[k].quandoS) / (24LL * 3600LL));
    fflush(stdout);
    return NULL;
  }
  return &tabela[k];
}

int fontepref_tem(const char *id) { return fontepref_do_titulo(id) != NULL; }

int fontepref_guardar(const char *id, const Stream *s) {
  char base[24];
  int k;
  FontePref novo;
  if (!s || !s->provedor[0]) return 0;
  // Load on demand, for the same reason as salvos_definir: writing over
  // a table that was not read would ERASE the whole file.
  if (!carregado) fontepref_iniciar();
  fontepref_id_base(id, base, sizeof base);
  if (!base[0]) return 0;

  memset(&novo, 0, sizeof novo);
  snprintf(novo.id, sizeof novo.id, "%s", base);
  snprintf(novo.provedor, sizeof novo.provedor, "%s", s->provedor);
  snprintf(novo.rotulo, sizeof novo.rotulo, "%s", s->rotulo);
  snprintf(novo.bingeGroup, sizeof novo.bingeGroup, "%s", s->bingeGroup);
  fontepref_trilha(s, novo.trilha, sizeof novo.trilha);
  novo.altura = s->altura;
  novo.quandoS = (long long)time(NULL);
  limpar(novo.provedor);
  limpar(novo.rotulo);
  limpar(novo.trilha);
  limpar(novo.bingeGroup);

  k = achar(base);
  if (k < 0) {
    if (nTab >= FONTEPREF_MAX) {
      // Full: the oldest goes. Never fail to store — the alternative is
      // a table that stops learning at title 200 and nobody finds out.
      int i, velho = 0;
      for (i = 1; i < nTab; i++)
        if (tabela[i].quandoS < tabela[velho].quandoS) velho = i;
      k = velho;
    } else {
      k = nTab++;
    }
  } else if (!strcmp(tabela[k].provedor, novo.provedor) &&
             !strcmp(tabela[k].trilha, novo.trilha) &&
             !strcmp(tabela[k].bingeGroup, novo.bingeGroup) &&
             !strcmp(tabela[k].rotulo, novo.rotulo) &&
             tabela[k].altura == novo.altura &&
             !venceu(&tabela[k])) {
    // The same choice again: do not rewrite the file over a timestamp.
    // EXCEPT when it expired — then the stamp IS the news, and without rewriting the
    // person would re-choose the same source on every open until the end of time.
    return 0;
  }
  tabela[k] = novo;
  gravar();
  printf("[fonte] preferencia de %s: %s / %s / binge=%s\n", base, novo.provedor,
         novo.trilha[0] ? novo.trilha : "(sem marca de idioma)",
         novo.bingeGroup[0] ? novo.bingeGroup : "(o addon nao declarou)");
  fflush(stdout);
  return 1;
}

// TIEBREAK, the same in both layers. Several sources may share the same
// bingeGroup (the addon groups by service/quality, not by file), and several
// may share provider + track. Equal resolution is worth 2, equal label is worth 4
// — the label is the strongest signal because it is the text the person read on the sheet
// when they chose.
static int nota(const Stream *s, const FontePref *p) {
  int n = 0;
  if (s->altura == p->altura) n += 2;
  if (!strcmp(s->rotulo, p->rotulo)) n += 4;
  return n;
}

// LAYER 1: the bingeGroup the addon declared. No provider in the condition, as
// in the web app (a `find` by bingeGroup and nothing else): the field IS ALREADY the
// declaration of source identity, and requiring a provider on top would only create a new way
// of not matching.
static int porBinge(const FontePref *p) {
  int i, melhor = -1, melhorNota = -1, total = stream_n();
  if (!p->bingeGroup[0]) return -1;
  for (i = 0; i < total; i++) {
    const Stream *s = stream_item(i);
    int n;
    if (!s || !s->bingeGroup[0]) continue;
    if (strcmp(s->bingeGroup, p->bingeGroup)) continue;
    n = nota(s, p);
    // `>` and not `>=`, the same discipline as stream_automatico: on a tie
    // the FIRST of the list stays, which is the order the addon returned.
    if (n > melhorNota) { melhorNota = n; melhor = i; }
  }
  return melhor;
}

// LAYER 2: the 1.0.55 heuristic, intact. It serves the addons that do not
// send bingeGroup — which are many — and the episode in which the addon CHANGED the
// grouping label.
// Does today's track `t` CONTAIN all the remembered marks? "BR+DUB" contains
// "DUB"; "" contains nothing and is contained by everything.
static int contemMarcas(const char *t, const char *lembrada) {
  const char *p = lembrada;
  while (*p) {
    const char *f = strchr(p, '+');
    size_t n = f ? (size_t)(f - p) : strlen(p);
    const char *q = t;
    int achou = 0;
    while (*q) {
      const char *g = strchr(q, '+');
      size_t m = g ? (size_t)(g - q) : strlen(q);
      if (m == n && !strncmp(q, p, n)) { achou = 1; break; }
      if (!g) break;
      q = g + 1;
    }
    if (!achou) return 0;
    if (!f) break;
    p = f + 1;
  }
  return 1;
}

static int porTrilha(const FontePref *p) {
  int i, melhor = -1, melhorNota = -1, total = stream_n(), passo;
  // TWO PASSES. 1: provider AND track equal (the strict match of
  // always). 2: same provider and today's track CONTAINS the remembered
  // marks — the next episode from the same addon usually comes with one more mark
  // in the label ("Dual Audio" today, "BR DUB" tomorrow), and the strict one
  // failed; with "choose the source on playback" turned on that reopened the sheet
  // on Resume (rawldon, #72 in rc1: "sometimes pressing Resume opens the
  // source list"). The rule in fontepref.h still holds: no remembered mark
  // disappears — whoever chose DUB does not fall on an ORIGINAL.
  for (passo = 0; passo < 2 && melhor < 0; passo++) {
    for (i = 0; i < total; i++) {
      const Stream *s = stream_item(i);
      char t[FONTEPREF_TRILHA];
      int n;
      if (!s || !s->provedor[0]) continue;
      if (strcasecmp(s->provedor, p->provedor)) continue;
      fontepref_trilha(s, t, sizeof t);
      if (passo == 0 ? strcmp(t, p->trilha) != 0 : !contemMarcas(t, p->trilha)) continue;
      n = nota(s, p);
      if (n > melhorNota) { melhorNota = n; melhor = i; }
    }
    if (melhor >= 0 && passo == 1) {
      printf("[fonte] preferida de %s casou por provedor com trilha aproximada\n", p->id);
      fflush(stdout);
    }
  }
  return melhor;
}

int fontepref_escolher(const char *id) {
  const FontePref *p = fontepref_do_titulo(id);
  int melhor;
  if (!p) return -1;

  melhor = porBinge(p);
  if (melhor >= 0) {
    printf("[fonte] preferida de %s na posicao %d por bingeGroup (%s)\n",
           p->id, melhor, p->bingeGroup);
    fflush(stdout);
    return melhor;
  }
  // A STORED BINGEGROUP THAT DID NOT MATCH DOES NOT END THE SEARCH. The web app has a
  // mode (`bingeGroupOnly`) in which failure opens the sheet; here there is no such
  // mode, and falling back to the heuristic is right: an addon that switches debrid
  // service switches the whole bingeGroup without changing any source.
  melhor = porTrilha(p);

  if (melhor >= 0)
    printf("[fonte] preferida de %s na posicao %d (%s)\n", p->id, melhor,
           p->trilha[0] ? p->trilha : "sem marca de idioma");
  else
    printf("[fonte] preferida de %s (%s / %s) nao esta na lista de hoje, indo de automatico\n",
           p->id, p->provedor, p->trilha[0] ? p->trilha : "sem marca");
  fflush(stdout);
  return melhor;
}
