// No window, network or TV: validates editorial composition and focus over real
// catalog data (fixtures), using the Home and catalog implementation.
#include <assert.h>
#define ajustes_cw_ordem ordemTeste
#include "../src/home.c"
#undef ajustes_cw_ordem
static int modoOrdemTeste;
int ordemTeste(void) { return modoOrdemTeste; }

void cachearte_marcar_grupo(int grupo, const char *url, int variante, int essencial, int emUso) {
  (void)grupo; (void)url; (void)variante; (void)essencial; (void)emUso;
}
void cachearte_limpar_referencias_grupo(int grupo) { (void)grupo; }
void cachearte_estatisticas_pedir(void) {}
void tex_cache_marcar_larg(int grupo, const char *url, float larg, int essencial, int emUso) {
  (void)grupo; (void)url; (void)larg; (void)essencial; (void)emUso;
}
int tex_falhou(const char *url) { return url && strstr(url, "poster-falhou"); }
int tex_largura_fonte(const char *url) { (void)url; return 0; }
Uint32 SDL_GetTicks(void) { return 0; }

// catalogo.c now reads progress from progresso.c, which talks to dados.c and
// perfis.c. There is no disk or account here: empty stubs are enough.
char *dados_ler(const char *nome) { (void)nome; return NULL; }
int   dados_gravar(const char *nome, const char *c) { (void)nome; (void)c; return 1; }
// NULL on purpose: fileiras.c exits early in carregar() and the list is born empty,
// which is the state of someone who never opened the app. The layout test has no
// opinion on the local choice of rows.
char *dados_caminho(char *dst, unsigned tam, const char *nome) {
  (void)dst; (void)tam; (void)nome; return NULL;
}
int   dados_apagar(const char *nome) { (void)nome; return 1; }
void  dados_marcar_sujo(int leve) { (void)leve; }
void  sync_proteger_ajustes_locais(void) {}
int   perfis_ativo(void) { return 1; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
const char *addons_nome_por_id(const char *id) { (void)id; return ""; }

int main(void) {
  {
    CatItem card = {0};
    snprintf(card.poster, sizeof card.poster, "https://img.invalid/poster-falhou.jpg");
    snprintf(card.backdrop, sizeof card.backdrop, "https://img.invalid/fundo.jpg");
    assert(!strcmp(arte_por_formato(&card, 0), card.backdrop));
    puts("ok  poster com falha usa a arte alternativa do titulo");
  }
  // THE ROW CAP AT THE MAXIMUM, because this test is about COMPOSITION and FOCUS.
  //
  // The legacy limit is 16 visible rows. The fixture validates composition without the
  // old Trakt social row.
  fil_definir_limite(FIL_LIMITE_MAX);
  assert(MAX_FIL <= FOCUS_MAX_FILEIRAS);
  assert(perfilCatalogo("Oscars 2026 - Filme") == FILEIRA_COLECAO);
  assert(perfilCatalogo("NETFLIX - Série") == FILEIRA_SERVICO);
  assert(perfilCatalogo("For You - Filme") == FILEIRA_NORMAL);
  assert(fabsf(larguraDe(FILEIRA_DESTAQUE) /
               alturaDe(FILEIRA_DESTAQUE) - 16.0f / 9.0f) < 0.01f);
  assert(alturaDe(FILEIRA_DESTAQUE) > alturaDe(FILEIRA_COLECAO));
  assert(fabsf(larguraDe(FILEIRA_DESTAQUE_QUADRADO) /
               alturaDe(FILEIRA_DESTAQUE_QUADRADO) - 4.0f / 3.0f) < 0.01f);
  assert(alturaDe(FILEIRA_DESTAQUE_QUADRADO) > alturaDe(FILEIRA_DESTAQUE));
  assert(larguraDe(FILEIRA_DESTAQUE_QUADRADO) * alturaDe(FILEIRA_DESTAQUE_QUADRADO) >
         larguraDe(FILEIRA_DESTAQUE) * alturaDe(FILEIRA_DESTAQUE));
  assert(tipoDaEscolha(FIL_TIPO_DESTAQUE) == FILEIRA_DESTAQUE);
  assert(tipoDaEscolha(FIL_TIPO_DESTAQUE_QUADRADO) == FILEIRA_DESTAQUE_QUADRADO);
  assert(!strcmp(fil_tipo_rotulo(FIL_TIPO_DESTAQUE_QUADRADO), "Destaque 4:3"));
  assert(gapDe(FILEIRA_DESTAQUE) == NV_CARD_GAP_GRANDE);
  assert(gapDe(FILEIRA_DESTAQUE_QUADRADO) == NV_CARD_GAP_GRANDE);
  assert(gapDe(FILEIRA_NORMAL) == NV_CARD_GAP);
  assert(larguraDe(FILEIRA_COLECAO) > larguraDe(FILEIRA_SERVICO));
  assert(fabsf(larguraDe(FILEIRA_CATALOGOS) /
               alturaDe(FILEIRA_CATALOGOS) - 2.0f / 3.0f) < 0.01f);
  assert(!temRotulo(FILEIRA_DESTAQUE));
  assert(!temRotulo(FILEIRA_CATALOGOS));

  CatItem *itensTeste = calloc(48, sizeof *itensTeste);
  CatFileira fils[16] = {0};
  assert(itensTeste);
  for (int i = 0; i < 16; i++) {
    snprintf(fils[i].chave, sizeof fils[i].chave, "catalogo_%d", i);
    snprintf(fils[i].titulo, sizeof fils[i].titulo, "Lista %d", i);
    snprintf(fils[i].base, sizeof fils[i].base, "https://example.invalid/addon");
    snprintf(fils[i].tipo, sizeof fils[i].tipo, "movie");
    snprintf(fils[i].catId, sizeof fils[i].catId, "id%d", i);
    fils[i].ini = i*3; fils[i].n = 3;
  }
  snprintf(fils[0].chave, sizeof fils[0].chave, "continue_watching");
  fils[0].base[0] = fils[0].catId[0] = 0;
  snprintf(fils[14].titulo, sizeof fils[14].titulo, "Netflix - Filme");
  snprintf(fils[15].titulo, sizeof fils[15].titulo, "Oscar - Filme");
  cat_definir_tudo(itensTeste, 48, fils, 16);
  sincronizarFileiras();
  // The 16 catalogs are still present, without taking a slot for the old
  // empty friends card.
  assert(nFileiras == 16);
  assert(foco.nFileiras == 16);
  assert(fileiras[1].tipo == FILEIRA_DESTAQUE);
  for (int i = 0; i < 16; i++) {
    int achou = 0;
    for (int r = 0; r < nFileiras; r++)
      if (!strcmp(fileiras[r].chave, fils[i].chave)) achou++;
    assert(achou == 1); // no catalog removed or duplicated
  }
  foco.fileira = 0; foco.coluna = 0;
  for (int i = 0; i < 15; i++) assert(focus_mover(&foco, 0, 1));
  assert(foco.fileira == 15);
  assert(!focus_mover(&foco, 0, 1));
  // Mesma contagem, ordem diferente: manter chave, coluna e scroll.
  foco.fileira = 5; foco.coluna = 2; scrollX[5] = 123;
  char chave[192]; snprintf(chave, sizeof chave, "%s", fileiras[5].chave);
  CatFileira troca = fils[4]; fils[4] = fils[8]; fils[8] = troca;
  cat_definir_tudo(itensTeste, 48, fils, 16);
  sincronizarFileiras();
  assert(!strcmp(fileiras[foco.fileira].chave, chave));
  assert(foco.coluna == 2);
  assert(scrollX[foco.fileira] == 123);
  assert(col_carregar("tests/fixtures/collections") == 2);
  assert(col_folder(0)->nSources==2);
  assert(col_folder(0)->frames==0);
  assert(col_folder(-1)==NULL);
  const char *ids[]={"", "now_playing_movies","trending_movies","trending_series",
    "ai_movies_for_you","ai_series_for_you","snoak_top100_movies","snoak_top100_series"};
  for(int i=1;i<8;i++)snprintf(fils[i].catId,sizeof fils[i].catId,"%s",ids[i]);
  // TOP10 comes from the TITLE the catalog brought (perfilCatalogo), not from the catId —
  // the id belongs to the addon and can be anything.
  snprintf(fils[6].titulo,sizeof fils[6].titulo,"Top 100 - Filme");
  snprintf(fils[7].titulo,sizeof fils[7].titulo,"Top 100 - Serie");
  cat_definir_tudo(itensTeste,48,fils,16);filsAplicadas=-1;sincronizarFileiras();
  // NO CURATION TABLE: the order is the account's (catordem) or the local one
  // (fil_unir) — the assembly neither renames nor reorders on top of the choice.
  // The collection groups go at the end, in the declared order.
  assert(nFileiras>=11);
  // The first catalog with content becomes the highlight; the rest follows the order.
  assert(fileiras[1].tipo==FILEIRA_DESTAQUE);
  assert(!strcmp(fileiras[1].chave,"catalogo_1"));
  assert(fileiras[nFileiras-2].tipo==FILEIRA_CATALOGOS);
  assert(!strcmp(fileiras[nFileiras-2].titulo,"Streaming"));
  assert(!strcmp(col_folder(fileiras[nFileiras-2].folders[0])->title,"Netflix"));
  assert(!strcmp(fileiras[nFileiras-1].titulo,"Themes"));
  // Collections with banners and portraits must not inherit a single 2:3 frame.
  assert(formatoCapaColecao(16.0f / 9.0f) == 4);
  assert(formatoCapaColecao(4.0f / 3.0f) == 3);
  assert(formatoCapaColecao(1.0f) == 2);
  assert(formatoCapaColecao(2.0f / 3.0f) == 1);
  atualizarFormatoColecoes();
  assert(larguraFil(nFileiras-2) > alturaFil(nFileiras-2));
  assert(larguraFil(nFileiras-1) < alturaFil(nFileiras-1));
  { int tops=0;
    for (int r=0; r<nFileiras; r++)
      if (fileiras[r].tipo==FILEIRA_TOP10) {
        tops++;
        assert(fileiras[r].stackN==3 && fileiras[r].n==1);
      }
    assert(tops==2); }
  for (int i=8; i<16; i++) {
    int encontrado=0;
    for (int r=0; r<nFileiras; r++)
      if (!strcmp(fileiras[r].chave, fils[i].chave)) encontrado=1;
    assert(encontrado);
  }
  fileiras[9].n=3;fileiras[9].stackN=0;fileiras[9].verTudo=1;
  for(int i=0;i<nFileiras;i++)assert(strcmp(fileiras[i].titulo,"Seus catálogos"));
  snprintf(fils[15].chave,sizeof fils[15].chave,"social_activity");
  fils[15].base[0]=fils[15].catId[0]=0;
  cat_definir_tudo(itensTeste,48,fils,16);sincronizarFileiras();
  int sociais=0;
  for(int i=0;i<nFileiras;i++)if(fileiras[i].tipo==FILEIRA_SOCIAL) sociais++;
  assert(sociais==0); // even an old snapshot does not reintroduce the row
  assert(fileiras[9].stackN==0 && fileiras[9].n==3 && fileiras[9].verTudo);

  // The highlight keeps showing a third alternative when the first
  // source delivers only two titles: the extra item comes from an already loaded catalog
  // and keeps its real index, with no art fallback from another title.
  { CatFileira curtas[2] = {0};
    snprintf(curtas[0].chave, sizeof curtas[0].chave, "curated_movies");
    snprintf(curtas[0].titulo, sizeof curtas[0].titulo, "Destaques");
    snprintf(curtas[0].base, sizeof curtas[0].base, "https://example.invalid/addon");
    snprintf(curtas[0].tipo, sizeof curtas[0].tipo, "movie");
    snprintf(curtas[0].catId, sizeof curtas[0].catId, "curated");
    curtas[0].ini = 0; curtas[0].n = 2;
    snprintf(curtas[1].chave, sizeof curtas[1].chave, "more_movies");
    snprintf(curtas[1].titulo, sizeof curtas[1].titulo, "Mais filmes");
    snprintf(curtas[1].base, sizeof curtas[1].base, "https://example.invalid/addon");
    snprintf(curtas[1].tipo, sizeof curtas[1].tipo, "movie");
    snprintf(curtas[1].catId, sizeof curtas[1].catId, "more");
    curtas[1].ini = 2; curtas[1].n = 2;
    cat_definir_tudo(itensTeste, 4, curtas, 2);
    sincronizarFileiras();
    { int destaque = -1;
      for (int r = 0; r < nFileiras; r++)
        if (fileiras[r].tipo == FILEIRA_DESTAQUE) { destaque = r; break; }
      assert(destaque >= 0);
      assert(fileiras[destaque].n == 3);
      assert(fileiraItemIndice(&fileiras[destaque], 0) == 0);
      assert(fileiraItemIndice(&fileiras[destaque], 1) == 1);
      assert(fileiraItemIndice(&fileiras[destaque], 2) == 2);
    }
  }

  // Art from another title is never a silent fallback, even when the index
  // is beyond the local collection. Without a catalog, the local vectors are still
  // available only at the same position.
  snprintf(itensTeste[0].poster,sizeof itensTeste[0].poster,"own-poster.jpg");
  snprintf(itensTeste[0].backdrop,sizeof itensTeste[0].backdrop,"own-backdrop.jpg");
  snprintf(itensTeste[1].poster,sizeof itensTeste[1].poster,"other-poster.jpg");
  nBd=2; nPst=1;
  snprintf(bd[0],sizeof bd[0],"fallback-0.jpg");
  snprintf(bd[1],sizeof bd[1],"fallback-1.jpg");
  snprintf(pst[0],sizeof pst[0],"fallback-poster-0.jpg");
  cat_definir_tudo(itensTeste,48,NULL,0);
  assert(!strcmp(arte_por_identidade(0,0),"own-poster.jpg"));
  assert(!strcmp(arte_por_identidade(0,1),"own-backdrop.jpg"));
  assert(!strcmp(arte_por_identidade(1,0),"other-poster.jpg"));
  assert(arte_por_identidade(999,0)==NULL);

  // The second-order integration retargets without overshoot, and reduced motion
  // can jump to the destination without leaving residual velocity.
  { float x=0, v=0;
    for (int i=0; i<60; i++) {
      x=anim_mola2(&v,x,1.0f,0.016f,NV_MOLA2_SCROLL);
      assert(x>=0.0f && x<=1.0f);
    }
    x=anim_mola2(&v,x,0.0f,0.016f,NV_MOLA2_SCROLL);
    assert(x>=0.0f && x<=1.0f);
    x=anim_mola2_reduzida(&v,x,0.35f,0.016f,NV_MOLA2_SCROLL,1);
    assert(x==0.35f && v==0.0f);
  }
  assert(NV_HERO_FADE_MS>=180.0f && NV_HERO_FADE_MS<=250.0f);

  // --- #103: the FOCUSED poster fits whole, also at the end of the row -------
  //
  // The report came with a photo: a row of 12 titles, focus on the 11th, and the open
  // card going under the screen's right edge ("part of the focused
  // tile is cut off"). The cause was in the scroll target — it measured the card
  // AT REST and added only half the focus scale, so neither the 16:9 opening
  // nor the 4 px ring entered the computation.
  //
  // The assertion redoes, from the target, the SAME computation the draw does to
  // find the focused card's right edge; and it is the only way for the test to fail
  // for the right reason if someone touches one of the two sides alone.
  {
    fileiras[0].tipo = FILEIRA_NORMAL;
    fileiras[0].n = 12;
    fileiras[0].stackN = 0;
    fileiras[0].verTudo = 0;
    fileiras[0].escala = 1.0f;
    if (nFileiras < 1) nFileiras = 1;

    const float lw    = larguraFil(0);
    const float passo = passoFil(0);
    const float esc   = 1.0f + escalaDe(FILEIRA_NORMAL);
    const float anel  = ajustes_borda_foco() ? NV_ANEL_FOCO : 0.0f;
    const float limite = NV_TELA_W - NV_HOME_SAFE_RIGHT;

    // The two ways for the card to be bigger than the box at rest: only the
    // focus scale (opening 0) and the opening at rest already complete (opening 1).
    for (int k = 0; k < 2; k++) {
      float abre = (float)k;
      for (int col = 0; col < fileiras[0].n; col++) {
        float sx = alvoScrollFil(0, col, 0.0f, abre);
        float w  = lw * esc
                 + (alturaFil(0) * esc * NV_EXP_ASPECTO - lw * esc) * abre;
        float cx = ajustes_conteudo_x() + (float)col * passo - sx
                 + lw * 0.5f + (w - lw * esc) * 0.5f;
        // Half a pixel of tolerance: the target is float and the cut is visual.
        assert(cx + w * 0.5f + anel <= limite + 0.5f);
        // And nothing disappears on the left: the focused card's box at rest never
        // starts before the content margin.
        assert(ajustes_conteudo_x() + (float)col * passo - sx >= -0.5f);
      }
    }
    // The first column does not scroll: the row starts where it always started.
    assert(alvoScrollFil(0, 0, 0.0f, 0.0f) == 0.0f);
    assert(alvoScrollFil(0, 0, 0.0f, 1.0f) == 0.0f);
    // And the LAST poster, which is the one in the photo, requires MORE scroll than the
    // old computation (only half a focus scale) produced.
    { int ult = fileiras[0].n - 1;
      float antigo = (float)ult * passo + lw
                   + lw * escalaDe(FILEIRA_NORMAL) * 0.5f
                   - (NV_TELA_W - ajustes_conteudo_x() - NV_HOME_SAFE_RIGHT);
      assert(alvoScrollFil(0, ult, 0.0f, 1.0f) > antigo + 1.0f); }

    // THE THREE TERMS, each one charged alone — without this, one of them can
    // vanish and the test above stay green because the other two make up for it.
    //
    // The OPENING term is the one that grows most and shows least in this
    // run: with the factory settings "Pôsteres horizontais" is ON,
    // the poster already measures 16:9 (318x183 measured here) and opening barely
    // enlarges it. Whoever reported #103 has the option off — 2:3 poster — and there
    // the open one measures height*16/9 against the standing width: the jump is hundreds
    // of pixels, and it was the one missing. The assertion compares with the draw's
    // formula to hold in both configurations.
    assert(sobraDireitaFoco(0, 1.0f) > sobraDireitaFoco(0, 0.0f));
    { float e = 1.0f + escalaDe(FILEIRA_NORMAL);
      float abertura = alturaFil(0) * e * NV_EXP_ASPECTO - lw * e;
      assert(fabsf(sobraDireitaFoco(0, 1.0f) - sobraDireitaFoco(0, 0.0f)
                   - abertura) < 0.01f); }
    // The ring only enters when it exists, and the scale only when the card grows: the
    // two never hold together (see escalaDe).
    assert(fabsf(sobraDireitaFoco(0, 0.0f)
                 - (lw * escalaDe(FILEIRA_NORMAL) * 0.5f
                    + (ajustes_borda_foco() ? NV_ANEL_FOCO : 0.0f))) < 0.01f);
  }

  // Complete resume list: page boundaries must never trap the remote focus.
  // 137 crosses the old UI (12), animation (33), service (50) and sort (64) caps.
  {
    enum { TOTAL = 137 };
    CatItem *all = calloc(TOTAL, sizeof *all);
    CatFileira row = {0};
    assert(all);
    for (int i=0; i<TOTAL; i++) {
      snprintf(all[i].imdb, sizeof all[i].imdb, "tt-resume-%03d", i);
      snprintf(all[i].tipo, sizeof all[i].tipo, "movie");
      snprintf(all[i].titulo, sizeof all[i].titulo, "Resume %d", i+1);
    }
    snprintf(row.chave, sizeof row.chave, "continue_watching");
    snprintf(row.titulo, sizeof row.titulo, "Continuar assistindo");
    row.n=TOTAL;
    nPosViva=0;posVivaFoco[0]=0;filsAplicadas=-1;
    cat_definir_tudo(all,TOTAL,&row,1);sincronizarFileiras();
    assert(fileiras[0].total==TOTAL && fileiras[0].n==12 && !fileiras[0].verTudo);
    foco.fileira=0;foco.coluna=0;
    for (int c=1; c<TOTAL; c++) {
      homeLiberarAte(0,foco.coluna+1);
      assert(focus_mover(&foco,1,0));
      assert(foco.coluna==c && fileiraItemIndice(&fileiras[0],c)==c);
      if(c==11) {
        // Reaching the last card preloads the next page before another press.
        homeLiberarAte(0,foco.coluna+1);
        assert(fileiras[0].n==24);
      }
      scrollX[0]=alvoScrollFil(0,c,0,0);
      int first,end;cardJanela(0,fileiras[0].n,&first,&end);
      assert(first<=c && end>c && end-first<=MAX_CARDS);
      *cardFoco(0,c)=1;
      assert(cardRevela(0,c) && *cardFoco(0,c)==1);
    }
    assert(fileiras[0].n==TOTAL && foco.nColunas[0]==TOTAL);
    homeLiberarAte(0,TOTAL);assert(!focus_mover(&foco,1,0));
    assert(focus_mover(&foco,-1,0) && foco.coluna==TOTAL-2);
    posCapturar();
    char focused[64];snprintf(focused,sizeof focused,"%s",all[TOTAL-2].imdb);
    CatItem swap=all[0];all[0]=all[TOTAL-2];all[TOTAL-2]=swap;
    // Move the focused title to an older page; restoration follows its ID.
    swap=all[0];all[0]=all[81];all[81]=swap;
    cat_definir_tudo(all,TOTAL,&row,1);sincronizarFileiras();
    assert(foco.coluna==81 && !strcmp(cat_item(fileiraItemIndice(&fileiras[0],81))->imdb,focused));
    assert(fileiras[0].n==TOTAL);
    // A fresh position in an older page releases enough cards to restore it.
    HomePos saved={0};snprintf(saved.chave,sizeof saved.chave,"continue_watching");
    saved.coluna=81;snprintf(saved.itemId,sizeof saved.itemId,"%s",focused);
    snprintf(saved.itemTipo,sizeof saved.itemTipo,"movie");
    fileiras[0].n=foco.nColunas[0]=12;
    assert(posAplicarTabela(&saved,1,saved.chave,81)==0 && foco.coluna==81);
    assert(fileiras[0].n==84);
    // Upcoming items use their own complete, paginated list as well.
    const char *future[70];for(int i=0;i<70;i++)future[i]=all[i].imdb;
    cwo_publicar_futuros(future,70);modoOrdemTeste=CWO_SEPARAR;
    nPosViva=0;posVivaFoco[0]=0;filsAplicadas=-1;sincronizarFileiras();
    int upcoming=-1;
    for(int r=0;r<nFileiras;r++)if(fileiras[r].listaContinua==2)upcoming=r;
    assert(upcoming>=0 && fileiras[upcoming].total==70 && fileiras[0].total==67);
    homeLiberarAte(upcoming,69);
    assert(fileiras[upcoming].n==70 && fileiraItemIndice(&fileiras[upcoming],69)==69);
    cwo_publicar_futuros(NULL,0);modoOrdemTeste=CWO_PADRAO;
    cat_definir_tudo(NULL,0,NULL,0);free(all);
    puts("ok  full continue watching: 137 titles, pages of 12, last card, restoration and upcoming");
  }

  free(itensTeste);
  puts("home layout: PASS (fallback, colecoes, ordem, ranks, foco, rolagem #103)");
  return 0;
}
