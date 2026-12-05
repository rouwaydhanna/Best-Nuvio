// THE HOME ROW ORDER, from registration to the first move.
//
// Report: "when I touch the home reordering it screws up, it throws the top one
// down and isn't saving properly". The cause wasn't the move: it was what
// happens AT THE FIRST move. `linhas[]` was born in REGISTRATION order — which
// is the order in which each row appeared — and the fixed ones ("Continuar
// assistindo", "Amigos assistindo") are registered by home.c after the catalog
// ones. While nobody reorders, fil_unir returns the identity and it doesn't
// show; at the first fil_mover the local order becomes authority and the whole
// home jumps to the registration order, dropping the fixed ones to the end.
#include "fileiras.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Doubles: the test doesn't bring up dados.c nor touch disk. The path returns
// NULL on purpose — that way carregar() exits early and the list starts empty,
// which is the state of someone who never opened the app.
static int usaArquivo;
int dados_gravar(const char *nome, const char *conteudo) {
  // WITH A FILE ON, IT REALLY WRITES. Without this the gravar/carregar pair can't
  // be tested: the write became a no-op and the re-read always returned the
  // previous file — a test that would pass with the write broken.
  if (usaArquivo) {
    char caminho[600];
    FILE *f;
    snprintf(caminho, sizeof caminho, "/tmp/%s", nome);
    f = fopen(caminho, "w");
    if (!f) return 0;
    fputs(conteudo, f);
    fclose(f);
    return 1;
  }
  (void)nome; (void)conteudo; return 1;
}
// NULL until the full-table test writes the real file: a line read from disk is
// born with vista=0, which is what separates "dead" from "hasn't assembled yet"
// in fileiras.c's rescue. Registering through the API would mark vista=1 and the
// test would measure something else.
char *dados_caminho(char *dst, unsigned tam, const char *nome) {
  if (!usaArquivo) { (void)dst; (void)tam; (void)nome; return NULL; }
  snprintf(dst, tam, "/tmp/%s", nome);
  return dst;
}
void fil_teste_recarregar(void);
void fil_teste_esquecer_vista(int i);

// The order the HOME draws: fixed first, catalog after.
static const char *DA_HOME[] = { "continuar", "amigos", "catA", "catB", "catC" };
#define N_HOME 5

static void conferir(const char *quando, const char *const *esperado, int n) {
  int i;
  for (i = 0; i < n; i++)
    if (strcmp(fil_chave(i), esperado[i])) {
      printf("FALHOU (%s): posicao %d e \"%s\", esperava \"%s\"\n",
             quando, i, fil_chave(i), esperado[i]);
      assert(0);
    }
}

// The home asks fil_unir in what order to draw; it returns the already-sorted
// keys, which is what the person sees on screen.
static void ordemDaHome(const char **saida) {
  int ord[16], q, k;
  q = fil_unir(DA_HOME, N_HOME, ord, 16);
  assert(q == N_HOME);
  for (k = 0; k < q; k++) saida[k] = DA_HOME[ord[k]];
}

