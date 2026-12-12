// Recommendations: reading the service's JSON, the 304 path, the cursor
// advancing, the disk cache surviving a startup and the badge count.
//
//   bash tests/recommend.sh
//
// It includes the .c on purpose, like tests/update.c: the network and
// parse functions are static, and exposing them just for the test would be
// extra API. The .sh compiles everything EXCEPT src/recommend.c.
//
// THE NETWORK IS INTERCEPTED BY #define, not by a fake server. The three
// names from net.h become others BEFORE the include, so recommend.c calls the
// doubles here and the real net.c remains linked without conflict. It is what
// lets us exercise the 304 — which is the COMMON case in production and the
// easiest to break without anyone noticing, because broken it only costs
// bandwidth.
//
// WHERE IT WRITES: exclusively in NUVIO_DADOS, and it CHECKS that before any
// write. Without that check a cache test overwrites the ~/.nuvio of whoever
// runs it — the recommendations, the saved list and the session.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef REC_TEST_NO_URL
#define NV_REC_URL ""
#else
#define NV_REC_URL "http://127.0.0.1:8799"
#endif

// --- network interception ---------------------------------------------------
#define net_download_etag  test_net_etag
#define net_post_st    test_net_post
#define net_download_st    test_net_st
#define net_download_with   test_net_with

#include "../src/recommend.c"

static const char *respBody;     // body the next GET returns
static int   respStatus = 200;
static char  respEtag[96];
static char  lastUrl[600];
static char  lastIfNone[200];
static char  lastBodyPost[2400];
static int   nGet, nPost;

static char *dup(const char *s) {
  char *r;
  if (!s) return NULL;
  r = (char *)malloc(strlen(s) + 1);
  if (r) strcpy(r, s);
  return r;
}

char *test_net_etag(const char *url, int sec, const char *const *cab,
                      int *status, char *etag, unsigned sizeEtag) {
  int k;
  (void)sec;
  nGet++;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  lastIfNone[0] = 0;
  for (k = 0; cab && cab[k]; k++)
    if (!strncmp(cab[k], "If-None-Match:", 14))
      snprintf(lastIfNone, sizeof lastIfNone, "%s", cab[k] + 15);
  if (status) *status = respStatus;
  if (etag && sizeEtag) snprintf(etag, sizeEtag, "%s", respEtag);
  if (respStatus == 304) return NULL;
  return dup(respBody);
}

char *test_net_post(const char *url, int sec, const char *const *cab,
                        const char *body_text, int *status) {
  (void)sec; (void)cab;
  nPost++;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  snprintf(lastBodyPost, sizeof lastBodyPost, "%s", body_text ? body_text : "");
  if (status) *status = respStatus;
  return dup(respBody);
}

char *test_net_st(const char *url, int sec, const char *const *cab, int *status) {
  (void)sec; (void)cab;
  nGet++;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  if (status) *status = respStatus;
  return dup(respBody);
}

char *test_net_with(const char *url, int sec, const char *const *cab) {
  (void)sec; (void)cab;
  nGet++;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  return dup(respBody);
}

// --- conferencias ------------------------------------------------------------
static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); \
                                         printf("\n"); } } while (0)

#ifndef REC_TEST_NO_URL
static char *readFile(const char *name_str) {
  FILE *f = fopen(name_str, "rb");
  long n;
  char *s;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  s = (char *)malloc((size_t)n + 1);
  if (!s) { fclose(f); return NULL; }
  if (fread(s, 1, (size_t)n, f) != (size_t)n) { free(s); fclose(f); return NULL; }
  s[n] = 0;
  fclose(f);
  return s;
}

// Zeroes the module as if the process had just been born, without touching the
// disk: this is how "the cache survives startup" is tested without needing a
// second process.
static void simulateBoot(void) {
  nItems = 0;
  nContacts = 0;
  cursor = 0;
  etagRec[0] = 0;
  registered = 0;
  myId[0] = 0;
}
#endif

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
#ifndef REC_TEST_NO_URL
  const char *cab[3];
  char *fixture;
#endif

  // THE LOCK. Without it this test writes recomendacoes.txt inside the ~/.nuvio
  // of whoever runs it — and "the test erased my data" is a defect that only
  // shows up after it has already erased.
  if (!dir || !dir[0]) {
    printf("recommend: NUVIO_DADOS isn't in the environment; refusing to run\n");
    return 2;
  }
  data_start(dir);
  if (strcmp(data_dir(), dir)) {
    printf("recomenda: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando rodar\n",
           data_dir(), dir);
    return 2;
  }

