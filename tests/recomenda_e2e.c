// THE REAL CLIENT AGAINST THE REAL SERVER.
//
// tests/recomenda.c intercepts the network and proves the LOGIC; this one
// proves the PROTOCOL — that the URL, the headers, the POST body and the ETag
// are the ones the Worker expects. They are different things, and a double
// only confirms what whoever wrote it already believed.
//
// Needs the local server up:
//   cd servidor/recomendacoes && npx wrangler@4 dev --local --port 8799
// Without it the test EXITS SAYING IT SKIPPED, not failing: the suite cannot
// depend on a service that only exists on the machine of whoever brought it up.
//
// THE IDENTITY IS SHORT-CIRCUITED as in servidor/recomendacoes/teste.sh: a
// line in `sessao` with the SHA-256 of "<via>:<token>" spares the call to
// Supabase, which is the only point of the service that talks to the internet.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NV_REC_URL "http://127.0.0.1:8799"
#include "../src/recomenda.c"

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHA: " __VA_ARGS__); \
                                         printf("\n"); } } while (0)

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  const char *cab[3];
  char *saude;

  if (!dir || !dir[0]) {
    printf("recomenda_e2e: NUVIO_DADOS nao esta no ambiente; recusando rodar\n");
    return 2;
  }
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) {
    printf("recomenda_e2e: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           dados_dir(), dir);
    return 2;
  }
  rede_preparar();
  saude = rede_baixar(NV_REC_URL "/v1/saude", 4);
  if (!saude || !strstr(saude, "\"ok\"")) {
    free(saude);
    printf("recomenda_e2e: servidor local fora do ar; PULADO\n");
    return 0;
  }
  free(saude);

  // The user's session is read from disk by sessao_iniciar: line 1 token,
  // line 2 refresh, line 3 "anonima".
  dados_gravar("sessao.txt", "tok-e2e\n\n0\n");
  sessao_iniciar();
  CONFERE(sessao_token()[0] != 0, "sessao_token devolveu vazio");
  if (!mtx) mtx = SDL_CreateMutex();

  CONFERE(identidade(cab), "identidade montou os cabecalhos");
  CONFERE(strstr(cab[0], "Bearer tok-e2e") != NULL, "Authorization: [%s]", cab[0]);
  CONFERE(!strcmp(cab[1], "X-Nuvio-Auth: nuvio"), "via: [%s]", cab[1]);

  CONFERE(registrar(cab), "POST /v1/eu registrou");
  CONFERE(!strcmp(meuId, "nuvio:e2e"), "id devolvido pelo servidor: [%s]", meuId);

  lerContatos(cab);
  printf("contatos: %d\n", nContatos);
  CONFERE(nContatos >= 1, "o vinculo do .sh apareceu na lista de contatos");

  // First read: the server responds 200 and sends an ETag.
  CONFERE(lerRecs(cab) == 1, "GET /v1/rec respondeu");
  printf("recebidas: %d, cursor %lld, etag %s\n", nItens, cursor, etagRec);
  CONFERE(etagRec[0] == '"', "ETag veio do servidor: [%s]", etagRec);
  CONFERE(nItens >= 1, "a recomendacao plantada pelo .sh chegou (%d)", nItens);
  CONFERE(cursor > 0, "o cursor avancou: %lld", cursor);
  CONFERE(recomenda_n_novas() >= 1, "ela conta para o selo: %d",
          recomenda_n_novas());
  { RecItem r;
    if (recomenda_item(0, &r)) {
      printf("primeira: #%lld \"%s\" de %s, modelo %d\n", r.id, r.titulo,
             r.deNome, r.modelo);
      CONFERE(!strcmp(r.imdb, "tt0111161"), "imdb: [%s]", r.imdb);
      CONFERE(!strcmp(r.titulo, "Um Sonho de Liberdade"), "titulo: [%s]", r.titulo);
      CONFERE(!strcmp(r.deNome, "Amigo E2E"), "quem mandou: [%s]", r.deNome);
      CONFERE(!strcmp(r.ano, "1994"), "ano: [%s]", r.ano);
      CONFERE(r.modelo == 2, "modelo: %d", r.modelo);
      CONFERE(r.criado > 0, "criado: %lld", r.criado);
      // THE RATING AND THE PHOTO COME IN THE SAME JSON, and this is the only test
      // that proves it against the Worker's SQL: `nota` comes from the `rec`
      // row and `deAvatar` from the JOIN with `pessoa`. Empty here is the
      // right thing — the identity is a Nuvio account, which does not expose a
      // photo in the verification.
      CONFERE(r.nota == 88, "nota em centesimos: %d", r.nota);
      CONFERE(!r.deAvatar[0], "conta Nuvio chega sem foto: [%s]", r.deAvatar);
    } }

  // Send back, through the path the interface uses.
  { CatItem ci;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt0068646");
    snprintf(ci.tipo, sizeof ci.tipo, "%s", "movie");
    snprintf(ci.titulo, sizeof ci.titulo, "%s", "O Poderoso Chefão");
    snprintf(ci.meta, sizeof ci.meta, "%s", "1972 · 2h55");
    ci.nota = 92;
    CONFERE(recomenda_enviar(&ci, "nuvio:e2e-b", 4, ""), "enviar enfileirou");
    enviarFila(cab);
    CONFERE(recomenda_envio_estado() == REC_ENVIO_OK,
            "o servidor aceitou o envio (estado %d)", recomenda_envio_estado()); }

  // And mark as seen, which is what the Social tab does on opening.
  recomenda_marcar_vistas();
  confirmarVistas(cab);
  CONFERE(nVistoFila == 0, "a fila de vistas foi despachada");

  // Second read, with the same ETag: it MUST be 304, and the list does not change.
  { int antes = nItens;
    long long cursorAntes = cursor;
    CONFERE(lerRecs(cab) == 1, "a segunda consulta respondeu");
    CONFERE(nItens == antes, "a segunda consulta nao mexeu na lista");
    CONFERE(cursor == cursorAntes, "a segunda consulta nao mexeu no cursor"); }

  printf(falhas ? "recomenda_e2e: %d falhas\n" : "recomenda_e2e: ok\n", falhas);
  return falhas ? 1 : 0;
}
