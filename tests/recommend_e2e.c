// THE REAL CLIENT AGAINST THE REAL SERVER.
//
// tests/recommend.c intercepts the network and proves the LOGIC; this one
// proves the PROTOCOL — that the URL, the headers, the POST body and the ETag
// are the ones the Worker expects. They are different things, and a double
// only confirms what whoever wrote it already believed.
//
// Needs the local server up:
//   cd server/recommendations && npx wrangler@4 dev --local --port 8799
// Without it the test EXITS SAYING IT SKIPPED, not failing: the suite cannot
// depend on a service that only exists on the machine of whoever brought it up.
//
// THE IDENTITY IS SHORT-CIRCUITED as in server/recommendations/teste.sh: a
// line in `sessao` with the SHA-256 of "<via>:<token>" spares the call to
// Supabase, which is the only point of the service that talks to the internet.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NV_REC_URL "http://127.0.0.1:8799"
#include "../src/recommend.c"

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); \
                                         printf("\n"); } } while (0)

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  const char *cab[3];
  char *health;

  if (!dir || !dir[0]) {
    printf("recommend_e2e: NUVIO_DADOS isn't in the environment; refusing to run\n");
    return 2;
  }
  data_start(dir);
  if (strcmp(data_dir(), dir)) {
    printf("recomenda_e2e: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           data_dir(), dir);
    return 2;
  }
  net_prepare();
  health = net_download(NV_REC_URL "/v1/saude", 4);
  if (!health || !strstr(health, "\"ok\"")) {
    free(health);
    printf("recomenda_e2e: servidor local fora do ar; PULADO\n");
    return 0;
  }
  free(health);

  // The user's session is read from disk by session_start: line 1 token,
  // line 2 refresh, line 3 "anonima".
  data_write("sessao.txt", "tok-e2e\n\n0\n");
  session_start();
  CHECK(session_token()[0] != 0, "sessao_token returned empty");
  if (!mtx) mtx = SDL_CreateMutex();

  CHECK(identity(cab), "identidade montou os cabecalhos");
  CHECK(strstr(cab[0], "Bearer tok-e2e") != NULL, "Authorization: [%s]", cab[0]);
  CHECK(!strcmp(cab[1], "X-Nuvio-Auth: nuvio"), "via: [%s]", cab[1]);

  CHECK(register_(cab), "POST /v1/eu registrou");
  CHECK(!strcmp(myId, "nuvio:e2e"), "id returned by the server: [%s]", myId);

  readContacts(cab);
  printf("contatos: %d\n", nContacts);
  CHECK(nContacts >= 1, "the .sh link showed up in the contact list");

  // First read: the server responds 200 and sends an ETag.
  CHECK(readRecs(cab) == 1, "GET /v1/rec respondeu");
  printf("recebidas: %d, cursor %lld, etag %s\n", nItems, cursor, etagRec);
  CHECK(etagRec[0] == '"', "ETag veio do servidor: [%s]", etagRec);
  CHECK(nItems >= 1, "the recommendation planted by the .sh arrived (%d)", nItems);
  CHECK(cursor > 0, "o cursor avancou: %lld", cursor);
  CHECK(recommend_n_new() >= 1, "it counts for the badge: %d",
          recommend_n_new());
  { RecItem r;
    if (recommend_item(0, &r)) {
      printf("primeira: #%lld \"%s\" de %s, modelo %d\n", r.id, r.title_text,
             r.ofName, r.model);
      CHECK(!strcmp(r.imdb, "tt0111161"), "imdb: [%s]", r.imdb);
      CHECK(!strcmp(r.title_text, "Um Sonho de Liberdade"), "titulo: [%s]", r.title_text);
      CHECK(!strcmp(r.ofName, "Amigo E2E"), "quem mandou: [%s]", r.ofName);
      CHECK(!strcmp(r.year, "1994"), "ano: [%s]", r.year);
      CHECK(r.model == 2, "modelo: %d", r.model);
      CHECK(r.created > 0, "criado: %lld", r.created);
      // THE RATING AND THE PHOTO COME IN THE SAME JSON, and this is the only test
      // that proves it against the Worker's SQL: `nota` comes from the `rec`
      // row and `ofAvatar` from the JOIN with `pessoa`. Empty here is the
      // right thing — the identity is a Nuvio account, which does not expose a
      // photo in the verification.
      CHECK(r.rating == 88, "nota em centesimos: %d", r.rating);
      CHECK(!r.ofAvatar[0], "Nuvio account arrives without a photo: [%s]", r.ofAvatar);
    } }

  // Send back, through the path the interface uses.
  { CatItem ci;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt0068646");
    snprintf(ci.kind, sizeof ci.kind, "%s", "movie");
    snprintf(ci.title_text, sizeof ci.title_text, "%s", "O Poderoso Chefão");
    snprintf(ci.meta, sizeof ci.meta, "%s", "1972 · 2h55");
    ci.rating = 92;
    CHECK(recommend_send(&ci, "nuvio:e2e-b", 4, ""), "enviar enfileirou");
    sendQueue(cab);
    CHECK(recommend_send_state() == REC_SEND_OK,
            "o servidor aceitou o envio (estado %d)", recommend_send_state()); }

  // And mark as seen, which is what the Social tab does on opening.
  recommend_mark_views();
  confirmViews(cab);
  CHECK(nWatchedQueue == 0, "a fila de vistas foi despachada");

  // Second read, with the same ETag: it MUST be 304, and the list does not change.
  { int before = nItems;
    long long cursorBefore = cursor;
    CHECK(readRecs(cab) == 1, "a segunda consulta respondeu");
    CHECK(nItems == before, "the second query didn't touch the list");
    CHECK(cursor == cursorBefore, "the second query didn't touch the cursor"); }

  printf(failures ? "recomenda_e2e: %d falhas\n" : "recomenda_e2e: ok\n", failures);
  return failures ? 1 : 0;
}
