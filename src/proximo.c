#include "proximo.h"
#include <stdio.h>
#include <string.h>

// The catalog's episode list is SINGLE and covers all seasons, in order — which
// is why "next" is simply the following index, and why the end of one season
// falls into the start of the other with no special case.
//
// The web guarantees this order in normalizeEpisodeEntries (homeScreen.js:1571),
// which also THROWS AWAY whatever has season 0: a special doesn't enter the
// count and is never offered as next. Here the list can't be reordered (it
// comes const from the catalog), so the order is taken as given and only the
// discarding of the special is repeated, on each sweep.
static int valido(const CatEp *e) {
  return e && e->temporada > 0 && e->episodio > 0;
}

int prox_ancora_absoluta(const CatEp *eps, int n, int temporada, int episodio) {
  int i, pos = 0;
  // Absolute numbering always arrives as season 1: it is the tracker's single
  // season that was left without a mapping. Any other is a normal reading.
  if (!eps || n <= 0 || temporada != 1 || episodio <= 0) return -1;
  for (i = 0; i < n; i++) {
    if (!valido(&eps[i])) continue;
    if (++pos == episodio) return i;
  }
  return -1;
}

int prox_ancora(const CatEp *eps, int n, int temporada, int episodio,
                int absolutaSimkl) {
  int i;
  if (!eps || n <= 0) return -1;
  if (temporada > 0 && episodio > 0)
    for (i = 0; i < n; i++)
      if (valido(&eps[i]) && eps[i].temporada == temporada &&
          eps[i].episodio == episodio) return i;
  // Only after the pair fails, and only when the caller ASSERTS that the
  // numbering is absolute. Reinterpreting on our own would turn S2E3 of a
  // normal series into the third episode of the whole series.
  if (absolutaSimkl) return prox_ancora_absoluta(eps, n, temporada, episodio);
  return -1;
}

// Days since 1970-01-01 by the civil calendar, without going through mktime:
// mktime interprets in the TV's timezone, and Cinemeta's release date is UTC.
// A one-day error near the edge of the 60-day window changes nothing, but the
// LG's timezone has come out wrong on a test device before, and then the error
// would be hours or a whole day depending on the device — a different result
// per TV.
static long long diasCivis(int a, int m, int d) {
  long long y = a - (m <= 2), era, aoe, doy, doe;
  era = (y >= 0 ? y : y - 399) / 400;
  aoe = y - era * 400;
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = aoe * 365 + aoe / 4 - aoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

long long prox_data_ms(const char *data) {
  static const char *MES[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  int a = 0, m = 0, d = 0, i;
  char nome[24];
  if (!data || !data[0]) return PROX_SEM_DATA;
  // ISO, from the case where the date passed straight through unformatted.
  if (sscanf(data, "%4d-%2d-%2d", &a, &m, &d) == 3 && data[4] == '-') {
    if (m < 1 || m > 12 || d < 1 || d > 31) return PROX_SEM_DATA;
    return diasCivis(a, m, d) * 86400000LL;
  }
  // In long form, as desc_data_extenso writes it: "27 de janeiro de 2023".
  if (sscanf(data, "%d de %23s de %d", &d, nome, &a) != 3) return PROX_SEM_DATA;
  for (i = 0; i < 12; i++) if (!strcmp(nome, MES[i])) m = i + 1;
  // Only the year ("2026", what's left of a short ISO) lands here and comes out
  // as no date: an unknown month doesn't become a guessed January 1st.
  if (!m || d < 1 || d > 31) return PROX_SEM_DATA;
  return diasCivis(a, m, d) * 86400000LL;
}

int prox_mostrar_nao_acompanhada(long long semeadoEmMs, long long lancamentoMs,
                                 long long agoraMs) {
  long long dist;
  if (lancamentoMs == PROX_SEM_DATA) return 0;    // parseReleaseEpochMs == null
  if (lancamentoMs <= semeadoEmMs) return 0;      // already existed when it stopped
  dist = lancamentoMs - agoraMs;
  if (dist < 0) dist = -dist;
  return dist <= PROX_JANELA_NOVIDADE_MS;
}

int prox_para_item(const CatItem *ci, const CatEp *eps, int n,
                   long long agoraMs, ProxSugestao *saida) {
  int ancora, i;
  if (!ci || !saida) return 0;
  if (strcmp(ci->tipo, "series")) return 0;
  if (ci->temporada <= 0 || ci->episodio <= 0) return 0;
  // Seeded episode still in progress: the card itself already offers the right
  // thing. "Next" only exists after the previous one has finished.
  if (ci->progresso < PROX_CONCLUIDO) return 0;
  // Without an episode list there is nothing to sweep. It really happens: the
  // catalog only receives the episodes when the title is OPENED (app.c:510), and
  // the home won't go fetch them just to decorate a card — it would be a
  // network round trip per row item, exactly the cost this port spent months
  // tearing down.
  if (!eps || n <= 0) return 0;

  // No "Simkl absolute numbering" signal on native: the item comes from
  // Trakt's /sync/playback, which already delivers season and episode in the
  // addons' numbering. So 0 — never reinterpret.
  ancora = prox_ancora(eps, n, ci->temporada, ci->episodio, 0);
  if (ancora < 0) return 0;

  for (i = ancora + 1; i < n; i++) {
    if (!valido(&eps[i])) continue;
    // An untracked series is the only case native knows (see the header): with no
    // readable date, or outside the news window, it shows nothing.
    if (!prox_mostrar_nao_acompanhada(0, prox_data_ms(eps[i].data), agoraMs))
      return 0;
    saida->temporada = eps[i].temporada;
    saida->episodio  = eps[i].episodio;
    snprintf(saida->nome, sizeof saida->nome, "%s", eps[i].nome);
    snprintf(saida->data, sizeof saida->data, "%s", eps[i].data);
    return 1;
  }
  // The list ended: the last season finished and there is no next.
  return 0;
}