int main(void) {
  const char *vista[N_HOME];
  int i;

  // REGISTRATION IN THE WRONG ORDER on purpose: it's the app's real order, in
  // which catalog rows come in through discovery and the fixed ones through
  // home.c afterwards.
  fil_registrar("catA", "Popular - Filme", "Cinemeta", "movie", -1);
  fil_registrar("catB", "Em alta", "TMDB", "movie", -1);
  fil_registrar("catC", "For You", "Xperience", "series", -1);
  fil_registrar("continuar", "Continuar assistindo", "", "", 9);
  fil_registrar("amigos", "Amigos assistindo", "", "", 6);
  assert(fil_n() == N_HOME);

  // Without a local order, the home doesn't change: fil_unir returns the identity.
  ordemDaHome(vista);
  for (i = 0; i < N_HOME; i++) assert(!strcmp(vista[i], DA_HOME[i]));
  puts("ok  sem ordem local a home fica como a descoberta entregou");

  // 1. THE SETTINGS LIST NOW MIRRORS THE HOME. Before this it showed
  //    catA, catB, catC, continuar, amigos — a list nobody sees on the home.
  fil_espelhar_ordem(DA_HOME, NULL, N_HOME);
  conferir("depois de espelhar", DA_HOME, N_HOME);
  puts("ok  Ajustes mostra a mesma ordem da home");

  // 2. THE FIRST MOVE MOVES ONE ROW, and doesn't reshuffle everything. Raises
  //    "catA" (index 2) one position: it swaps with "amigos" and nothing else
  //    changes. This is where "continuar" and "amigos" used to collapse to the
  //    end.
  assert(fil_mover(2, -1) == 1);
  { const char *esperado[] = { "continuar", "catA", "amigos", "catB", "catC" };
    conferir("depois de mover", esperado, N_HOME);
    ordemDaHome(vista);
    for (i = 0; i < N_HOME; i++)
      if (strcmp(vista[i], esperado[i])) {
        printf("FALHOU (home): posicao %d e \"%s\", esperava \"%s\"\n",
               i, vista[i], esperado[i]);
        assert(0);
      }
    assert(!strcmp(vista[0], "continuar")); }
  puts("ok  o primeiro movimento move uma fileira so");

  // 3. AFTER REORDERING, the person rules: mirroring becomes a no-op, otherwise
  //    the next home reassembly would undo their choice.
  fil_espelhar_ordem(DA_HOME, NULL, N_HOME);
  { const char *esperado[] = { "continuar", "catA", "amigos", "catB", "catC" };
    conferir("espelhar depois de mover", esperado, N_HOME); }
  puts("ok  espelhar nao desfaz a escolha da pessoa");

  // 4. A NEW ROW is neither lost nor steals the top: it goes at the end.
  fil_registrar("catD", "Netflix", "AIOStreams", "series", 12);
  { const char *comD[] = { "continuar", "amigos", "catA", "catB", "catC", "catD" };
    int ord[16], q, k;
    q = fil_unir(comD, 6, ord, 16);
    assert(q == 6);
    assert(!strcmp(comD[ord[0]], "continuar"));
    for (k = 0; k < q; k++) if (!strcmp(comD[ord[k]], "catD")) assert(k == 5); }
  puts("ok  fileira nova entra no fim");

  // 5. WHERE THE ROW CAME FROM. The report: "show what is a list and what is a
  //    catalog". The answer comes from the KEY, so it's tested without SDL,
  //    without network and without disk — and without depending on who
  //    registered first.
  assert(fil_origem_de("continue_watching") == FIL_ORIGEM_APP);
  assert(fil_origem_de("social_activity")   == FIL_ORIGEM_APP);
  assert(fil_origem_de("last_session")      == FIL_ORIGEM_APP);
  assert(fil_origem_de("collection_a24")    == FIL_ORIGEM_COLECAO);
  // A key that only STARTS similar isn't a collection: the prefix has to be exact.
  assert(fil_origem_de("collections_movie_x") == FIL_ORIGEM_CATALOGO);
  assert(fil_origem_de("com.linvo.cinemeta_movie_top") == FIL_ORIGEM_CATALOGO);
  // An empty key falls to the conservative handling, the same formaFixa already
  // gave: without a key, the card's shape isn't this screen's choice.
  assert(fil_origem_de("") == FIL_ORIGEM_APP);
  assert(fil_origem_de(NULL) == FIL_ORIGEM_APP);
  puts("ok  a origem sai da chave, e nao de um campo novo no arquivo");

  // 6. THE ORIGIN RULES THE CARD'S SHAPE. They're the same question and can't have
  //    two key lists: whoever adds a new synthetic key would have to remember
  //    both.
  for (i = 0; i < fil_n(); i++)
    assert(fil_aceita_tipo(i) == (fil_linha_origem(i) == FIL_ORIGEM_CATALOGO));
  puts("ok  so catalogo de addon escolhe a forma do card");

  // 7. WHAT GOES ALONG WITH THE ORIGIN. Addon and type: the FIRST one that knows
  //    fills in, because there are two registrars (discovery and home) and only
  //    one knows the addon. Count: the LAST one rules, because it's a snapshot
  //    of now.
  { int cat = -1;
    for (i = 0; i < fil_n(); i++) if (!strcmp(fil_chave(i), "catA")) cat = i;
    assert(cat >= 0);
    assert(!strcmp(fil_linha_addon(cat), "Cinemeta"));
    assert(!strcmp(fil_linha_conteudo(cat), "Filmes"));
    // Hasn't been assembled in this session yet: -1 is "don't know", not "empty".
    assert(fil_linha_itens(cat) == -1);
    // The home registers the SAME key without knowing the addon and with the count.
    fil_registrar("catA", "Popular", "", "movie", 11);
    assert(!strcmp(fil_linha_addon(cat), "Cinemeta"));   // nao foi apagado
    assert(fil_linha_itens(cat) == 11);
    fil_registrar("catA", "Popular", "OutroAddon", "movie", 12);
    assert(!strcmp(fil_linha_addon(cat), "Cinemeta"));   // o primeiro manda
    assert(fil_linha_itens(cat) == 12);                  // o ultimo manda
    // An app row has no addon or type, and that is information, not absence.
    for (i = 0; i < fil_n(); i++) if (!strcmp(fil_chave(i), "continuar")) cat = i;
    assert(!fil_linha_addon(cat)[0] && !fil_linha_conteudo(cat)[0]);
    assert(fil_linha_itens(cat) == 9); }
  puts("ok  addon e tipo: quem souber primeiro; contagem: quem souber por ultimo");

  // 8. REGISTERING AGAIN DOESN'T REWRITE THE FILE. Discovery registers the same
  //    keys every sync cycle and the count changes on almost all of them. If that
  //    bumped `revisao`, the home would reassemble forever — and the file would
  //    be rewritten in flash for nothing. It was the defect the flickering name
  //    already caused; the count is MUCH more likely to change than the name.
  { unsigned antes;
    // Flushes what was left pending from the steps above (the new key from step
    // 4), to measure ONLY the effect of registering again what already exists.
    fil_gravar_registro();
    antes = fil_revisao();
    for (i = 0; i < 5; i++) {
      fil_registrar("catA", "Popular", "Cinemeta", "movie", 10 + i);
      fil_gravar_registro();
    }
    assert(fil_revisao() == antes); }
  puts("ok  contagem nova nao reescreve o arquivo nem bumpa a revisao");


  // LAST, and on purpose: this case calls fil_esquecer() and restarts the list
  // from zero. In the middle of the file it knocked down the following tests,
  // which remain chained on the state left by the previous one.
  // A HALF-BUILT HOME DOESN'T DEMOTE WHAT IT DIDN'T SEE. Issue #30. A HALF-BUILT HOME DOESN'T DEMOTE WHAT IT DIDN'T SEE. Issue #30.
  //
  // At startup the home publishes in ~16 stages: the catalogs come in first and
  // the account's collections arrive AFTER all of them. Each of those stages
  // called this function. The old version rebuilt the whole list — the screen's
  // keys first, "everything else" behind — so each early stage pushed the
  // collection to the end, the row limit cut it, and once cut it never came back
  // to the screen to be promoted. The reporter could only bring it back by
  // turning it off and on by hand, and the next startup demoted it again.
  //
  // The assertion is about the POSITION of whoever is absent: "colecao" has to
  // stay at index 2 after a reassembly that only knows catB and catA.
  { const char *ordem[] = { "continuar", "amigos", "colecao", "catB", "catA" };
    const char *meiaHome[] = { "catB", "catA" };
    int j;
    fil_esquecer();
    for (j = 0; j < 5; j++) fil_registrar(ordem[j], ordem[j], "", "movie", 3);
    conferir("antes da meia home", ordem, 5);
    fil_espelhar_ordem(meiaHome, NULL, 2);
    // catB and catA occupied indices 3 and 4 and are the only ones the screen saw;
    // they may swap with each other, and nobody else may move from their place.
    { const char *esperado[] = { "continuar", "amigos", "colecao", "catB", "catA" };
      conferir("meia home nao rebaixa o ausente", esperado, 5); }
    // And when the screen sees the two in INVERTED order, the swap happens — within
    // the same two slots. Without this half the test would pass with a function
    // that simply does nothing.
    { const char *invertida[] = { "catA", "catB" };
      const char *esperado[] = { "continuar", "amigos", "colecao", "catA", "catB" };
      fil_espelhar_ordem(invertida, NULL, 2);
      conferir("a tela permuta o que conhece", esperado, 5); }
    // A KEY THE LIST DOESN'T KNOW, in the first position. This is the most common
    // REAL case and the only one that separates the right implementation from a
    // plausible wrong one: "last_session" enters the list the home passes
    // (home.c) but is NOT registered, so achar() returns -1 for it.
    //
    // A revision swapped `slots[k++]` for `slots[i]` and the whole suite passed,
    // including the two cases above — because in them all the keys were known and
    // i coincided with k. With the unknown one in front the two stop coinciding,
    // and the wrong variant permutes nothing.
    { const char *comOrfa[] = { "last_session", "catB", "catA" };
      const char *esperado[] = { "continuar", "amigos", "colecao", "catB", "catA" };
      fil_espelhar_ordem(comOrfa, NULL, 3);
      conferir("chave desconhecida na frente nao desalinha", esperado, 5); }
    // NULL, repeated, and n greater than the list: none of them may write out of bounds.
    { const char *sujo[4]; const char *esperado[] = { "continuar", "amigos", "colecao", "catA", "catB" };
      sujo[0] = NULL; sujo[1] = "catA"; sujo[2] = "catA"; sujo[3] = "catB";
      fil_espelhar_ordem(sujo, NULL, 4);
      conferir("NULL e chave repetida nao quebram", esperado, 5); } }
  puts("ok  home pela metade nao empurra a colecao para o fim (#30)");

  // MOVING THE WHOLE ADDON BLOCK. The Settings sheet has two modes: row by row
  // (fil_mover) and block (fil_mover_grupo), which swaps ALL the addon's lines
  // with the neighboring block at once. Without it, bringing all of Xperience up
  // was N moves — one per addon catalog.
  fil_esquecer();
  fil_registrar("continue_watching", "Continuar", "", "", 5);
  fil_registrar("cineA", "Top", "Cinemeta", "movie", 10);
  fil_registrar("cineB", "Popular", "Cinemeta", "series", 10);
  fil_registrar("xpA", "For You", "Xperience", "movie", 12);
  fil_registrar("xpB", "Trending", "Xperience", "series", 12);
  { const char *o0[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    conferir("blocos antes de mover", o0, 5); }
  // Raises the whole Xperience BLOCK (starting from line xpB, on purpose —
  // the function has to find the block's extent by itself).
  { int novo = fil_mover_grupo(4, -1);
    const char *o1[] = { "continue_watching", "xpA", "xpB", "cineA", "cineB" };
    conferir("bloco Xperience subiu inteiro", o1, 5);
    assert(novo == 2);   // xpB: index 4 -> 2 (jumped the Cinemeta block of 2)
  }
  // And goes back down, swapping with the whole Cinemeta block at once.
  { int novo = fil_mover_grupo(2, 1);
    const char *o2[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    conferir("bloco Xperience desceu inteiro", o2, 5);
    assert(novo == 4); }
  // Edge: the top doesn't go up because there's nothing above.
  { int novo = fil_mover_grupo(0, -1);
    assert(novo == 0);
    const char *o3[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    conferir("topo nao sobe mais", o3, 5); }
  puts("ok  mover bloco troca o addon inteiro com o vizinho");

  // GROUP BY ADDON. When the order came mixed from the account, the action
  // gathers each addon's lines: app fixed ones first, collections after,
  // catalogs by addon in order of first appearance — and within the addon the
  // relative order is preserved (the sort is stable).
  fil_esquecer();
  fil_registrar("xpA", "For You", "Xperience", "movie", 12);
  fil_registrar("continue_watching", "Continuar", "", "", 5);
  fil_registrar("cineA", "Top", "Cinemeta", "movie", 10);
  fil_registrar("xpB", "Trending", "Xperience", "series", 12);
  fil_registrar("collection_a24", "A24", "", "", 8);
  fil_registrar("cineB", "Popular", "Cinemeta", "series", 10);
  fil_ordenar_por_addon();
  { const char *o4[] = { "continue_watching", "collection_a24",
                         "xpA", "xpB", "cineA", "cineB" };
    conferir("ordenar por addon", o4, 6); }
  // Idempotent: sorting again changes nothing.
  fil_ordenar_por_addon();
  { const char *o5[] = { "continue_watching", "collection_a24",
                         "xpA", "xpB", "cineA", "cineB" };
    conferir("ordenar por addon (2a vez)", o5, 6); }
  puts("ok  agrupar por addon junta os catalogos sem embaralhar o addon");

  // A FULL TABLE DOESN'T SWALLOW A LIVE KEY. The owner's file filled FIL_MAX with
  // dead AICat keys (a new one every cycle) and FrostView's collection appeared
  // on the home without ever entering the sheet. The rescue takes the slot of a
  // dead line with no choice; a line with a choice (turned off, shape, size) is
  // not a victim.
  fil_esquecer();
  { int j;
    // The dead ones come FROM THE FILE: that's how they really exist — loaded at
    // startup, never declared in this session (vista=0). Through the registrar
    // they would be seen and the rescue certainly wouldn't touch them.
    FILE *arq = fopen("/tmp/fileirasui.txt", "w");
    assert(arq);
    // campos: chave \t oculta \t tipo \t tamanho \t titulo — 0/0/1 sao os
    // PADROES de quem nunca foi escolhida (tipo AUTO=0, tamanho PADRAO=1).
    for (j = 0; j < FIL_MAX; j++)
      fprintf(arq, "linha morta_%d\t0\t0\t1\tMorta %d\n", j, j);
    fclose(arq);
    usaArquivo = 1;
    fil_teste_recarregar();
    assert(fil_n() == FIL_MAX);
    // Two with a choice: one turned off, one with a changed shape. Neither may be
    // a victim of the rescue.
    fil_alternar(10);
    fil_ciclar_tipo(20);
    // The home shows only three keys: two dead and ONE NEW.
    { const char *home[] = { "morta_5", "nova_frostview", "morta_7" };
      const char *tit[]  = { "Morta 5", "FrostView", "Morta 7" };
      fil_espelhar_ordem(home, tit, 3);
      assert(fil_n() == FIL_MAX);   // the table stays full, doesn't overflow
      { int v = -1;
        for (j = 0; j < fil_n(); j++)
          if (!strcmp(fil_chave(j), "nova_frostview")) v = j;
        assert(v >= 0);                          // a nova entrou
        assert(!strcmp(fil_titulo(v), "FrostView")); // and with the title, not the key
        assert(fil_linha_na_home(v)); }
      // The two chosen ones stay on the list.
      { int tem10 = 0, tem20 = 0;
        for (j = 0; j < fil_n(); j++) {
          if (!strcmp(fil_chave(j), "morta_10")) { tem10 = 1; assert(fil_linha_oculta(j)); }
          if (!strcmp(fil_chave(j), "morta_20")) { tem20 = 1; assert(fil_linha_tipo(j) == 1); }
        }
        assert(tem10 && tem20); } } }
  puts("ok  tabela cheia: chave viva toma a vaga de linha morta sem escolha");

  // A TABLE FULL ONLY OF LINES WITH A CHOSEN SHAPE (the owner's C9, 20/09/2026:
  // 283 from Xperience with type 2/3/4, the rest hidden). Before: "nothing
  // expendable", the new key stayed out — and, worse, "Continuar assistindo"
  // (AUTO/default, at startup neither naHome nor vista) had been evicted and
  // came back AT THE END. Now: (a) an app row never leaves; (b) the first
  // `limite` turned-on ones don't leave; (c) with no purely expendable one, the
  // last one outside the home leaves EVEN with a chosen shape.
  fil_esquecer();
  { int j;
    FILE *arq = fopen("/tmp/fileirasui.txt", "w");
    assert(arq);
    fprintf(arq, "limite 7\nordem 1\n");
    fprintf(arq, "linha continue_watching\t0\t0\t1\tContinuar assistindo\n");
    fprintf(arq, "linha social_activity\t0\t0\t1\tAmigos assistindo\n");
    fprintf(arq, "linha xp_1\t0\t2\t1\tXperience 1\n");
    for (j = 2; j < FIL_MAX; j++)
      fprintf(arq, "linha xp_%d\t0\t2\t1\tXperience %d\n", j, j);
    fclose(arq);
    usaArquivo = 1;
    fil_teste_recarregar();
    assert(fil_n() == FIL_MAX);
    fil_registrar("canal_novo", "Canais", "addon", "tv", 12);
    assert(fil_n() == FIL_MAX);
    { int v = -1, cw = -1, so = -1, ult = -1;
      for (j = 0; j < fil_n(); j++) {
        if (!strcmp(fil_chave(j), "canal_novo")) v = j;
        if (!strcmp(fil_chave(j), "continue_watching")) cw = j;
        if (!strcmp(fil_chave(j), "social_activity")) so = j;
        { char u[16]; snprintf(u, sizeof u, "xp_%d", FIL_MAX - 1);
          if (!strcmp(fil_chave(j), u)) ult = j; }
      }
      assert(v == fil_n() - 1);        // the new one came in, at the end
      assert(cw == 0 && so < 0);       // legado social saiu; continuar ficou
      assert(!strcmp(fil_chave(1), "xp_1"));
      assert(ult < 0);                 // the LAST one with a shape left, not one from the top
      for (j = 2; j < 7; j++) {        // as primeiras `limite` ligadas ficaram
        char k[16]; snprintf(k, sizeof k, "xp_%d", j);
        assert(!strcmp(fil_chave(j), k));
      } } }
  puts("ok  tabela cheia so de escolhidas: fileira do app e topo da home nunca saem");

  // MOVING SKIPS A LINE OUTSIDE THE HOME. The ghost in the middle doesn't eat the
  // move: the row swaps with the next LIVE one, and the home changes along.
  fil_esquecer();
  fil_registrar("vivoA", "A", "Cinemeta", "movie", 4);
  fil_registrar("fantasma", "G", "AICat", "movie", 4);
  fil_registrar("vivoB", "B", "Cinemeta", "movie", 4);
  fil_remover(1);                   // the ghost is HIDDEN: it's the one that's transparent
  { const char *home[] = { "vivoA", "vivoB" };
    fil_espelhar_ordem(home, NULL, 2);
    assert(fil_mover(0, 1) == 2);   // A goes past the hidden one and stops after B
    { const char *ordem[] = { "vivoB", "fantasma", "vivoA" };
      conferir("vivo pulou a fantasma", ordem, 3); }
    // And the home reflects it: A after B.
    { int ord[8], q = fil_unir(home, 2, ord, 8);
      assert(q == 2);
      assert(!strcmp(home[ord[0]], "vivoB") && !strcmp(home[ord[1]], "vivoA")); } }
  puts("ok  mover pula linha oculta");

  // The Addons list also shows the turned-off lines. Their arrows must move
  // exactly one position, without jumping over them like the old sheet.
  fil_esquecer();
  fil_registrar("catA", "A", "X", "movie", 1);
  fil_registrar("continue_watching", "Continuar", "", "", 1);
  fil_registrar("collection_1", "Colecao", "", "", 1);
  fil_registrar("catB", "B", "X", "series", 1);
  fil_remover(2);
  assert(fil_trocar_posicoes(3, 2) == 2);
  { const char *ordem[] = { "catA", "continue_watching", "catB", "collection_1" };
    conferir("Addons move junto da desligada", ordem, 4); }
  assert(fil_estado(3) == FIL_FORA);
  assert(fil_trocar_posicoes(0, 2) == 2);
  { const char *ordem[] = { "catB", "continue_watching", "catA", "collection_1" };
    conferir("Addons preserva a linha do app", ordem, 4); }
  assert(fil_trocar_posicoes(0, 1) == 0);
  assert(fil_trocar_posicoes(0, -1) == 0);
  puts("ok  Addons ordena catalogos e colecoes mesmo desligados");

  // Turning on at the TV has to survive a restart and be able to beat a hiding
  // received from the account, without marking as chosen the catalogs merely
  // seen.
  fil_esquecer();
  usaArquivo = 1;
  remove("/tmp/fileirasui.txt");
  fil_teste_recarregar();
  fil_registrar("local_on", "Local", "X", "movie", 1);
  assert(!fil_ligada_local("local_on"));
  fil_remover(0);
  assert(fil_adicionar(0, NULL) == 0);
  assert(fil_ligada_local("local_on"));
  fil_teste_recarregar();
  assert(fil_ligada_local("local_on"));
  fil_remover(0);
  fil_teste_recarregar();
  assert(!fil_ligada_local("local_on"));
  remove("/tmp/fileirasui.txt");
  usaArquivo = 0;
  fil_esquecer();
  puts("ok  ativacao local persiste e pode ser retirada");

  // MOVING BETWEEN TURNED-ON ROWS THAT THE HOME HASN'T ASSEMBLED YET (newly
  // added, in the queue): the neighbor is the next turned-on one, and not "the
  // next one the home already has".
  fil_esquecer();
  fil_registrar("h1", "H1", "X", "movie", 4);
  fil_registrar("h2", "H2", "X", "movie", 4);
  fil_registrar("nova", "Nova", "Y", "movie", 4);
  { const char *home[] = { "h1", "h2" };
    fil_espelhar_ordem(home, NULL, 2);         // nova: ligada, naHome=0
    assert(fil_mover(1, 1) == 2);              // h2 swaps with nova, doesn't get stuck
    assert(!strcmp(fil_chave(1), "nova") && !strcmp(fil_chave(2), "h2"));
    assert(fil_mover(2, -1) == 1);             // e volta
    assert(fil_mover(1, -1) == 0);             // and goes up again, without getting stuck
  }
  puts("ok  mover entre ligadas que a home ainda nao montou");

  // ON THE HOME / IN THE QUEUE / OUT, AND THE QUEUE IS ONLY THE ORDER. Limit 4
  // (the minimum is 3), six turned on: the first four are on the home, the next
  // two in the queue, and removing one from the home makes the first in the
  // queue go up WITHOUT anyone touching it.
  fil_esquecer();
  fil_definir_limite(4);
  { int j;
    const char *n[] = { "a", "b", "c", "d", "e", "f", "g" };
    for (j = 0; j < 7; j++) fil_registrar(n[j], n[j], "X", "movie", 1);
    fil_remover(6);                       // g fora
    assert(fil_estado(0) == FIL_NA_HOME && fil_estado(3) == FIL_NA_HOME);
    assert(fil_estado(4) == FIL_NA_FILA && fil_estado(5) == FIL_NA_FILA);
    assert(fil_estado(6) == FIL_FORA);
    assert(fil_n_na_home() == 4 && fil_n_fila() == 2);
    fil_remover(1);                       // b sai da home
    assert(fil_estado(4) == FIL_NA_HOME); // e subiu sozinha
    assert(fil_estado(5) == FIL_NA_FILA);
    assert(fil_n_fila() == 1);
    // ADD with the home full: goes to the END of the turned-on block, in the queue,
    // behind those already waiting — and the caller is told.
    { int est = -1, novo = fil_adicionar(1, &est);   // b volta
      int pf = -1, pb = -1;
      assert(est == FIL_NA_FILA);
      assert(!strcmp(fil_chave(novo), "b"));
      for (j = 0; j < fil_n(); j++) { if (!strcmp(fil_chave(j), "f")) pf = j; if (!strcmp(fil_chave(j), "b")) pb = j; }
      assert(pf < pb); }                  // f was waiting before: stays in front
    assert(fil_n_fila() == 2);
    // A LIMIT THAT GOES DOWN: whoever is left beyond it becomes OUT, not queue.
    fil_definir_limite(4);                // sem mudanca: nada acontece
    assert(fil_n_fila() == 2);
    fil_definir_limite(3);
    assert(fil_n_na_home() == 3 && fil_n_fila() == 0);
    { int ocultas = 0; for (j = 0; j < fil_n(); j++) if (fil_linha_oculta(j)) ocultas++;
      assert(ocultas == 4); } }           // g, and the three pushed out
  puts("ok  fila: e a ordem; remover promove; limite menor manda para fora");

  // NORMALIZE: a turned-on one beyond the limit WITHOUT a queue mark becomes out;
  // the one the person put in the queue stays; the one the home draws (naHome)
  // stays.
  fil_esquecer();
  fil_definir_limite(3);
  { int j, est = -1;
    const char *n[] = { "a", "b", "c", "d", "e", "f" };
    for (j = 0; j < 6; j++) fil_registrar(n[j], n[j], "X", "movie", 1);
    // e: the home drew it (guaranteed slot) — mirrors it as on the home
    { const char *home[] = { "a", "b", "c", "e" }; fil_espelhar_ordem(home, NULL, 4); }
    // f: requested by the person with the home full
    { int pf = -1; for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "f")) pf = j;
      fil_adicionar(pf, &est); assert(est == FIL_NA_FILA); }
    fil_normalizar();
    for (j = 0; j < fil_n(); j++) {
      const char *k = fil_chave(j);
      if (!strcmp(k, "d")) assert(fil_linha_oculta(j));           // sobrou: fora
      if (!strcmp(k, "e")) assert(!fil_linha_oculta(j));          // na home: fica
      if (!strcmp(k, "f")) assert(!fil_linha_oculta(j) && fil_estado(j) == FIL_NA_FILA);
    } }
  puts("ok  normalizar: so a fila pedida fica alem do limite");

  // PRUNE: an addon catalog that vanished from the account goes out; the rest
  // stays. The list comes from the account of the PROFILE of this choice
  // (perfilDaLista == 1 == active profile).
  fil_esquecer();
  { int j;
    const char *ids[] = { "addonvivo" }; const char *bases[] = { "https://vivo.example" };
    // Nothing seen == all candidates; but only an absent addon catalog falls.
    // Before: simulates a line read from disk (vista=0) for the ghost.
    usaArquivo = 1;
    { FILE *f = fopen("/tmp/fileirasui-p1.txt", "w");
      fprintf(f, "limite 7\nordem 0\n");
      fprintf(f, "linha addonvivo_movie_top\t0\t0\t1\tTop\n");
      fprintf(f, "linha addonmorto_movie_top\t0\t0\t1\tFantasma\n");
      fprintf(f, "linha continue_watching\t0\t0\t1\tContinuar\n");
      fprintf(f, "linha collection_x\t0\t0\t1\tColecao\n");
      fclose(f); }
    fil_definir_perfil(1);
    fil_teste_recarregar();
    assert(fil_n() == 4);
    // The live one was SEEN in this session; the ghost wasn't. Only the ghost falls.
    fil_registrar("addonvivo_movie_top", "Top", "Vivo", "movie", 5);
    assert(fil_podar_catalogos(ids, bases, 1, 1) == 1);
    assert(fil_n() == 3);
    for (j = 0; j < fil_n(); j++) assert(strcmp(fil_chave(j), "addonmorto_movie_top") != 0);
    // Calling again takes nothing more out.
    assert(fil_podar_catalogos(ids, bases, 1, 1) == 0);
    remove("/tmp/fileirasui-p1.txt");
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  poda: catalogo de addon removido sai, app e colecao ficam");

  // THE STARTUP PRUNE ON THE C9 (24/09). Profile 1 has Meu Futebol, Pluto TV and
  // Bingecat on the account; the first pass reads the PACKAGE's art/addons.txt,
  // which doesn't have them. The prune ran with that list and erased his choices
  // from fileirasui-p1.txt — Pluto "off the home" came back on when the account
  // arrived.
  fil_esquecer();
  { const char *ids[] = { "org.stremio.opensubtitlesv3", "app.xperience", "com.akashitv" };
    const char *bases[] = { "https://os.example", "https://xp.example", "https://ak.example" };
    int j, achouPluto = 0, achouBinge = 0, achouFut = 0;
    usaArquivo = 1;
    { FILE *f = fopen("/tmp/fileirasui-p1.txt", "w");
      fprintf(f, "limite 16\nordem 1\n");
      fprintf(f, "linha app.xperience_movie_top\t0\t0\t1\t0\tTop\n");
      // Turned off on the TV: "Pluto TV - Channels" off the home.
      fprintf(f, "linha org.plutotv_tv_pluto\t1\t0\t1\t0\tPluto TV - Channels\n");
      // Forma escolhida (destaque largo).
      fprintf(f, "linha com.aicat.x.nuvio_movie_list\t0\t2\t1\t0\tList for you\n");
      // Intocada: ligada, tudo no padrao.
      fprintf(f, "linha org.meufutebol_tv_canais\t0\t0\t1\t0\tMeu Futebol\n");
      fclose(f); }
    fil_definir_perfil(1);
    assert(fil_n() == 4);
    // PACKAGE list (didn't come from the account): nothing goes out.
    assert(fil_podar_catalogos(ids, bases, 3, 0) == 0);
    // List from ANOTHER profile's account (the 2nd, from the previous session):
    // nothing goes out.
    assert(fil_podar_catalogos(ids, bases, 3, 2) == 0);
    assert(fil_n() == 4);
    // List from THIS profile's account without those addons (really removed): only
    // the untouched line is a ghost. The turned-off one and the one with a shape
    // are choices.
    assert(fil_podar_catalogos(ids, bases, 3, 1) == 1);
    assert(fil_n() == 3);
    for (j = 0; j < fil_n(); j++) {
      if (!strcmp(fil_chave(j), "org.plutotv_tv_pluto")) { achouPluto = 1; assert(fil_linha_oculta(j)); }
      if (!strcmp(fil_chave(j), "com.aicat.x.nuvio_movie_list")) { achouBinge = 1; assert(fil_linha_tipo(j) == 2); }
      if (!strcmp(fil_chave(j), "org.meufutebol_tv_canais")) achouFut = 1;
    }
    assert(achouPluto && achouBinge && !achouFut);
    // And it stays hidden after re-reading the written file.
    fil_teste_recarregar();
    fil_definir_perfil(0); fil_definir_perfil(1);
    assert(fil_oculta("org.plutotv_tv_pluto"));
    remove("/tmp/fileirasui-p1.txt");
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  poda: lista do pacote ou de outro perfil nao poda; escolha nunca e podada");

  // NEW ADDON (guaranteed slot, cotacat.h): only what this profile has never seen
  // and about which it hasn't decided anything.
  fil_esquecer();
  { usaArquivo = 1;
    { FILE *f = fopen("/tmp/fileirasui-p1.txt", "w");
      fprintf(f, "limite 7\nordem 0\n");
      fprintf(f, "linha org.visto_movie_a\t0\t0\t1\t0\tJa visto\n");
      fclose(f); }
    fil_definir_perfil(1);
    assert(fil_n() == 1);
    // Came from the file: the profile has already seen it.
    fil_registrar("org.visto_movie_a", "Ja visto", "Visto", "movie", -1);
    assert(!fil_addon_novo("org.visto", "https://visto.example"));
    // So registrado nesta sessao, nada escolhido: novo.
    fil_registrar("org.novo_movie_a", "Novo", "Novo", "movie", -1);
    fil_registrar("org.novo_movie_b", "Novo B", "Novo", "movie", -1);
    assert(fil_addon_novo("org.novo", "https://novo.example"));
    // Never registered: new (discovery hasn't declared it yet).
    assert(fil_addon_novo("org.nunca", "https://nunca.example"));
    // One of its rows taken off the home: it stopped being new.
    { int j;
      for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "org.novo_movie_b")) fil_remover(j); }
    assert(!fil_addon_novo("org.novo", "https://novo.example"));
    // A similar prefix isn't the same addon.
    assert(fil_addon_novo("org.nov", "https://nov.example"));
    remove("/tmp/fileirasui-p1.txt");
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  addon novo: so o nunca visto e sem escolha");

  // FULL TABLE: what the home draws MUST fit in the list.
  //
  // The defect measured on the C9: 279 declared catalogs against a ceiling of
  // 192, and six rows drawn on the home that didn't exist on the rows screen —
  // with no way to move or turn them off. fil_registrar refused silently.
  fil_esquecer();
  { int j;
    char ch[32];
    for (j = 0; j < FIL_MAX; j++) {
      snprintf(ch, sizeof ch, "enche_%d", j);
      fil_registrar(ch, ch, "X", "movie", 1);
    }
    assert(fil_n() == FIL_MAX);
    // Nobody was seen nor is on the home: the last one is expendable and goes out.
    for (j = 0; j < FIL_MAX; j++) fil_teste_esquecer_vista(j);
    fil_registrar("chegou_depois", "Chegou depois", "Y", "movie", 3);
    assert(fil_n() == FIL_MAX);
    assert(!strcmp(fil_chave(FIL_MAX - 1), "chegou_depois"));
    // THE TOP ONE ISN'T TOUCHED: the eviction comes off the end, not the top.
    assert(!strcmp(fil_chave(0), "enche_0"));
    // Whoever is on the home can't be evicted. Mark the last as drawn and check
    // that the victim becomes the previous one.
    { const char *home[1];
      home[0] = fil_chave(FIL_MAX - 1);
      fil_espelhar_ordem(home, NULL, 1);
      for (j = 0; j < FIL_MAX - 1; j++) fil_teste_esquecer_vista(j);
      fil_registrar("mais_uma", "Mais uma", "Y", "movie", 3);
      assert(fil_n() == FIL_MAX);
      assert(!strcmp(fil_chave(FIL_MAX - 1), "mais_uma"));
      // "chegou_depois" stays on the list: it was on the home.
      { int achou = 0;
        for (j = 0; j < fil_n(); j++)
          if (!strcmp(fil_chave(j), "chegou_depois")) achou = 1;
        assert(achou); } } }
  puts("ok  tabela cheia despeja dispensavel e mantem o que esta na home");

  // AND THE PERSON'S CONFIGURATION ISN'T EVICTED FOR LACK OF SPACE: with all the
  // lines turned off (which is their choice), the new one stays out — but the log
  // says so, which was what was missing.
  fil_esquecer();
  { int j;
    char ch[32];
    for (j = 0; j < FIL_MAX; j++) {
      snprintf(ch, sizeof ch, "cfg_%d", j);
      fil_registrar(ch, ch, "X", "movie", 1);
      fil_remover(j);                 // turns off: it's the person's choice
      fil_teste_esquecer_vista(j);
    }
    assert(fil_n() == FIL_MAX);
    fil_registrar("nao_cabe", "Nao cabe", "Y", "movie", 3);
    assert(fil_n() == FIL_MAX);
    for (j = 0; j < fil_n(); j++) assert(strcmp(fil_chave(j), "nao_cabe") != 0); }
  puts("ok  tabela cheia nao despeja o que a pessoa configurou");

  // OUTSIDE THE QUOTA, BUT CHOOSABLE (#126). The catalog the declaration quota
  // didn't read enters through fil_registrar_se_couber: it appears on the list
  // so it can be turned on, never evicts anybody, and fil_escolhida only answers
  // for it after the person puts it on the home.
  fil_esquecer();
  { int j, i, estado = -1;
    char ch[32];
    fil_definir_limite(3);
    for (j = 0; j < 5; j++) {
      snprintf(ch, sizeof ch, "cand_%d", j);
      fil_registrar(ch, ch, "Ultra MAX", "movie", -1);
    }
    fil_registrar_se_couber("ultra_150", "Ultra 150", "Ultra MAX", "movie");
    assert(fil_n() == 6);
    assert(!strcmp(fil_chave(5), "ultra_150"));         // at the end, after the candidates
    assert(fil_escolhida("cand_0") == 0);               // dentro do limite
    assert(fil_escolhida("cand_2") == 2);
    assert(fil_escolhida("cand_3") == -1);              // ligada so por ter entrado
    assert(fil_escolhida("ultra_150") == -1);           // listada, nao escolhida
    assert(fil_escolhida("nao_existe") == -1);
    // The sheet opens (normalizes: what was left beyond the limit becomes "out"),
    // the person takes one off the home and puts the outside-the-quota one: now it
    // is chosen.
    fil_normalizar();
    assert(fil_escolhida("ultra_150") == -1);
    fil_remover(0);
    assert(fil_escolhida("cand_0") == -1);              // hidden isn't a choice
    i = fil_adicionar(5, &estado);
    assert(i >= 0 && estado == FIL_NA_HOME);
    assert(fil_escolhida("ultra_150") >= 0);
    // Full table: the outside-the-quota registration stays out, silently, and
    // doesn't evict even an expendable line.
    fil_esquecer();
    for (j = 0; j < FIL_MAX; j++) {
      snprintf(ch, sizeof ch, "cheia_%d", j);
      fil_registrar(ch, ch, "X", "movie", -1);
      fil_teste_esquecer_vista(j);
    }
    fil_registrar_se_couber("sem_lugar", "Sem lugar", "X", "movie");
    assert(fil_n() == FIL_MAX);
    for (j = 0; j < fil_n(); j++) assert(strcmp(fil_chave(j), "sem_lugar") != 0);
    assert(!strcmp(fil_chave(FIL_MAX - 1), "cheia_767") || FIL_MAX != 768);
    fil_definir_limite(FIL_LIMITE_PADRAO); }
  puts("ok  catalogo fora da cota e listado, escolhivel e nunca despeja");

  // HIGHLIGHT SOURCE: survives the file, and a file written by a version that
  // doesn't know it stays valid.
  fil_esquecer();
  usaArquivo = 1;
  remove("/tmp/fileirasui.txt");
  fil_teste_recarregar();
  assert(!strcmp(fil_hero_fonte(), ""));          // padrao: automatico
  fil_registrar("continuar", "Continuar assistindo", "", "", 5);
  fil_definir_hero_fonte("*");
  assert(!strcmp(fil_hero_fonte(), "*"));
  fil_teste_recarregar();
  assert(!strcmp(fil_hero_fonte(), "*"));         // veio do arquivo
  fil_definir_hero_fonte("continuar");
  fil_teste_recarregar();
  assert(!strcmp(fil_hero_fonte(), "continuar"));
  // File from an EARLIER version (without the `hero` line): reads without
  // complaint and the highlight goes back to automatic, instead of inheriting
  // garbage.
  { FILE *f = fopen("/tmp/fileirasui.txt", "w");
    assert(f);
    fputs("limite 7\nordem 1\nlinha continuar\t0\t0\t1\t0\tContinuar assistindo\n", f);
    fclose(f); }
  fil_teste_recarregar();
  assert(!strcmp(fil_hero_fonte(), ""));
  puts("ok  fonte do destaque grava, le e tolera arquivo antigo");

  // SEED ONLY FOR PROFILE 1. The old fileirasui.txt is the choice of whoever used
  // the app before profiles — who always synced profile 1. The owner's report on
  // the C9: profile 2 opened with 1's order, limit and highlight. A profile with
  // no file of its own that isn't 1 starts from the default.
  fil_esquecer();
  usaArquivo = 1;
  remove("/tmp/fileirasui-p1.txt");
  remove("/tmp/fileirasui-p2.txt");
  { FILE *f = fopen("/tmp/fileirasui.txt", "w");
    assert(f);
    fputs("limite 11\nordem 1\nhero *\nlinha catDoUm\t0\t0\t1\t0\tDo perfil 1\n", f);
    fclose(f); }
  fil_definir_perfil(2);
  assert(fil_limite() == FIL_LIMITE_PADRAO);
  assert(fil_n() == 0);
  assert(!fil_tem_ordem());
  assert(!strcmp(fil_hero_fonte(), ""));
  fil_definir_perfil(1);
  assert(fil_limite() == 11);
  assert(fil_n() == 1 && !strcmp(fil_chave(0), "catDoUm"));
  assert(!strcmp(fil_hero_fonte(), "*"));
  // Going back to 2 still has nothing from 1 (and the highlight resets, as before).
  fil_definir_perfil(2);
  assert(fil_n() == 0 && !strcmp(fil_hero_fonte(), "") && fil_limite() == FIL_LIMITE_PADRAO);
  remove("/tmp/fileirasui.txt");
  remove("/tmp/fileirasui-p1.txt");
  remove("/tmp/fileirasui-p2.txt");
  fil_definir_perfil(0);
  usaArquivo = 0;
  puts("ok  fileirasui.txt antigo semeia so o perfil 1");

  puts("fileiras: tudo ok");
  return 0;
}
