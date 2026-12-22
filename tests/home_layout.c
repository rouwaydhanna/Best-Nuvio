// No window, network or TV: validates editorial composition and focus over real
// catalog data (fixtures), using the Home and catalog implementation.
#include <assert.h>
#define settings_cw_order orderTest
#include "../src/home.c"
#undef settings_cw_order
static int modeOrderTest;
int orderTest(void) { return modeOrderTest; }

void art_cache_mark_group(int group2, const char *url, int variant_one, int essential_one, int emUse) {
  (void)group2; (void)url; (void)variant_one; (void)essential_one; (void)emUse;
}
void art_cache_clear_refs_group(int group2) { (void)group2; }
void art_cache_stats_request(void) {}
void tex_cache_mark_larg(int group2, const char *url, float larg, int essential_one, int emUse) {
  (void)group2; (void)url; (void)larg; (void)essential_one; (void)emUse;
}
int tex_failed(const char *url) { return url && strstr(url, "poster-falhou"); }
int tex_width_source(const char *url) { (void)url; return 0; }
Uint32 SDL_GetTicks(void) { return 0; }

// catalog.c now reads progress from progress.c, which talks to data.c and
// profiles.c. There is no disk or account here: empty stubs are enough.
char *data_read(const char *name_str) { (void)name_str; return NULL; }
int   data_write(const char *name_str, const char *c) { (void)name_str; (void)c; return 1; }
// NULL on purpose: rows.c exits early in load() and the list is born empty,
// which is the state of someone who never opened the app. The layout test has no
// opinion on the local choice of rows.
char *data_path(char *dst, unsigned size, const char *name_str) {
  (void)dst; (void)size; (void)name_str; return NULL;
}
int   data_erase(const char *name_str) { (void)name_str; return 1; }
void  data_mark_dirty(int light) { (void)light; }
void  sync_protect_settings_local(void) {}
int   profiles_active(void) { return 1; }
const char *addons_base_by_id(const char *id) { (void)id; return ""; }
const char *addons_name_by_id(const char *id) { (void)id; return ""; }

