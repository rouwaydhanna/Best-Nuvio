// AGENDA: reading the TMDB /tv/<id> body, the phrase the title screen
// writes, and the reminders on disk.
//
//   bash tests/agenda.sh
//
// It includes src/agenda.c on purpose, as tests/atualizacao.c does: `lerCorpoTv`
// is static — it is the real parse, the same that extras.c runs with the body coming
// from the network — and exposing it only for the test would be extra API. The .sh compiles everything
// EXCEPT src/agenda.c.
//
// WHERE THIS TEST WRITES, and why it checks that before anything else:
// a test in this repository has already overwritten the owner's real data. Here the .sh
// exports NUVIO_DADOS to a temporary folder and the first check is that
// dados_dir() is EXACTLY it. If it is not, the test aborts without writing anything.
#include "../src/agenda.c"
#include "perfis.h"
#include "ajustes.h"
#include <assert.h>
#include <unistd.h>

static int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHA: " __VA_ARGS__); printf("\n"); } } while (0)

static char *lerArquivo(const char *nome) {
  FILE *f = fopen(nome, "rb"); long n; char *s; size_t lido;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  s = malloc((size_t)n + 1);
  if (!s) { fclose(f); return NULL; }
  lido = fread(s, 1, (size_t)n, f); s[lido] = 0; fclose(f);
  return s;
}

// --- THE FAKE NETWORK -------------------------------------------------------
//
// agenda_rede_teste swaps the thread's GET. Each URL lands on a fixture by host and
// path; the rest is 404 — a request the test did not foresee shows up as
// "fonte=nenhuma" in the log and fails the checks, instead of going out to the
// internet. The counters are the proof of ORDER: with TMDB answering, Cinemeta
// must not have been called.
static int nCinemeta, nTrakt, nTmdb;
static int traktSemProximo;   // 1 = /next_episode responde 204

static char *falsoBaixar(const char *url, int segundos, const char *const *cab, int *st) {
  (void)segundos;
  *st = 404;
  if (strstr(url, "v3-cinemeta.strem.io/meta/series/")) {
    nCinemeta++;
    if (strstr(url, "tt10986410") || strstr(url, "tt5550001") ||
        strstr(url, "tt5550002") || strstr(url, "tt5550003")) {
      *st = 200; return lerArquivo("tests/fixtures/cinemeta_serie_voltando.json"); }
    if (strstr(url, "tt0944947")) { *st = 200; return lerArquivo("tests/fixtures/cinemeta_serie_encerrada.json"); }
    return NULL;
  }
  if (strstr(url, "api.trakt.tv/shows/")) {
    nTrakt++;
    // THE APP KEY MUST GO. Without it Trakt answers 403 — and the
    // test would fail silently on the real network.
    { int i, tem = 0;
      for (i = 0; cab && cab[i]; i++) if (strstr(cab[i], "trakt-api-key: ")) tem = 1;
      if (!tem) { *st = 403; return NULL; } }
    if (strstr(url, "tt10986410/next_episode")) {
      if (traktSemProximo) { *st = 204; return strdup(""); }
      *st = 200; return lerArquivo("tests/fixtures/trakt_next_episode.json"); }
    if (strstr(url, "tt10986410/last_episode")) {
      *st = 200; return lerArquivo("tests/fixtures/trakt_last_episode.json"); }
    return NULL;
  }
  if (strstr(url, "api.themoviedb.org/3/find/")) {
    nTmdb++; *st = 200; return strdup("{\"tv_results\":[{\"id\":93740}]}"); }
  if (strstr(url, "api.themoviedb.org/3/tv/93740")) {
    nTmdb++; *st = 200; return lerArquivo("tests/fixtures/tmdb_tv_voltando.json"); }
  return NULL;
}

// "Restart the app": forgets what is in RAM and forces a re-read from disk.
// It is the only honest way to prove the reminder SURVIVED — checking the
// variable that was just written proves nothing about the file.
static void reiniciar(void) {
  perfilCarregado = -1;
  nCache = 0;
  nLembretes = 0;
  nLista = 0; nSegue = 0;
  cacheSujo = 0;
  agenda_iniciar();
}