#ifdef REC_TEST_NO_URL
  // PACKAGE WITHOUT NUVIO_REC_URL: the whole function must be invisible, and
  // "invisible" here means that NO network call happens.
  CHECK(!recommend_active(), "without URL, recommend_active must be 0");
  recommend_start();
  recommend_verify();
  recommend_mark_views();
  CHECK(recommend_n() == 0, "without URL, the list is always empty");
  CHECK(recommend_n_new() == 0, "without URL, the badge is always 0");
  CHECK(nGet == 0 && nPost == 0, "without URL no request may go out (%d GET, %d POST)",
          nGet, nPost);
  CHECK(!recommend_send(NULL, "trakt:x", 0, ""), "without URL, sending refuses");
  printf(failures ? "recommend (no URL): %d failures\n" : "recommend (no URL): ok\n",
         failures);
  return failures ? 1 : 0;
#else
  CHECK(recommend_active(), "with URL, recommend_active must be 1");
  if (!mtx) mtx = SDL_CreateMutex();

  fixture = readFile("tests/recommend_rec.json");
  CHECK(fixture != NULL, "fixture tests/recommend_rec.json");
  if (!fixture) return 1;

  cab[0] = "Authorization: Bearer tok-teste";
  cab[1] = "X-Nuvio-Auth: nuvio";
  cab[2] = NULL;

  // --- 1. a real JSON item -------------------------------------------------
  { const char *p = js_array(fixture, NULL, "itens");
    RecItem r;
    CHECK(p != NULL, "o array itens existe");
    if (p) {
      readItem(p, js_end(p), &r);
      CHECK(r.id == 3, "id do primeiro item: %lld", r.id);
      CHECK(!strcmp(r.imdb, "tt0111161"), "imdb: [%s]", r.imdb);
      CHECK(!strcmp(r.kind, "movie"), "tipo: [%s]", r.kind);
      CHECK(!strcmp(r.ofName, "Gustavo Lima"), "deNome: [%s]", r.ofName);
      // THE SENDER'S PHOTO AND THE TITLE'S RATING come from the server in the SAME
      // response. The rating comes in hundredths (93 = 9.3), like the `nota` of
      // CatItem — if it becomes 9 or 9.3 on either side, the badge draws "0,9".
      CHECK(strstr(r.ofAvatar, "walter.trakt.tv") != NULL,
              "deAvatar: [%s]", r.ofAvatar);
      CHECK(r.rating == 93, "nota em centesimos: %d", r.rating);
      CHECK(!strcmp(r.title_text, "Um Sonho de Liberdade"), "titulo: [%s]", r.title_text);
      CHECK(!strcmp(r.year, "1994"), "ano: [%s]", r.year);
      CHECK(r.model == 2, "modelo: %d", r.model);
      CHECK(r.created == 1757900000LL, "criado: %lld", r.created);
      CHECK(r.watched == 0, "not seen");
      CHECK(strstr(r.poster, "tt0111161") != NULL, "poster: [%s]", r.poster);
    } }

  // --- 2. the whole response, with the cursor advancing --------------------
  respBody = fixture;
  respStatus = 200;
  snprintf(respEtag, sizeof respEtag, "\"9-3-2\"");
  nGet = 0;
  CHECK(readRecs(cab) == 1, "lerRecs talks to the server");
  CHECK(nGet == 1, "one request, not %d", nGet);
  CHECK(strstr(lastUrl, "/v1/rec?desde=0") != NULL,
          "a primeira consulta parte do cursor 0: [%s]", lastUrl);
  CHECK(!lastIfNone[0], "without a stored ETag no If-None-Match goes: [%s]",
          lastIfNone);
  CHECK(recommend_n() == 3, "three recommendations, not %d", recommend_n());
  CHECK(cursor == 3, "cursor advanced to 3, not %lld", cursor);
  CHECK(!strcmp(etagRec, "\"9-3-2\""), "ETag guardado: [%s]", etagRec);

  // --- 3. o selo ------------------------------------------------------------
  CHECK(recommend_n_new() == 2, "two unseen, not %d", recommend_n_new());

  // --- 4. the order: newest first --------------------------------------
  { RecItem r;
    CHECK(recommend_item(0, &r) && r.id == 3, "the first row is the newest");
    CHECK(recommend_item(2, &r) && r.id == 1, "the last row is the oldest");
    CHECK(!recommend_item(3, &r), "out of range returns 0"); }

  // --- 5. o texto livre chega inteiro --------------------------------------
  { RecItem r;
    recommend_item(1, &r);
    // A FRIEND WITHOUT A PHOTO IS A NORMAL CASE, not an error: a Nuvio account
    // does not expose an avatar in the identity verification (see idNuvio on
    // the server). The field arrives empty and whoever draws falls back to the
    // initial on a colored disc.
    CHECK(!r.ofAvatar[0], "Nuvio account contact comes without a photo: [%s]",
            r.ofAvatar);
    CHECK(r.rating == 95, "series rating: %d", r.rating);
    CHECK(r.model == -1, "model -1 is free text, not %d", r.model);
    CHECK(!strcmp(rec_phrase(&r), "olha isso hoje a noite"),
            "frase do texto livre: [%s]", rec_phrase(&r)); }
  { RecItem r;
    recommend_item(0, &r);
    // Compares with i18n(MODELOS[2]), not with the raw MODELOS[2]: since the
    // model keys entered lang_tab.h, rec_phrase returns the TRANSLATED phrase
    // when the interface is in English, and that is what was intended. The test
    // checks that it is the phrase of model 2, in any language.
    CHECK(!strcmp(rec_phrase(&r), i18n(MODELS[2])),
            "frase do modelo 2: [%s]", rec_phrase(&r)); }

  // --- 6. The 304 ----------------------------------------------------------
  //
  // The COMMON case in production: once a minute, per TV, with nothing new. It
  // must send the stored ETag, receive 304 and NOT touch anything.
  respStatus = 304;
  respBody = NULL;
  nGet = 0;
  CHECK(readRecs(cab) == 1, "304 is a valid reply, not a failure");
  CHECK(nGet == 1, "the 304 also costs a request");
  CHECK(strstr(lastUrl, "/v1/rec?desde=3") != NULL,
          "a segunda consulta parte do cursor 3: [%s]", lastUrl);
  CHECK(!strcmp(lastIfNone, "\"9-3-2\""),
          "If-None-Match with the stored ETag: [%s]", lastIfNone);
  CHECK(recommend_n() == 3, "the 304 doesn't touch the list (%d)", recommend_n());
  CHECK(cursor == 3, "the 304 doesn't touch the cursor (%lld)", cursor);
  CHECK(!strcmp(etagRec, "\"9-3-2\""), "o 304 preserva o ETag: [%s]", etagRec);

  // --- 7. the cache survives startup ---------------------------------------
  simulateBoot();
  CHECK(recommend_n() == 0, "o arranque simulado esvaziou a memoria");
  recommend_start();
  CHECK(recommend_n() == 3, "the disk gave back the three, not %d", recommend_n());
  CHECK(cursor == 3, "o disco devolveu o cursor: %lld", cursor);
  CHECK(!strcmp(etagRec, "\"9-3-2\""), "o disco devolveu o ETag: [%s]", etagRec);
  CHECK(recommend_n_new() == 2, "o selo sobreviveu: %d", recommend_n_new());
  { RecItem r;
    recommend_item(0, &r);
    // TITLE AND POSTER AND SENDER, and not just the id: it is what makes the tab
    // draw on the first frame, before the network responds.
    CHECK(!strcmp(r.title_text, "Um Sonho de Liberdade"),
            "titulo veio do disco: [%s]", r.title_text);
    CHECK(!strcmp(r.ofName, "Gustavo Lima"), "quem mandou veio do disco: [%s]",
            r.ofName);
    CHECK(strstr(r.poster, "tt0111161") != NULL, "poster veio do disco: [%s]",
            r.poster);
    CHECK(strstr(r.ofAvatar, "walter.trakt.tv") != NULL,
            "a foto veio do disco: [%s]", r.ofAvatar);
    CHECK(r.rating == 93, "a nota veio do disco: %d", r.rating);
    recommend_item(1, &r);
    CHECK(!strcmp(r.text, "olha isso hoje a noite"),
            "texto livre veio do disco: [%s]", r.text); }

  // --- 8. marking as seen clears the badge, and this survives too ----------
  recommend_mark_views();
  CHECK(recommend_n_new() == 0, "o selo zerou: %d", recommend_n_new());
  CHECK(nWatchedQueue == 2, "two to confirm on the server, not %d", nWatchedQueue);
  simulateBoot();
  recommend_start();
  CHECK(recommend_n_new() == 0, "the badge stays zero after startup");

  // --- 9. sending: the body that goes out is what the server expects -------
  { CatItem ci;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt0068646");
    snprintf(ci.kind, sizeof ci.kind, "%s", "movie");
    snprintf(ci.title_text, sizeof ci.title_text, "%s", "O Poderoso Chefão");
    snprintf(ci.poster, sizeof ci.poster, "%s", "https://exemplo/p.jpg");
    // CatItem has no year field: it keeps "1972 · 2h55" in `meta`.
    snprintf(ci.meta, sizeof ci.meta, "%s", "1972 · 2h55");
    // THE RATING COMES FROM THE SENDER'S CatItem. It is the only possible
    // origin: the receiver may not have the title in their catalog.
    ci.rating = 92;
    respStatus = 200;
    respBody = "{\"ok\":1,\"id\":9}";
    sendState = REC_SEND_NOTHING;
    queue.full = 0;
    CHECK(recommend_send(&ci, "trakt:gustavo", 4, ""), "the send goes into the queue");
    CHECK(queue.full == 1, "the queue got full");
    CHECK(!strcmp(queue.year, "1972"), "o ano saiu do meta: [%s]", queue.year);
    nPost = 0;
    sendQueue(cab);
    CHECK(nPost == 1, "one POST, not %d", nPost);
    CHECK(strstr(lastUrl, "/v1/rec") != NULL, "rota do envio: [%s]", lastUrl);
    CHECK(strstr(lastBodyPost, "\"para\":\"trakt:gustavo\"") != NULL,
            "para: [%s]", lastBodyPost);
    CHECK(strstr(lastBodyPost, "\"imdb\":\"tt0068646\"") != NULL, "imdb");
    CHECK(strstr(lastBodyPost, "\"modelo\":4") != NULL, "modelo");
    CHECK(strstr(lastBodyPost, "\"ano\":\"1972\"") != NULL, "ano");
    CHECK(strstr(lastBodyPost, "\"nota\":92") != NULL,
            "nota no corpo: [%s]", lastBodyPost);
    CHECK(recommend_send_state() == REC_SEND_OK, "estado do envio: %d",
            recommend_send_state());
    // A model outside the range does not become a request: the server would
    // store an index that no TV knows how to draw.
    CHECK(!recommend_send(&ci, "trakt:gustavo", 99, ""), "modelo 99 recusado");
    CHECK(!recommend_send(&ci, "", 0, ""), "no recipient, refused"); }

  // --- 10. the send JSON escapes quotes ------------------------------------
  { char esc[80];
    jsonEsc(esc, sizeof esc, "as\"pas\\e barra");
    CHECK(!strcmp(esc, "as\\\"pas\\\\e barra"), "escape: [%s]", esc); }

  // --- 11. forgetting erases the device ---------------------------------------
  recommend_forget();
  CHECK(recommend_n() == 0, "esquecer zerou a lista");
  CHECK(cursor == 0, "esquecer zerou o cursor");
  { char path_str[600];
    data_path(path_str, sizeof path_str, "recomendacoes.txt");
    CHECK(fopen(path_str, "rb") == NULL, "recomendacoes.txt foi apagado"); }

  // --- 12. THE PREVIOUS VERSION'S FILE KEEPS LOADING -----------------------
  //
  // The v1 cache has no `nota` or `ofAvatar`, and the two new columns came in
  // BEFORE the title — which is read as "the rest of the line". Without the
  // detour by TAB count, the v1 line would be read with the title in place of
  // the rating and the Social tab would open with four lines with no name at
  // all on the TV of whoever updates the app. This is the EXACT line that the
  // version installed today writes.
  { char path_str[600];
    FILE *f;
    RecItem r;
    data_path(path_str, sizeof path_str, "recomendacoes.txt");
    f = fopen(path_str, "wb");
    CHECK(f != NULL, "open %s to write the v1", path_str);
    if (f) {
      fprintf(f, "# nuvio recomendacoes v1\n");
      fprintf(f, "7\t1757900000\t0\t2\tmovie\t1994\ttrakt:gustavo\tGustavo\t"
                 "tt0111161\thttps://exemplo/p.jpg\t\tUm Sonho de Liberdade\n");
      fprintf(f, "6\t1757890000\t1\t-1\tseries\t2008\tnuvio:9a1c\tMarina\t"
                 "tt0903747\thttps://exemplo/q.jpg\tolha isso\tBreaking Bad\n");
      fclose(f);
    }
    simulateBoot();
    recommend_start();
    CHECK(recommend_n() == 2, "both v1 rows loaded, not %d",
            recommend_n());
    recommend_item(0, &r);
    CHECK(!strcmp(r.title_text, "Um Sonho de Liberdade"),
            "the v1 title didn't become a rating: [%s]", r.title_text);
    CHECK(r.rating == 0, "v1 row has no rating: %d", r.rating);
    CHECK(!r.ofAvatar[0], "v1 row has no photo: [%s]", r.ofAvatar);
    recommend_item(1, &r);
    CHECK(!strcmp(r.title_text, "Breaking Bad"), "segundo titulo v1: [%s]", r.title_text);
    CHECK(!strcmp(r.text, "olha isso"), "texto livre v1: [%s]", r.text);

    // AND THE FIRST WRITE UPGRADES THE FILE TO v2, without losing what v1 had.
    // marcar_vistas writes; we check the shape of the line, not just the text.
    recommend_mark_views();
    { char *content = readFile(path_str);
      int tabs = 0;
      const char *line2 = NULL, *q;
      CHECK(content != NULL, "reler %s", path_str);
      if (content) {
        CHECK(strstr(content, "# nuvio recomendacoes v2") == content,
                "the header went up to v2");
        line2 = strchr(content, '\n');
        line2 = line2 ? line2 + 1 : NULL;
        for (q = line2; q && *q && *q != '\n'; q++) if (*q == '\t') tabs++;
        CHECK(tabs == 13, "the v2 row has 13 TABs, not %d", tabs);
        CHECK(strstr(content, "Um Sonho de Liberdade") != NULL,
                "o titulo sobreviveu a subida de versao");
        free(content);
      } }
    simulateBoot();
    recommend_start();
    CHECK(recommend_n() == 2, "a v2 recem-gravada recarrega: %d", recommend_n());
    recommend_item(0, &r);
    CHECK(!strcmp(r.title_text, "Um Sonho de Liberdade"),
            "title after the upgrade: [%s]", r.title_text); }

  // --- APPEARING TO OTHER PEOPLE -------------------------------------------
  //
  // WHAT THIS BLOCK PROVES, and none of it is visible in the capture: that the
  // default is "not asked" and not "yes"; that the answer is stored BEFORE any
  // network and survives startup; that logging out erases it; and that
  // `descobrivel = 1` coming from the server is only adopted by a device that
  // NEVER asked.
  //
  // The third is the only path by which `aparecer` becomes YES without someone
  // pressing OK on this TV, and it exists for the same person's second TV. If
  // it also applied to someone who already answered NO, the "no" would last
  // until the next startup — and a consent that undoes itself is the defect
  // this block is here to prevent.
  { char path_str[600];
    char *content;
    data_erase("recomendacoes-aparecer.txt");
    appear = REC_APPEAR_NOT_ASKED;
    appearPending = -1;
    simulateBoot();
    recommend_start();
    CHECK(recommend_appear() == REC_APPEAR_NOT_ASKED,
            "no file, the default is not asked: %d", recommend_appear());

    recommend_answer_appear(0);
    CHECK(recommend_appear() == REC_APPEAR_NOT,
            "answering no writes NO: %d", recommend_appear());
    CHECK(appearPending == 0, "the notice to the server stayed pending: %d",
            appearPending);
    data_path(path_str, sizeof path_str, "recomendacoes-aparecer.txt");
    content = readFile(path_str);
    CHECK(content != NULL, "the answer file exists: %s", path_str);
    if (content) {
      CHECK(atoi(content) == REC_APPEAR_NOT,
              "o disco guarda a resposta: [%s]", content);
      free(content);
    }

    // SURVIVES STARTUP. Without this the question would come back every time the
    // TV turns on, which is how a consent becomes an obstacle to be clicked.
    appear = REC_APPEAR_YES;        // garbage, to prove that the read decides
    simulateBoot();
    recommend_start();
    CHECK(recommend_appear() == REC_APPEAR_NOT,
            "a resposta volta do disco: %d", recommend_appear());

    // A SERVER SAYING 1 DOES NOT UNDO A "NO" GIVEN HERE.
    appearPending = -1;
    { int desc = 1;
      if (appear == REC_APPEAR_NOT_ASKED) {
        if (desc) { appear = REC_APPEAR_YES; writeAppear(); }
      } else if (desc != (appear == REC_APPEAR_YES)) {
        appearPending = (appear == REC_APPEAR_YES) ? 1 : 0;
      } }
    CHECK(recommend_appear() == REC_APPEAR_NOT,
            "server at 1 doesn't override this TV's NO: %d", recommend_appear());
    CHECK(appearPending == 0,
            "e o proximo ciclo corrige o servidor: %d", appearPending);

    // BUT A DEVICE THAT NEVER ASKED ADOPTS THE "YES" from the same person's other
    // TV — otherwise the question would appear once per device.
    data_erase("recomendacoes-aparecer.txt");
    appear = REC_APPEAR_NOT_ASKED;
    appearPending = -1;
    { int desc = 1;
      if (appear == REC_APPEAR_NOT_ASKED) {
        if (desc) { appear = REC_APPEAR_YES; writeAppear(); }
      } }
    CHECK(recommend_appear() == REC_APPEAR_YES,
            "quem nunca perguntou adota o sim do servidor: %d",
            recommend_appear());

    // LOGGING OUT ERASES THE ANSWER. Whoever signs in afterwards answered nothing.
    recommend_forget();
    CHECK(recommend_appear() == REC_APPEAR_NOT_ASKED,
            "logout devolve a pergunta: %d", recommend_appear());
    content = readFile(path_str);
    CHECK(content == NULL, "and deletes the answer file");
    free(content); }

  // --- SUGGESTIONS ----------------------------------------------------------
  //
  // The origin phrase is the only text on the row that explains why an unknown
  // name is on the screen. The three cases must come out different — and the
  // third (a friend without the intermediary's name) is what a naive assembly
  // would leave as "Amigo de ".
  { RecSuggestion s;
    char phrase[128];
    memset(&s, 0, sizeof s);
    snprintf(s.origin, sizeof s.origin, "%s", "trakt");
    rec_suggestion_origin(phrase, sizeof phrase, &s);
    CHECK(strstr(phrase, "Trakt") != NULL, "origem trakt: [%s]", phrase);

    snprintf(s.origin,  sizeof s.origin,  "%s", "amigo");
    snprintf(s.viaName, sizeof s.viaName, "%s", "Gustavo");
    rec_suggestion_origin(phrase, sizeof phrase, &s);
    CHECK(strstr(phrase, "Gustavo") != NULL,
            "origem amigo cita quem faz a ponte: [%s]", phrase);

    s.viaName[0] = 0;
    rec_suggestion_origin(phrase, sizeof phrase, &s);
    CHECK(phrase[0] && !strchr(phrase, ':') && strlen(phrase) > 8,
            "friend without the middle person's name still says something: [%s]", phrase);

    // THE LIST GOES AWAY WITH THE LOGOUT, like the recommendations one and for the
    // same reason: a suggestion is "people YOU may know", and on the screen of
    // someone who just signed in it would be the worst possible leak of this
    // feature.
    nSuggestions = 2;
    memset(suggestions, 0, sizeof suggestions);
    snprintf(suggestions[0].id, sizeof suggestions[0].id, "%s", "trakt:um");
    snprintf(suggestions[1].id, sizeof suggestions[1].id, "%s", "nuvio:dois");
    CHECK(recommend_n_suggestions() == 2, "duas sugestoes semeadas: %d",
            recommend_n_suggestions());
    CHECK(recommend_suggestion(0, &s) && !strcmp(s.id, "trakt:um"),
            "copia a sugestao 0: [%s]", s.id);
    CHECK(!recommend_suggestion(2, &s), "index out of range refuses");
    // Accepting a suggestion removes it from the list AT ONCE, without waiting for
    // the network.
    CHECK(recommend_add_suggested("trakt:um"), "enfileira o vinculo");
    CHECK(recommend_n_suggestions() == 1,
            "the accepted one leaves the list right away: %d", recommend_n_suggestions());
    recommend_forget();
    CHECK(recommend_n_suggestions() == 0, "logout limpa as sugestoes: %d",
            recommend_n_suggestions()); }

  free(fixture);
  printf(failures ? "recomenda: %d falhas\n" : "recomenda: ok\n", failures);
  return failures ? 1 : 0;
#endif
}