int main(void) {
  {
    CatItem card = {0};
    snprintf(card.poster, sizeof card.poster, "https://img.invalid/poster-falhou.jpg");
    snprintf(card.backdrop, sizeof card.backdrop, "https://img.invalid/fundo.jpg");
    assert(!strcmp(art_by_format(&card, 0), card.backdrop));
    puts("ok  poster with a failure uses the title's alternative art");
  }
  // THE ROW CAP AT THE MAXIMUM, because this test is about COMPOSITION and FOCUS.
  //
  // The legacy limit is 16 visible rows. The fixture validates composition without the
  // old Trakt social row.
  row_set_limit(ROW_LIMIT_MAX);
  assert(MAX_ROW <= FOCUS_MAX_ROWS);
  assert(profileCatalog("Oscars 2026 - Filme") == ROW_COLLECTION);
  assert(profileCatalog("NETFLIX - Série") == ROW_SERVICE);
  assert(profileCatalog("For You - Filme") == ROW_NORMAL);
  assert(fabsf(widthOf(ROW_HIGHLIGHT) /
               heightOf(ROW_HIGHLIGHT) - 16.0f / 9.0f) < 0.01f);
  assert(heightOf(ROW_HIGHLIGHT) > heightOf(ROW_COLLECTION));
  assert(fabsf(widthOf(ROW_HIGHLIGHT_SQUARE) /
               heightOf(ROW_HIGHLIGHT_SQUARE) - 4.0f / 3.0f) < 0.01f);
  assert(heightOf(ROW_HIGHLIGHT_SQUARE) > heightOf(ROW_HIGHLIGHT));
  assert(widthOf(ROW_HIGHLIGHT_SQUARE) * heightOf(ROW_HIGHLIGHT_SQUARE) >
         widthOf(ROW_HIGHLIGHT) * heightOf(ROW_HIGHLIGHT));
  assert(kindDaChoice(ROW_KIND_HIGHLIGHT) == ROW_HIGHLIGHT);
  assert(kindDaChoice(ROW_KIND_HIGHLIGHT_SQUARE) == ROW_HIGHLIGHT_SQUARE);
  assert(!strcmp(row_kind_label(ROW_KIND_HIGHLIGHT_SQUARE), "4:3 spotlight"));
  assert(gapOf(ROW_HIGHLIGHT) == NV_CARD_GAP_BIG);
  assert(gapOf(ROW_HIGHLIGHT_SQUARE) == NV_CARD_GAP_BIG);
  assert(gapOf(ROW_NORMAL) == NV_CARD_GAP);
  assert(widthOf(ROW_COLLECTION) > widthOf(ROW_SERVICE));
  assert(fabsf(widthOf(ROW_CATALOGS) /
               heightOf(ROW_CATALOGS) - 2.0f / 3.0f) < 0.01f);
  assert(!hasLabel(ROW_HIGHLIGHT));
  assert(!hasLabel(ROW_CATALOGS));

  CatItem *itemsTest = calloc(48, sizeof *itemsTest);
  CatRow rows_[16] = {0};
  assert(itemsTest);
  for (int i = 0; i < 16; i++) {
    snprintf(rows_[i].key2, sizeof rows_[i].key2, "catalogo_%d", i);
    snprintf(rows_[i].title_text, sizeof rows_[i].title_text, "Lista %d", i);
    snprintf(rows_[i].base, sizeof rows_[i].base, "https://example.invalid/addon");
    snprintf(rows_[i].kind, sizeof rows_[i].kind, "movie");
    snprintf(rows_[i].catId, sizeof rows_[i].catId, "id%d", i);
    rows_[i].ini = i*3; rows_[i].n = 3;
  }
  snprintf(rows_[0].key2, sizeof rows_[0].key2, "continue_watching");
  rows_[0].base[0] = rows_[0].catId[0] = 0;
  snprintf(rows_[14].title_text, sizeof rows_[14].title_text, "Netflix - Filme");
  snprintf(rows_[15].title_text, sizeof rows_[15].title_text, "Oscar - Filme");
  cat_set_all(itemsTest, 48, rows_, 16);
  syncRows();
  // The 16 catalogs are still present, without taking a slot for the old
  // empty friends card.
  assert(nRows == 16);
  assert(focus.nRows == 16);
  assert(rows[1].kind == ROW_HIGHLIGHT);
  for (int i = 0; i < 16; i++) {
    int found = 0;
    for (int r = 0; r < nRows; r++)
      if (!strcmp(rows[r].key2, rows_[i].key2)) found++;
    assert(found == 1); // no catalog removed or duplicated
  }
  focus.row = 0; focus.column = 0;
  for (int i = 0; i < 15; i++) assert(focus_move(&focus, 0, 1));
  assert(focus.row == 15);
  assert(!focus_move(&focus, 0, 1));
  // Mesma contagem, ordem diferente: manter chave, coluna e scroll.
  keyPressed = 1;   // the person has already moved (see syncRows, one row at a time)
  focus.row = 5; focus.column = 2; scrollX[5] = 123;
  char key2[192]; snprintf(key2, sizeof key2, "%s", rows[5].key2);
  CatRow swap_ = rows_[4]; rows_[4] = rows_[8]; rows_[8] = swap_;
  cat_set_all(itemsTest, 48, rows_, 16);
  syncRows();
  assert(!strcmp(rows[focus.row].key2, key2));
  assert(focus.column == 2);
  assert(scrollX[focus.row] == 123);
  assert(col_load("tests/fixtures/collections") == 2);
  assert(col_folder(0)->nSources==2);
  assert(col_folder(0)->frames==0);
  assert(col_folder(-1)==NULL);
  const char *ids[]={"", "now_playing_movies","trending_movies","trending_series",
    "ai_movies_for_you","ai_series_for_you","snoak_top100_movies","snoak_top100_series"};
  for(int i=1;i<8;i++)snprintf(rows_[i].catId,sizeof rows_[i].catId,"%s",ids[i]);
  // TOP10 comes from the TITLE the catalog brought (profileCatalog), not from the catId —
  // the id belongs to the addon and can be anything.
  snprintf(rows_[6].title_text,sizeof rows_[6].title_text,"Top 100 - Filme");
  snprintf(rows_[7].title_text,sizeof rows_[7].title_text,"Top 100 - Serie");
  cat_set_all(itemsTest,48,rows_,16);rowsApplied=-1;syncRows();
  // NO CURATION TABLE: the order is the account's (catordem) or the local one
  // (row_merge) — the assembly neither renames nor reorders on top of the choice.
  // The collection groups go at the end, in the declared order.
  assert(nRows>=11);
  // The first catalog with content becomes the highlight; the rest follows the order.
  assert(rows[1].kind==ROW_HIGHLIGHT);
  assert(!strcmp(rows[1].key2,"catalogo_1"));
  assert(rows[nRows-2].kind==ROW_CATALOGS);
  assert(!strcmp(rows[nRows-2].title_text,"Streaming"));
  assert(!strcmp(col_folder(rows[nRows-2].folders[0])->title,"Netflix"));
  assert(!strcmp(rows[nRows-1].title_text,"Themes"));
  // Collections with banners and portraits must not inherit a single 2:3 frame.
  assert(formatCoverCollection(16.0f / 9.0f) == 4);
  assert(formatCoverCollection(4.0f / 3.0f) == 3);
  assert(formatCoverCollection(1.0f) == 2);
  assert(formatCoverCollection(2.0f / 3.0f) == 1);
  updateFormatCollections();
  assert(widthRow(nRows-2) > heightRow(nRows-2));
  assert(widthRow(nRows-1) < heightRow(nRows-1));
  { int tops=0;
    for (int r=0; r<nRows; r++)
      if (rows[r].kind==ROW_TOP10) {
        tops++;
        assert(rows[r].stackN==3 && rows[r].n==1);
      }
    assert(tops==2); }
  for (int i=8; i<16; i++) {
    int found2=0;
    for (int r=0; r<nRows; r++)
      if (!strcmp(rows[r].key2, rows_[i].key2)) found2=1;
    assert(found2);
  }
  rows[9].n=3;rows[9].stackN=0;rows[9].seeAll=1;
  for(int i=0;i<nRows;i++)assert(strcmp(rows[i].title_text,"Seus catálogos"));
  snprintf(rows_[15].key2,sizeof rows_[15].key2,"social_activity");
  rows_[15].base[0]=rows_[15].catId[0]=0;
  cat_set_all(itemsTest,48,rows_,16);syncRows();
  int social=0;
  for(int i=0;i<nRows;i++)if(rows[i].kind==ROW_SOCIAL) social++;
  assert(social==0); // even an old snapshot does not reintroduce the row
  assert(rows[9].stackN==0 && rows[9].n==3 && rows[9].seeAll);

  // The highlight keeps showing a third alternative when the first
  // source delivers only two titles: the extra item comes from an already loaded catalog
  // and keeps its real index, with no art fallback from another title.
  { CatRow shorts[2] = {0};
    snprintf(shorts[0].key2, sizeof shorts[0].key2, "curated_movies");
    snprintf(shorts[0].title_text, sizeof shorts[0].title_text, "Destaques");
    snprintf(shorts[0].base, sizeof shorts[0].base, "https://example.invalid/addon");
    snprintf(shorts[0].kind, sizeof shorts[0].kind, "movie");
    snprintf(shorts[0].catId, sizeof shorts[0].catId, "curated");
    shorts[0].ini = 0; shorts[0].n = 2;
    snprintf(shorts[1].key2, sizeof shorts[1].key2, "more_movies");
    snprintf(shorts[1].title_text, sizeof shorts[1].title_text, "Mais filmes");
    snprintf(shorts[1].base, sizeof shorts[1].base, "https://example.invalid/addon");
    snprintf(shorts[1].kind, sizeof shorts[1].kind, "movie");
    snprintf(shorts[1].catId, sizeof shorts[1].catId, "more");
    shorts[1].ini = 2; shorts[1].n = 2;
    cat_set_all(itemsTest, 4, shorts, 2);
    syncRows();
    { int highlight = -1;
      for (int r = 0; r < nRows; r++)
        if (rows[r].kind == ROW_HIGHLIGHT) { highlight = r; break; }
      assert(highlight >= 0);
      assert(rows[highlight].n == 3);
      assert(rowItemIndex(&rows[highlight], 0) == 0);
      assert(rowItemIndex(&rows[highlight], 1) == 1);
      assert(rowItemIndex(&rows[highlight], 2) == 2);
    }
  }

  // Art from another title is never a silent fallback, even when the index
  // is beyond the local collection. Without a catalog, the local vectors are still
  // available only at the same position.
  snprintf(itemsTest[0].poster,sizeof itemsTest[0].poster,"own-poster.jpg");
  snprintf(itemsTest[0].backdrop,sizeof itemsTest[0].backdrop,"own-backdrop.jpg");
  snprintf(itemsTest[1].poster,sizeof itemsTest[1].poster,"other-poster.jpg");
  nBd=2; nPst=1;
  snprintf(bd[0],sizeof bd[0],"fallback-0.jpg");
  snprintf(bd[1],sizeof bd[1],"fallback-1.jpg");
  snprintf(pst[0],sizeof pst[0],"fallback-poster-0.jpg");
  cat_set_all(itemsTest,48,NULL,0);
  assert(!strcmp(art_by_identity(0,0),"own-poster.jpg"));
  assert(!strcmp(art_by_identity(0,1),"own-backdrop.jpg"));
  assert(!strcmp(art_by_identity(1,0),"other-poster.jpg"));
  assert(art_by_identity(999,0)==NULL);

  // The second-order integration retargets without overshoot, and reduced motion
  // can jump to the destination without leaving residual velocity.
  { float x=0, v=0;
    for (int i=0; i<60; i++) {
      x=anim_spring2(&v,x,1.0f,0.016f,NV_SPRING2_SCROLL);
      assert(x>=0.0f && x<=1.0f);
    }
    x=anim_spring2(&v,x,0.0f,0.016f,NV_SPRING2_SCROLL);
    assert(x>=0.0f && x<=1.0f);
    x=anim_spring2_reduced(&v,x,0.35f,0.016f,NV_SPRING2_SCROLL,1);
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
    rows[0].kind = ROW_NORMAL;
    rows[0].n = 12;
    rows[0].stackN = 0;
    rows[0].seeAll = 0;
    rows[0].scale = 1.0f;
    if (nRows < 1) nRows = 1;

    const float lw    = widthRow(0);
    const float step = stepRow(0);
    const float esc   = 1.0f + scaleOf(ROW_NORMAL);
    const float ring  = settings_border_focus() ? NV_RING_FOCUS : 0.0f;
    const float limit = NV_SCREEN_W - NV_HOME_SAFE_RIGHT;

    // The two ways for the card to be bigger than the box at rest: only the
    // focus scale (opening 0) and the opening at rest already complete (opening 1).
    for (int k = 0; k < 2; k++) {
      float opens = (float)k;
      for (int col = 0; col < rows[0].n; col++) {
        float sx = targetScrollRow(0, col, 0.0f, opens);
        float w  = lw * esc
                 + (heightRow(0) * esc * NV_EXP_ASPECT - lw * esc) * opens;
        float cx = settings_content_x() + (float)col * step - sx
                 + lw * 0.5f + (w - lw * esc) * 0.5f;
        // Half a pixel of tolerance: the target is float and the cut is visual.
        assert(cx + w * 0.5f + ring <= limit + 0.5f);
        // And nothing disappears on the left: the focused card's box at rest never
        // starts before the content margin.
        assert(settings_content_x() + (float)col * step - sx >= -0.5f);
      }
    }
    // The first column does not scroll: the row starts where it always started.
    assert(targetScrollRow(0, 0, 0.0f, 0.0f) == 0.0f);
    assert(targetScrollRow(0, 0, 0.0f, 1.0f) == 0.0f);
    // And the LAST poster, which is the one in the photo, requires MORE scroll than the
    // old computation (only half a focus scale) produced.
    { int ult = rows[0].n - 1;
      float old = (float)ult * step + lw
                   + lw * scaleOf(ROW_NORMAL) * 0.5f
                   - (NV_SCREEN_W - settings_content_x() - NV_HOME_SAFE_RIGHT);
      assert(targetScrollRow(0, ult, 0.0f, 1.0f) > old + 1.0f); }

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
    assert(leftoverRightFocus(0, 1.0f) > leftoverRightFocus(0, 0.0f));
    { float e = 1.0f + scaleOf(ROW_NORMAL);
      float intro = heightRow(0) * e * NV_EXP_ASPECT - lw * e;
      assert(fabsf(leftoverRightFocus(0, 1.0f) - leftoverRightFocus(0, 0.0f)
                   - intro) < 0.01f); }
    // The ring only enters when it exists, and the scale only when the card grows: the
    // two never hold together (see scaleOf).
    assert(fabsf(leftoverRightFocus(0, 0.0f)
                 - (lw * scaleOf(ROW_NORMAL) * 0.5f
                    + (settings_border_focus() ? NV_RING_FOCUS : 0.0f))) < 0.01f);
  }

  // Complete resume list: page boundaries must never trap the remote focus.
  // 137 crosses the old UI (12), animation (33), service (50) and sort (64) caps.
  {
    enum { TOTAL = 137 };
    CatItem *all = calloc(TOTAL, sizeof *all);
    CatRow row = {0};
    assert(all);
    for (int i=0; i<TOTAL; i++) {
      snprintf(all[i].imdb, sizeof all[i].imdb, "tt-resume-%03d", i);
      snprintf(all[i].kind, sizeof all[i].kind, "movie");
      snprintf(all[i].title_text, sizeof all[i].title_text, "Resume %d", i+1);
    }
    snprintf(row.key2, sizeof row.key2, "continue_watching");
    snprintf(row.title_text, sizeof row.title_text, "Continue Watching");
    row.n=TOTAL;
    nPosLive=0;posLiveFocus[0]=0;rowsApplied=-1;
    cat_set_all(all,TOTAL,&row,1);syncRows();
    assert(rows[0].total==TOTAL && rows[0].n==12 && !rows[0].seeAll);
    focus.row=0;focus.column=0;
    for (int c=1; c<TOTAL; c++) {
      homeFreeUntil(0,focus.column+1);
      assert(focus_move(&focus,1,0));
      assert(focus.column==c && rowItemIndex(&rows[0],c)==c);
      if(c==11) {
        // Reaching the last card preloads the next page before another press.
        homeFreeUntil(0,focus.column+1);
        assert(rows[0].n==24);
      }
      scrollX[0]=targetScrollRow(0,c,0,0);
      int first,end;cardWindow(0,rows[0].n,&first,&end);
      assert(first<=c && end>c && end-first<=MAX_CARDS);
      *cardFocus(0,c)=1;
      assert(cardReveal(0,c) && *cardFocus(0,c)==1);
    }
    assert(rows[0].n==TOTAL && focus.nColumns[0]==TOTAL);
    homeFreeUntil(0,TOTAL);assert(!focus_move(&focus,1,0));
    assert(focus_move(&focus,-1,0) && focus.column==TOTAL-2);
    posCapture();
    char focused[64];snprintf(focused,sizeof focused,"%s",all[TOTAL-2].imdb);
    CatItem swap=all[0];all[0]=all[TOTAL-2];all[TOTAL-2]=swap;
    // Move the focused title to an older page; restoration follows its ID.
    swap=all[0];all[0]=all[81];all[81]=swap;
    cat_set_all(all,TOTAL,&row,1);syncRows();
    assert(focus.column==81 && !strcmp(cat_item(rowItemIndex(&rows[0],81))->imdb,focused));
    assert(rows[0].n==TOTAL);
    // A fresh position in an older page releases enough cards to restore it.
    HomePos saved={0};snprintf(saved.key2,sizeof saved.key2,"continue_watching");
    saved.column=81;snprintf(saved.itemId,sizeof saved.itemId,"%s",focused);
    snprintf(saved.itemKind,sizeof saved.itemKind,"movie");
    rows[0].n=focus.nColumns[0]=12;
    assert(posApplyTable(&saved,1,saved.key2,81)==0 && focus.column==81);
    assert(rows[0].n==84);
    // Upcoming items use their own complete, paginated list as well.
    const char *future[70];for(int i=0;i<70;i++)future[i]=all[i].imdb;
    cwo_publish_future(future,70);modeOrderTest=CWO_SPLIT;
    nPosLive=0;posLiveFocus[0]=0;rowsApplied=-1;syncRows();
    int upcoming=-1;
    for(int r=0;r<nRows;r++)if(rows[r].listContinues==2)upcoming=r;
    assert(upcoming>=0 && rows[upcoming].total==70 && rows[0].total==67);
    homeFreeUntil(upcoming,69);
    assert(rows[upcoming].n==70 && rowItemIndex(&rows[upcoming],69)==69);
    cwo_publish_future(NULL,0);modeOrderTest=CWO_DEFAULT;
    cat_set_all(NULL,0,NULL,0);free(all);
    puts("ok  full continue watching: 137 titles, pages of 12, last card, restoration and upcoming");
  }

  free(itemsTest);
  puts("home layout: PASS (fallback, colecoes, ordem, ranks, foco, rolagem #103)");
  return 0;
}