int main(void) {
  const char *dirEsperado = getenv("NUVIO_DADOS");
  char *j;

  dados_iniciar(".");

  // --- THE CHECK THAT COMES BEFORE EVERYTHING ---------------------------------
  if (!dirEsperado || !dirEsperado[0]) {
    printf("FALHA: NUVIO_DADOS nao esta definida. Rode por tests/agenda.sh.\n");
    return 1;
  }
  if (strcmp(dados_dir(), dirEsperado)) {
    printf("FALHA: dados_dir() e [%s], esperado [%s]. Abortando ANTES de escrever.\n",
           dados_dir(), dirEsperado);
    return 1;
  }
  printf("dados em %s\n", dados_dir());

  // Pinned clock: without this the test passes today and fails in two weeks, and the
  // failure would not be the code's.
  agenda_definir_hoje("2026-09-16");

  // --- datas ---------------------------------------------------------------
  CONFERE(agenda_dias("2026-09-16") == 0, "hoje = 0");
  CONFERE(agenda_dias("2026-09-17") == 1, "amanha = 1");
  CONFERE(agenda_dias("2026-09-19") == 3, "19/09 = 3 dias");
  CONFERE(agenda_dias("2026-09-12") == -4, "12/09 = -4 dias");
  CONFERE(agenda_dias("2026-10-16") == 30, "um mes = 30 dias");
  CONFERE(agenda_dias("2027-09-16") == 365, "um ano = 365 dias");
  CONFERE(agenda_dias("") == AG_SEM_DATA, "vazio nao e data");
  CONFERE(agenda_dias("a definir") == AG_SEM_DATA, "texto nao e data");
  // Year rollover and leap year: the computation is civil, not mktime.
  agenda_definir_hoje("2026-12-31");
  CONFERE(agenda_dias("2027-01-01") == 1, "31/12 -> 01/01 = 1 dia");
  agenda_definir_hoje("2028-02-28");
  CONFERE(agenda_dias("2028-03-01") == 2, "2028 e bissexto: 28/02 -> 01/03 = 2");
  agenda_definir_hoje("2026-09-16");

  // THE TEXT CHECKS ARE AGAINST i18n, and not against the Portuguese word
  // hardcoded here. The app runs in both languages and the translation table
  // is merged from outside this work; comparing with "hoje" would make the test
  // break the day the key enters the table and the build is in English.
  // What is proved is the PATH (the right key, the right function), not the word.
  { char q[80], esp[80];
    printf("idioma da build: %s\n", ajustes_idioma_ingles() ? "en" : "pt");
    agenda_quando("2026-09-16", q, sizeof q);
    CONFERE(!strcmp(q, i18n("hoje")), "quando hoje: [%s]", q);
    agenda_quando("2026-09-17", q, sizeof q);
    CONFERE(!strcmp(q, i18n("amanhã")), "quando amanha: [%s]", q);
    agenda_quando("2026-09-19", q, sizeof q);
    snprintf(esp, sizeof esp, i18n("em %d dias"), 3);
    CONFERE(!strcmp(q, esp), "quando em 3 dias: [%s] vs [%s]", q, esp);
    // Far away: the long-form date, through the SAME desc_data_extenso as the rest of the app.
    // This is the check that guarantees a second date formatter was not
    // born here — two diverge, and they diverge silently.
    agenda_quando("2026-11-04", q, sizeof q);
    desc_data_extenso("2026-11-04", esp, sizeof esp);
    CONFERE(!strcmp(q, esp), "quando longe = desc_data_extenso: [%s] vs [%s]", q, esp);
    CONFERE(!strchr(q, '/'), "sem data numerica: [%s]", q);
    if (!ajustes_idioma_ingles())
      CONFERE(!strcmp(q, "4 de novembro de 2026"), "por extenso em pt: [%s]", q); }

  // --- the calendar pieces -------------------------------------------------
  // The timeline draws the day numeral, the month as a header and the weekday
  // as support. Each piece is a slice of the date, and getting one wrong puts the numeral
  // of one day under the name of another month.
  CONFERE(agenda_dia("2026-09-16") == 16, "dia");
  CONFERE(agenda_mes("2026-09-16") == 9, "mes");
  CONFERE(agenda_ano("2026-09-16") == 2026, "ano");
  CONFERE(agenda_dia("nao e data") == 0, "dia de entrada invalida");
  // 16/09/2026 is a WEDNESDAY. Checked against the calendar, not against the
  // function: a weekday formula tested against itself passes wrong.
  CONFERE(agenda_semana("2026-09-16") == 3, "quarta, veio %d", agenda_semana("2026-09-16"));
  CONFERE(agenda_semana("2026-09-20") == 0, "domingo, veio %d", agenda_semana("2026-09-20"));
  CONFERE(agenda_semana("2026-09-19") == 6, "sabado, veio %d", agenda_semana("2026-09-19"));
  CONFERE(agenda_semana("lixo") == -1, "semana de entrada invalida");
  CONFERE(!strcmp(agenda_mes_nome(9), "setembro"), "nome do mes 9: [%s]", agenda_mes_nome(9));
  CONFERE(agenda_mes_nome(0)[0] == 0 && agenda_mes_nome(13)[0] == 0, "mes fora da faixa");
  CONFERE(agenda_semana_nome(-1)[0] == 0 && agenda_semana_nome(7)[0] == 0, "semana fora da faixa");

  // --- how long to go, in short form for ANY distance ----------------------
  // Unlike agenda_quando: from one week on it returns the long-form date,
  // which on the timeline is already drawn in the numeral beside it.
  { char f[64];
    agenda_falta("2026-09-16", f, sizeof f);
    CONFERE(!strcmp(f, i18n("hoje")), "falta hoje: [%s]", f);
    agenda_falta("2026-09-17", f, sizeof f);
    CONFERE(!strcmp(f, i18n("amanhã")), "falta amanha: [%s]", f);
    agenda_falta("2026-09-20", f, sizeof f);
    CONFERE(strstr(f, "4") != NULL, "falta 4 dias: [%s]", f);
    // 04/11/2026 sao 49 dias: SETE semanas cravadas.
    agenda_falta("2026-11-04", f, sizeof f);
    CONFERE(strstr(f, "7") != NULL, "falta 7 semanas: [%s]", f);
    printf("falta (04/11): %s\n", f);
    // 16/03/2027 sao 181 dias: seis meses. Nao pode cair em "em 25 semanas".
    agenda_falta("2027-03-16", f, sizeof f);
    CONFERE(strstr(f, "6") != NULL, "falta 6 meses: [%s]", f);
    printf("falta (16/03/27): %s\n", f);
    // A date that HAS ALREADY PASSED has no wait: its station shows status, not a
    // countdown. Returning "em -3 dias" would be the usual invented metadata.
    agenda_falta("2026-09-10", f, sizeof f);
    CONFERE(f[0] == 0, "passado nao tem falta: [%s]", f);
    agenda_falta("lixo", f, sizeof f);
    CONFERE(f[0] == 0, "entrada invalida nao tem falta: [%s]", f); }

  // --- situacao, nas duas grafias ------------------------------------------
  CONFERE(agenda_situacao_de("Returning Series") == AG_VOLTANDO, "TMDB Returning Series");
  CONFERE(agenda_situacao_de("returning series") == AG_VOLTANDO, "Trakt returning series");
  CONFERE(agenda_situacao_de("continuing") == AG_VOLTANDO, "Trakt continuing");
  CONFERE(agenda_situacao_de("Ended") == AG_ENCERRADA, "TMDB Ended");
  CONFERE(agenda_situacao_de("ended") == AG_ENCERRADA, "Trakt ended");
  CONFERE(agenda_situacao_de("Canceled") == AG_CANCELADA, "TMDB Canceled");
  CONFERE(agenda_situacao_de("Cancelled") == AG_CANCELADA, "grafia com dois eles");
  CONFERE(agenda_situacao_de("In Production") == AG_PRODUCAO, "In Production");
  CONFERE(agenda_situacao_de("Planned") == AG_PRODUCAO, "Planned");
  CONFERE(agenda_situacao_de("") == AG_DESCONHECIDA, "vazio = desconhecida");
  CONFERE(agenda_situacao_de("Quem Sabe") == AG_DESCONHECIDA, "status novo = desconhecida");

  // --- RETURNING SERIES: the date comes from the body, with no request at all -
  j = lerArquivo("tests/fixtures/tmdb_tv_voltando.json");
  CONFERE(j != NULL, "fixture tmdb_tv_voltando.json");
  if (j) {
    const AgItem *r;
    char frase[200];
    lerCorpoTv("tt10255564", "Fundação", j);
    free(j);
    r = agenda_registro("tt10255564");
    CONFERE(r != NULL, "registrou a serie que volta");
    if (r) {
      CONFERE(!strcmp(r->dataProx, "2026-09-19"), "air_date do proximo: [%s]", r->dataProx);
      CONFERE(r->temporada == 3, "temporada 3, veio %d", r->temporada);
      CONFERE(r->episodio == 9, "episodio 9, veio %d", r->episodio);
      CONFERE(!strcmp(r->nomeEp, "The Last Empress"), "nome do episodio: [%s]", r->nomeEp);
      // THE LAST EPISODE MUST NOT BECOME THE NEXT. Both blocks have
      // `air_date` and `name`; reading the wrong one would put 12/09 (past) as the premiere.
      CONFERE(!strcmp(r->dataUlt, "2026-09-12"), "ultimo ao ar: [%s]", r->dataUlt);
      CONFERE(r->situacao == AG_VOLTANDO, "situacao voltando, veio %d", r->situacao);
      // THE FIVE FIELDS THE PARSE USED TO THROW AWAY. They come from the SAME body and are
      // what the Agenda timeline draws. One test per field because each
      // comes from a different place in the JSON, and whoever breaks one does not break
      // the others — the symptom would be one row of the screen going blank.
      CONFERE(!strcmp(r->sinopse, "O Império responde."), "sinopse do proximo: [%s]", r->sinopse);
      CONFERE(!strcmp(r->tipoEp, "standard"), "episode_type do proximo: [%s]", r->tipoEp);
      CONFERE(!strcmp(r->rede, "Apple TV+"), "networks[0].name: [%s]", r->rede);
      // the EPISODE's runtime, and not episode_run_time — which in this fixture is "[]",
      // the real case of a series whose TMDB has no average duration.
      CONFERE(r->duracao == 58, "runtime do proximo, veio %d", r->duracao);
      CONFERE(r->temporadas == 3, "number_of_seasons, veio %d", r->temporadas);
      // "standard" is NOT a milestone: an ordinary episode has nothing to announce, and
      // writing "Episódio" there would be noise dressed as data.
      { char m[80];
        CONFERE(!agenda_marco(r, m, sizeof m), "standard nao vira marco: [%s]", m); }
      { char ap[200];
        agenda_apoio(r, ap, sizeof ap);
        CONFERE(strstr(ap, "Apple TV+") != NULL, "apoio traz a rede: [%s]", ap);
        CONFERE(strstr(ap, "58") != NULL, "apoio traz a duracao: [%s]", ap);
        printf("apoio (volta): %s\n", ap); }
      // THE SYNOPSIS CROSSES THE DISK. The cache is TSV and the new fields went to
      // the END of the line; if writing and reading disagree, the screen comes out
      // without a synopsis and nobody finds out until looking at a capture.
      { const AgItem *r2;
        reiniciar();
        r2 = agenda_registro("tt10255564");
        CONFERE(r2 && !strcmp(r2->sinopse, "O Império responde."),
                "sinopse sobreviveu ao disco: [%s]", r2 ? r2->sinopse : "(nulo)");
        CONFERE(r2 && r2->duracao == 58 && r2->temporadas == 3,
                "duracao e temporadas sobreviveram ao disco"); }
      // NEW EPISODE (novoep.c): the last aired episode's NUMBER is kept and
      // survives the disk; "today" is 09-16, S3E8 aired 09-12.
      { int t = 0, e = 0;
        CONFERE(agenda_ep_recente("tt10255564", 7, &t, &e), "S3E8 saiu ha 4 dias");
        CONFERE(t == 3 && e == 8, "ultimo ao ar = S3E8, veio S%dE%d", t, e);
        CONFERE(!agenda_ep_recente("tt10255564", 3, &t, &e), "fora da janela de 3 dias");
        CONFERE(agenda_ep_recente("tt10255564:3:9", 7, &t, &e), "id composto tambem"); }
    }
    CONFERE(agenda_frase("tt10255564", frase, sizeof frase), "ha frase para a serie que volta");
    printf("frase (volta): %s\n", frase);
    { char esp[200], q[80];
      agenda_quando("2026-09-19", q, sizeof q);
      snprintf(esp, sizeof esp, i18n("Próximo episódio T%dE%d · %s"), 3, 9, q);
      CONFERE(!strcmp(frase, esp), "frase do proximo: [%s] vs [%s]", frase, esp); }
    // The COMPOSITE episode id ("tt...:3:9") must land on the same record.
    CONFERE(agenda_registro("tt10255564:3:9") != NULL, "id composto acha a serie");
  }

  // --- ENDED SERIES: says it ended, does NOT show a premiere date ---------
  j = lerArquivo("tests/fixtures/tmdb_tv_encerrada.json");
  CONFERE(j != NULL, "fixture tmdb_tv_encerrada.json");
  if (j) {
    const AgItem *r;
    char frase[200];
    lerCorpoTv("tt0903747", "Breaking Bad", j);
    free(j);
    r = agenda_registro("tt0903747");
    CONFERE(r != NULL, "registrou a serie encerrada");
    if (r) {
      // THIS IS THE CENTRAL CHECK OF THE WORK: next_episode_to_air is null,
      // and the record MUST be left without a date. Falling back to `last_episode_to_air`
      // here would show "próximo episódio em 2013" on a series that ended.
      CONFERE(r->dataProx[0] == 0, "encerrada nao tem proxima data: [%s]", r->dataProx);
      CONFERE(r->situacao == AG_ENCERRADA, "situacao encerrada, veio %d", r->situacao);
      CONFERE(!strcmp(r->dataUlt, "2013-09-29"), "ultimo ao ar: [%s]", r->dataUlt);
      // WITH NO NEXT, the synopsis and the type come from the LAST — and it is the only
      // true thing that can be said of a series that ended.
      CONFERE(!strcmp(r->sinopse, "O acerto de contas."), "sinopse do ultimo: [%s]", r->sinopse);
      CONFERE(r->duracao == 55, "runtime do ultimo, veio %d", r->duracao);
      { char m[80];
        CONFERE(agenda_marco(r, m, sizeof m), "finale vira marco");
        printf("marco (encerrada): %s\n", m); }
    }
    CONFERE(agenda_frase("tt0903747", frase, sizeof frase), "ha frase para a encerrada");
    printf("frase (encerrada): %s\n", frase);
    { char esp[200], q[80];
      agenda_quando("2013-09-29", q, sizeof q);
      snprintf(esp, sizeof esp, i18n("Série encerrada · último episódio em %s"), q);
      // The phrase MUST be the "ended" branch's — not the next episode's
      // with the last one's date in its place, which is the error to be prevented.
      CONFERE(!strcmp(frase, esp), "frase da encerrada: [%s] vs [%s]", frase, esp); }
    { char esp[200], q[80];
      agenda_quando("2013-09-29", q, sizeof q);
      snprintf(esp, sizeof esp, i18n("Próximo episódio T%dE%d · %s"), 5, 16, q);
      CONFERE(strcmp(frase, esp) != 0, "nao promete proximo episodio: [%s]", frase); }
    CONFERE(!agenda_pode_lembrar("tt0903747"), "encerrada nao ganha botao de lembrete");
  }

  // --- SERIE CANCELADA -----------------------------------------------------
  j = lerArquivo("tests/fixtures/tmdb_tv_cancelada.json");
  CONFERE(j != NULL, "fixture tmdb_tv_cancelada.json");
  if (j) {
    const AgItem *r;
    char frase[200];
    lerCorpoTv("tt9999991", "Série Cancelada", j);
    free(j);
    r = agenda_registro("tt9999991");
    CONFERE(r && r->dataProx[0] == 0, "cancelada nao tem proxima data");
    CONFERE(r && r->situacao == AG_CANCELADA, "situacao cancelada");
    CONFERE(agenda_frase("tt9999991", frase, sizeof frase), "ha frase para a cancelada");
    printf("frase (cancelada): %s\n", frase);
    { char esp[200], q[80];
      agenda_quando("2023-05-26", q, sizeof q);
      snprintf(esp, sizeof esp, i18n("Série cancelada · último episódio em %s"), q);
      CONFERE(!strcmp(frase, esp), "frase da cancelada: [%s] vs [%s]", frase, esp); }
    CONFERE(!agenda_pode_lembrar("tt9999991"), "cancelada nao ganha botao de lembrete");
  }

  // A series that returns but has no announced date: the phrase exists and does NOT invent
  // any day. It is the case TMDB returns between seasons.
  agenda_registrar("tt7777777", "Entre temporadas", "", "Returning Series",
                   0, 0, "", "", "2026-05-02");
  { char frase[200];
    CONFERE(agenda_frase("tt7777777", frase, sizeof frase), "ha frase para 'sem data'");
    printf("frase (sem data): %s\n", frase);
    CONFERE(!strcmp(frase, i18n("Sem data anunciada para o próximo episódio")),
            "diz que nao ha data: [%s]", frase);
    CONFERE(!agenda_pode_lembrar("tt7777777"), "sem data nao ganha botao"); }

  // Unknown title: there is NO phrase. The line disappears, instead of inventing.
  { char frase[200];
    CONFERE(!agenda_frase("tt0000001", frase, sizeof frase), "titulo sem registro nao tem frase");
    CONFERE(frase[0] == 0, "e a frase sai vazia"); }

  // --- REMINDER: turns on, and survives a restart --------------------------
  CONFERE(agenda_pode_lembrar("tt10255564"), "data futura permite lembrete");
  CONFERE(agenda_alternar_lembrete("tt10255564") == 1, "ligou o lembrete");
  CONFERE(agenda_lembrete("tt10255564") == 1, "lembrete ligado em memoria");
  reiniciar();
  CONFERE(agenda_lembrete("tt10255564") == 1, "lembrete SOBREVIVEU ao reinicio");
  { const AgItem *r = agenda_registro("tt10255564");
    CONFERE(r != NULL, "o cache tambem sobreviveu");
    CONFERE(r && !strcmp(r->dataProx, "2026-09-19"),
            "com a data: [%s]", r ? r->dataProx : "(nulo)"); }

  // Desligar tambem grava.
  CONFERE(agenda_alternar_lembrete("tt10255564") == 0, "desligou o lembrete");
  reiniciar();
  CONFERE(agenda_lembrete("tt10255564") == 0, "desligado SOBREVIVEU ao reinicio");
  agenda_alternar_lembrete("tt10255564");   // turn on again for the rest

  // --- PER-PROFILE ISOLATION ----------------------------------------------
  // Profile 2 must see neither profile 1's reminder nor its calendar.
  // On a living-room TV this is not a detail: it is another person's series list.
  CONFERE(perfis_ativo() == 1, "o teste comeca no perfil 1 (veio %d)", perfis_ativo());
  perfis_definir_ativo(2);
  reiniciar();
  CONFERE(agenda_lembrete("tt10255564") == 0, "perfil 2 NAO ve o lembrete do perfil 1");
  CONFERE(agenda_registro("tt10255564") == NULL, "perfil 2 NAO ve o cache do perfil 1");
  agenda_registrar("tt1520211", "The Walking Dead", "", "Ended", 0, 0, "", "",
                   "2022-11-20");
  CONFERE(agenda_registro("tt1520211") != NULL, "perfil 2 grava o seu");

  perfis_definir_ativo(1);
  reiniciar();
  CONFERE(agenda_lembrete("tt10255564") == 1, "perfil 1 recupera o seu lembrete");
  CONFERE(agenda_registro("tt1520211") == NULL, "perfil 1 NAO ve o que o perfil 2 gravou");

  // --- POSTPONEMENT: a new date resets the notice ------------------------
  // If TMDB postpones the episode, the reminder stays valid and the notice is
  // due again. Without this, a postponement would notify on the old day and never again.
  agenda_marcar_avisado("tt10255564");
  { int i, avisado = -1;
    for (i = 0; i < nLembretes; i++)
      if (!strcmp(lembretes[i].imdb, "tt10255564")) avisado = lembretes[i].avisado;
    CONFERE(avisado == 1, "marcou como avisado"); }
  agenda_registrar("tt10255564", NULL, NULL, "Returning Series", 3, 9,
                   "The Last Empress", "2026-09-26", "2026-09-12");
  { int i, avisado = -1;
    char data[12] = "";
    for (i = 0; i < nLembretes; i++)
      if (!strcmp(lembretes[i].imdb, "tt10255564")) {
        avisado = lembretes[i].avisado;
        snprintf(data, sizeof data, "%s", lembretes[i].data);
      }
    CONFERE(avisado == 0, "data nova zera o avisado");
    CONFERE(!strcmp(data, "2026-09-26"), "e adota a data nova: [%s]", data); }

  // --- EXPIRED REMINDER ----------------------------------------------------
  // The calendar is built from the catalog, and the test runs without any catalog: what
  // holds the line up here is the third agenda_montar source — whoever has a
  // reminder enters the list even if the catalog has not published.
  agenda_registrar("tt10255564", "Fundação", "", "Returning Series", 3, 9,
                   "The Last Empress", "2026-09-16", "2026-09-12");
  agenda_montar();
  { const AgItem *dev[4];
    int q = agenda_devidos(dev, 4);
    CONFERE(q == 1, "um lembrete vencido hoje, veio %d", q);
    if (q == 1) CONFERE(!strcmp(dev[0]->imdb, "tt10255564"), "e o certo");
    agenda_marcar_avisado("tt10255564");
    q = agenda_devidos(dev, 4);
    CONFERE(q == 0, "avisado uma vez so, veio %d", q); }

  // A still-future date does not expire.
  agenda_registrar("tt10255564", NULL, NULL, "Returning Series", 3, 9,
                   "The Last Empress", "2026-09-19", "2026-09-12");
  agenda_montar();
  { const AgItem *dev[4];
    CONFERE(agenda_devidos(dev, 4) == 0, "data futura nao vence"); }

  // --- CALENDAR ORDER ------------------------------------------------------
  // Those with a date come before those without, from the nearest to the
  // furthest. It is what makes the screen a calendar and not a list.
  agenda_registrar("tt2222222", "Depois", "", "Returning Series", 1, 2, "",
                   "2026-10-20", "");
  agenda_registrar("tt3333333", "Antes", "", "Returning Series", 1, 5, "",
                   "2026-09-17", "");
  agenda_registrar("tt4444444", "Acabou", "", "Ended", 0, 0, "", "", "2020-01-01");
  { int i;
    for (i = 0; i < nLembretes; i++) { }   /* nothing: only the reminders pull the list */
    agenda_alternar_lembrete("tt2222222");
    agenda_alternar_lembrete("tt3333333");
    agenda_montar();
    CONFERE(agenda_n() >= 3, "o calendario montou %d linhas", agenda_n());
    { int pA = -1, pD = -1, pF = -1;
      for (i = 0; i < agenda_n(); i++) {
        const AgItem *it = agenda_lista(i);
        if (!strcmp(it->imdb, "tt3333333")) pA = i;
        if (!strcmp(it->imdb, "tt2222222")) pD = i;
        if (!strcmp(it->imdb, "tt4444444")) pF = i;
      }
      CONFERE(pA >= 0 && pD >= 0, "as duas com data entraram");
      CONFERE(pA < pD, "17/09 antes de 20/10 (%d < %d)", pA, pD);
      if (pF >= 0) CONFERE(pD < pF, "sem data depois das com data (%d < %d)", pD, pF); } }

  // =========================================================================
  // NO TMDB KEY: the owner's Samsung Agenda (22/09/2026)
  // =========================================================================
  // The TMDB setting comes turned off for people arriving from the web app. Before this
  // revision the thread returned at once and the series was left without name, poster and
  // date. Now Cinemeta answers by itself.
  agenda_rede_teste(falsoBaixar);
  CONFERE(!desc_chave_tmdb()[0], "o teste comeca SEM chave do TMDB");
  CONFERE(!trakt_ativo(), "e sem Trakt");
  nCinemeta = nTrakt = nTmdb = 0;
  buscarSerie("tt10986410", "", "", 0, desc_chave_tmdb(), "2026-09-16");
  CONFERE(nCinemeta == 1 && nTrakt == 0 && nTmdb == 0,
          "sem chave e sem Trakt: UM pedido, ao Cinemeta (cm=%d tr=%d tm=%d)", nCinemeta, nTrakt, nTmdb);
  { const AgItem *r = agenda_registro("tt10986410");
    CONFERE(r != NULL, "Cinemeta registrou a serie");
    if (r) {
      // NEXT BY DATE, and not by vector order: in the T4E8 fixture (23/09)
      // comes BEFORE T4E7 (10/09, past), and the special T0E3 (17/09) is earlier
      // than both but is season 0.
      CONFERE(!strcmp(r->dataProx, "2026-09-23"), "proximo pela data: [%s]", r->dataProx);
      CONFERE(r->temporada == 4 && r->episodio == 8, "T4E8, veio T%dE%d", r->temporada, r->episodio);
      CONFERE(!strcmp(r->nomeEp, "Follow the Anger"), "nome do episodio: [%s]", r->nomeEp);
      CONFERE(!strcmp(r->dataUlt, "2026-09-10"), "ultimo = maior data passada: [%s]", r->dataUlt);
      // What was missing on the screen: a name in place of "TV Show" and a poster in place
      // of the gray rectangle. "small" goes up to "medium", the rest of the app's URL.
      CONFERE(!strcmp(r->titulo, "Ted Lasso"), "nome da serie: [%s]", r->titulo);
      CONFERE(!strcmp(r->poster, "https://images.metahub.space/poster/medium/tt10986410/img"),
              "cartaz do Cinemeta: [%s]", r->poster);
      CONFERE(r->situacao == AG_VOLTANDO, "Continuing = voltando, veio %d", r->situacao);
      CONFERE(!strcmp(r->genero, "Comedy"), "genero: [%s]", r->genero);
      CONFERE(r->duracao == 30, "runtime \"30 min\", veio %d", r->duracao);
      CONFERE(r->temporadas == 4, "temporadas pela maior season, veio %d", r->temporadas);
      CONFERE(!strcmp(r->sinopse, "As Greyhounds enfrentam um reves."), "sinopse: [%s]", r->sinopse);
      CONFERE(agenda_pode_lembrar("tt10986410"), "data do Cinemeta permite lembrete");
    }
    // The genre crosses the disk: it is the NEW field at the end of the TSV line.
    reiniciar();
    r = agenda_registro("tt10986410");
    CONFERE(r && !strcmp(r->genero, "Comedy") && !strcmp(r->titulo, "Ted Lasso"),
            "genero e nome sobreviveram ao disco: [%s]", r ? r->genero : "(nulo)"); }

  // Ended per Cinemeta: no future video IS the claim that there is no
  // next — and the old date that was in the cache must vanish.
  agenda_registrar("tt0944947", "", "", "Returning Series", 9, 1, "Velho", "2026-10-01", "");
  buscarSerie("tt0944947", "", "", 0, "", "2026-09-16");
  { const AgItem *r = agenda_registro("tt0944947");
    char frase[200];
    CONFERE(r && r->dataProx[0] == 0, "encerrada pelo Cinemeta: sem proximo [%s]", r ? r->dataProx : "");
    CONFERE(r && r->situacao == AG_ENCERRADA, "Ended = encerrada");
    CONFERE(r && !strcmp(r->dataUlt, "2019-05-20"), "ultimo: [%s]", r ? r->dataUlt : "");
    CONFERE(r && !strcmp(r->titulo, "Game of Thrones"), "nome: [%s]", r ? r->titulo : "");
    CONFERE(agenda_frase("tt0944947", frase, sizeof frase) && strstr(frase, "2019"),
            "frase de encerrada com o ultimo: [%s]", frase); }

  // A series that NO source knows: nothing written. Without a record,
  // precisaBuscar tries again on the next opening instead of freezing for 12 h.
  buscarSerie("tt0000404", "", "", 0, "", "2026-09-16");
  CONFERE(agenda_registro("tt0000404") == NULL, "fonte nenhuma = nada gravado");

  // THE REAL THREAD, end to end: queue built on the main thread, search on the
  // thread, and agenda_atualizando() goes back to 0 at the end.
  // The thread reads the FOLLOWED list (segue), not the visible one.
  nSegue = 0;
  memset(&segue[0], 0, sizeof segue[0]);
  snprintf(segue[0].imdb, sizeof segue[0].imdb, "tt5550001");
  nSegue = 1;
  nCinemeta = 0;
  agenda_atualizar_seguidas();
  { int k; for (k = 0; k < 500 && agenda_atualizando(); k++) usleep(10000); }
  CONFERE(!agenda_atualizando(), "o fio terminou");
  CONFERE(nCinemeta == 1, "o fio pediu ao Cinemeta sem chave (veio %d)", nCinemeta);
  { const AgItem *r = agenda_registro("tt5550001");
    CONFERE(r && !strcmp(r->dataProx, "2026-09-23") && r->poster[0] && r->titulo[0],
            "o fio gravou data, cartaz e nome"); }
  // Fresh record = no thread (and no request) on the next opening.
  nCinemeta = 0;
  agenda_atualizar_seguidas();
  CONFERE(!agenda_atualizando() && nCinemeta == 0, "fresco: nada pedido");

  // --- TRAKT ON: it decides the dates, Cinemeta fills in -------------------
  // TZ pinned: `first_aired` is a UTC instant and becomes the DAY ON THE TV'S CLOCK.
  // 2026-09-23T01:00Z in Sao Paulo is 22/09 at 22:00 — slicing the string would give
  // 23, and tonight's episode would show up as "tomorrow".
  setenv("TZ", "America/Sao_Paulo", 1); tzset();
  trakt_definir("token-de-teste", "cliente-de-teste");
  CONFERE(trakt_ativo(), "Trakt ligado para o teste");
  nCinemeta = nTrakt = nTmdb = 0;
  buscarSerie("tt10986410", "", "", 0, "", "2026-09-16");
  CONFERE(nTrakt == 2 && nCinemeta == 1 && nTmdb == 0,
          "Trakt (next+last) e Cinemeta para completar (tr=%d cm=%d tm=%d)", nTrakt, nCinemeta, nTmdb);
  { const AgItem *r = agenda_registro("tt10986410");
    CONFERE(r && !strcmp(r->dataProx, "2026-09-22"), "data do Trakt no fuso da TV: [%s]", r ? r->dataProx : "");
    CONFERE(r && !strcmp(r->dataUlt, "2026-09-15"), "ultimo do Trakt no fuso da TV: [%s]", r ? r->dataUlt : "");
    CONFERE(r && !strcmp(r->sinopse, "As Greyhounds enfrentam um reves (Trakt)."), "sinopse do Trakt: [%s]", r ? r->sinopse : "");
    CONFERE(r && r->duracao == 52, "runtime do Trakt, veio %d", r ? r->duracao : -1);
    CONFERE(r && !strcmp(r->tipoEp, "finale"), "season_finale vira finale: [%s]", r ? r->tipoEp : "");
    CONFERE(r && !strcmp(r->titulo, "Ted Lasso") && r->poster[0], "nome e cartaz do Cinemeta"); }
  // 204 = Trakt CLAIMS there is no next, and Cinemeta must not invent
  // one with its own date.
  traktSemProximo = 1;
  buscarSerie("tt10986410", "", "", 0, "", "2026-09-16");
  { const AgItem *r = agenda_registro("tt10986410");
    CONFERE(r && r->dataProx[0] == 0, "204 do Trakt ganha do Cinemeta: [%s]", r ? r->dataProx : ""); }
  traktSemProximo = 0;
  trakt_esquecer();

  // --- WITH A KEY: TMDB keeps leading -------------------------------------
  desc_tmdb_definir("0123456789abcdef0123456789abcdef");
  if (!desc_chave_tmdb()[0]) {
    CONFERE(0, "desc_chave_tmdb() vazio depois de desc_tmdb_definir (ajuste TMDB desligado no teste?)");
  } else {
    nCinemeta = nTrakt = nTmdb = 0;
    buscarSerie("tt10255564", "", "", 0, desc_chave_tmdb(), "2026-09-16");
    CONFERE(nTmdb == 2 && nCinemeta == 0 && nTrakt == 0,
            "com chave: so TMDB (find + tv), nenhum Cinemeta (tm=%d cm=%d tr=%d)", nTmdb, nCinemeta, nTrakt);
    { const AgItem *r = agenda_registro("tt10255564");
      CONFERE(r && !strcmp(r->dataProx, "2026-09-19"), "data do TMDB: [%s]", r ? r->dataProx : "");
      CONFERE(r && !strcmp(r->rede, "Apple TV+"), "rede so o TMDB tem: [%s]", r ? r->rede : "");
      CONFERE(r && !strcmp(r->genero, "Sci-Fi & Fantasy"), "genres[0].name do TMDB: [%s]", r ? r->genero : "");
      CONFERE(r && strstr(r->poster, "image.tmdb.org"), "cartaz do TMDB: [%s]", r ? r->poster : ""); }
  }
  agenda_rede_teste(NULL);

  // =========================================================================
  // MOVIES AND WHAT THE SCHEDULE HIDES (Roro, 12/08/2026)
  // =========================================================================
  { // TMDB /movie with release_dates: the region's theatrical and digital days.
    const char *corpo =
      "{\"title\":\"Filme X\",\"status\":\"Post Production\",\"runtime\":121,"
      "\"poster_path\":\"/x.jpg\",\"release_date\":\"2026-12-01\","
      "\"genres\":[{\"id\":1,\"name\":\"Drama\"}],"
      "\"release_dates\":{\"results\":["
      "{\"iso_3166_1\":\"FR\",\"release_dates\":[{\"release_date\":\"2026-11-20T00:00:00.000Z\",\"type\":3}]},"
      "{\"iso_3166_1\":\"US\",\"release_dates\":[{\"release_date\":\"2026-12-19T00:00:00.000Z\",\"type\":3},"
      "{\"release_date\":\"2027-02-03T00:00:00.000Z\",\"type\":4},"
      "{\"release_date\":\"2026-12-02T00:00:00.000Z\",\"type\":1}]}]}}";
    AgBusca b;
    char prox[12], ult[12];
    int lanc;
    memset(&b, 0, sizeof b);
    CONFERE(tmdbFilmeLer(&b, corpo, "US"), "corpo de filme lido");
    CONFERE(!strcmp(b.cinema, "2026-12-19"), "cinema US, nao o premiere nem a Franca: [%s]", b.cinema);
    CONFERE(!strcmp(b.digital, "2027-02-03"), "digital US: [%s]", b.digital);
    CONFERE(!strcmp(b.titulo, "Filme X") && b.duracao == 121, "titulo e duracao");
    decidirFilme(&b, "2026-12-09", prox, &lanc, ult);
    CONFERE(!strcmp(prox, "2026-12-19") && lanc == AG_LANC_CINEMA, "antes do cinema: cinema [%s] %d", prox, lanc);
    decidirFilme(&b, "2027-01-10", prox, &lanc, ult);
    CONFERE(!strcmp(prox, "2027-02-03") && lanc == AG_LANC_DIGITAL, "entre os dois: streaming [%s] %d", prox, lanc);
    CONFERE(!strcmp(ult, "2026-12-19"), "o cinema passou: [%s]", ult);
    decidirFilme(&b, "2027-03-01", prox, &lanc, ult);
    CONFERE(!prox[0] && lanc == AG_LANC_NENHUM, "depois dos dois: nada a mostrar");
    b.digital[0] = 0;
    decidirFilme(&b, "2027-01-10", prox, &lanc, ult);
    CONFERE(!prox[0] && lanc == AG_LANC_EM_CARTAZ, "nos cinemas, sem data de streaming (%d)", lanc);
    memset(&b, 0, sizeof b);
    CONFERE(tmdbFilmeLer(&b, corpo, "FR") && !strcmp(b.cinema, "2026-11-20"), "regiao FR: [%s]", b.cinema);
    CONFERE(!strcmp(b.digital, "2027-02-03"), "sem digital na FR: o dos EUA [%s]", b.digital); }

  { // The Schedule's filter.
    AgItem it;
    agenda_definir_hoje("2026-12-09");
    memset(&it, 0, sizeof it); it.conhecido = 1; it.comecou = 1;
    it.situacao = AG_ENCERRADA; snprintf(it.dataUlt, sizeof it.dataUlt, "2026-12-01");
    CONFERE(!visivel(&it), "encerrada fica fora");
    it.situacao = AG_CANCELADA;
    CONFERE(!visivel(&it), "cancelada fica fora");
    it.situacao = AG_ENCERRADA; snprintf(it.dataProx, sizeof it.dataProx, "2026-12-20");
    CONFERE(visivel(&it), "encerrada com o final ainda por vir fica");
    memset(&it, 0, sizeof it); it.conhecido = 1; it.comecou = 1; it.situacao = AG_VOLTANDO;
    snprintf(it.dataUlt, sizeof it.dataUlt, "2025-06-01");
    CONFERE(visivel(&it), "voltando, ultimo ha 6 meses: fica");
    snprintf(it.dataUlt, sizeof it.dataUlt, "2023-06-01");
    CONFERE(!visivel(&it), "voltando, ultimo ha 3 anos: fora");
    it.situacao = AG_PRODUCAO;
    CONFERE(visivel(&it), "em producao fica");
    it.comecou = 0;
    CONFERE(!visivel(&it), "nunca comecada (so na lista): fora");
    it.lembrete = 1;
    CONFERE(visivel(&it), "com lembrete fica mesmo sem comecar");
    it.lembrete = 0; it.comecou = 1;
    it.situacao = AG_DESCONHECIDA; it.dataUlt[0] = 0;
    CONFERE(!visivel(&it), "desconhecida sem nada: fora");
    it.conhecido = 0;
    CONFERE(visivel(&it), "ainda nao buscada: fica (buscando)");
    memset(&it, 0, sizeof it); it.conhecido = 1; it.filme = 1;
    CONFERE(!visivel(&it), "filme lancado: fora");
    it.lanc = AG_LANC_EM_CARTAZ;
    CONFERE(visivel(&it), "filme em cartaz: fica");
    it.lanc = AG_LANC_DIGITAL; snprintf(it.dataProx, sizeof it.dataProx, "2027-01-05");
    CONFERE(visivel(&it), "filme com streaming por vir: fica");
    agenda_definir_hoje(NULL); }

  if (falhas) { printf("FALHOU: %d\n", falhas); return 1; }
  puts("PASS: agenda (datas, situacao, parse do TMDB, lembretes, perfis).");
  return 0;
}
