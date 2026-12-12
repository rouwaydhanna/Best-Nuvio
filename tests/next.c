// The "next episode" rules are pure logic: they touch no network, catalog
// or screen. So they run here against hand-built vectors, without SDL.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/next.c"

#define NOW 1770000000000LL   // 2026-02-02, aproximadamente

static CatEp ep(int t, int e, const char *name_str, const char *data) {
  CatEp x;
  memset(&x, 0, sizeof x);
  x.season = t; x.episode2 = e;
  snprintf(x.name_str, sizeof x.name_str, "%s", name_str);
  snprintf(x.data, sizeof x.data, "%s", data);
  return x;
}

static CatItem series2(int t, int e, int progress) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.kind, sizeof c.kind, "series");
  snprintf(c.title_text, sizeof c.title_text, "Serie");
  c.season = t; c.episode2 = e; c.progress = progress;
  return c;
}

int main(void) {
  NextSuggestion s;

  // --- data ------------------------------------------------------------
  assert(next_data_ms("27 de janeiro de 2023") == next_data_ms("2023-01-27"));
  assert(next_data_ms("2026") == NEXT_NO_DATA);   // only the year is not a date
  assert(next_data_ms("") == NEXT_NO_DATA);
  assert(next_data_ms(NULL) == NEXT_NO_DATA);
  // A date before the epoch is a legitimate negative, not the absence of a date.
  assert(next_data_ms("31 de dezembro de 1969") == -86400000LL);

  // --- policy for the unfollowed series (nextUpWatchingPolicy.js) ------
  assert(!next_show_not_paired(0, NEXT_NO_DATA, NOW));      // sem data
  assert(next_show_not_paired(0, NOW, NOW));                // hoje
  assert(next_show_not_paired(0, NOW + NEXT_WINDOW_WHATSNEW_MS, NOW));
  assert(!next_show_not_paired(0, NOW + NEXT_WINDOW_WHATSNEW_MS + 1, NOW));
  assert(!next_show_not_paired(0, NOW - NEXT_WINDOW_WHATSNEW_MS - 1, NOW));
  // Released BEFORE the user stopped: it is not news, it is back catalog.
  assert(!next_show_not_paired(NOW, NOW - 1000, NOW));

  // --- ancora absoluta (nextUpEpisodeAnchor.js) -------------------------
  {
    CatEp v[4] = { ep(1,1,"a","1 de janeiro de 2026"), ep(1,2,"b",""),
                   ep(2,1,"c",""), ep(2,2,"d","") };
    assert(next_anchor_absolute(v, 4, 1, 3) == 2);   // the 3rd of the whole list
    assert(next_anchor_absolute(v, 4, 1, 5) == -1);  // passou do fim
    assert(next_anchor_absolute(v, 4, 1, 0) == -1);
    assert(next_anchor_absolute(v, 4, 2, 1) == -1);  // absoluta e sempre T1
    // Without the explicit marker, S1E3 is S1E3 and does not exist.
    assert(next_anchor(v, 4, 1, 3, 0) == -1);
    assert(next_anchor(v, 4, 1, 3, 1) == 2);
    assert(next_anchor(v, 4, 2, 2, 0) == 3);
  }

  // --- list with specials: T0 never counts and is never offered --------
  {
    CatEp v[4] = { ep(0,1,"especial",""), ep(1,1,"a",""),
                   ep(1,2,"b","1 de fevereiro de 2026"), ep(0,2,"outro","") };
    CatItem c = series2(1, 1, 100);
    assert(next_anchor_absolute(v, 4, 1, 1) == 1);
    assert(next_to_item(&c, v, 4, NOW, &s));
    assert(s.season == 1 && s.episode2 == 2);
  }

  // --- middle of a season ----------------------------------------------
  {
    CatEp v[3] = { ep(1,1,"a",""), ep(1,2,"b","5 de fevereiro de 2026"),
                   ep(1,3,"c","") };
    CatItem c = series2(1, 1, 100);
    assert(next_to_item(&c, v, 3, NOW, &s));
    assert(s.season == 1 && s.episode2 == 2 && !strcmp(s.name_str, "b"));
  }

  // --- last episode of a season goes to the next -----------------------
  {
    CatEp v[3] = { ep(1,1,"a",""), ep(1,2,"fim da T1",""),
                   ep(2,1,"estreia da T2","20 de janeiro de 2026") };
    CatItem c = series2(1, 2, 100);
    assert(next_to_item(&c, v, 3, NOW, &s));
    assert(s.season == 2 && s.episode2 == 1);
  }

  // --- ultima temporada terminada: nada -------------------------------
  {
    CatEp v[2] = { ep(2,1,"a",""), ep(2,2,"ultimo","1 de janeiro de 2020") };
    CatItem c = series2(2, 2, 100);
    memset(&s, 0, sizeof s);
    assert(!next_to_item(&c, v, 2, NOW, &s));
    assert(s.episode2 == 0);
  }

  // --- series with no progress at all: the card stays as it is ---------
  {
    CatEp v[2] = { ep(1,1,"a",""), ep(1,2,"b","1 de fevereiro de 2026") };
    CatItem c = series2(1, 1, 0);
    assert(!next_to_item(&c, v, 2, NOW, &s));
    c.progress = NEXT_DONE - 1;             // ainda em andamento
    assert(!next_to_item(&c, v, 2, NOW, &s));
    c.progress = NEXT_DONE;                 // agora sim
    assert(next_to_item(&c, v, 2, NOW, &s));
  }

  // --- acervo: proximo existe, mas estreou ha anos ---------------------
  {
    CatEp v[2] = { ep(1,1,"a",""), ep(1,2,"b","1 de janeiro de 2015") };
    CatItem c = series2(1, 1, 100);
    assert(!next_to_item(&c, v, 2, NOW, &s));
  }

  // --- sem data legivel: caminho conservador ---------------------------
  {
    CatEp v[2] = { ep(1,1,"a",""), ep(1,2,"b","") };
    CatItem c = series2(1, 1, 100);
    assert(!next_to_item(&c, v, 2, NOW, &s));
  }

  // --- a movie and an empty list never enter the rule ------------------
  {
    CatEp v[2] = { ep(1,1,"a",""), ep(1,2,"b","1 de fevereiro de 2026") };
    CatItem c = series2(1, 1, 100);
    snprintf(c.kind, sizeof c.kind, "movie");
    assert(!next_to_item(&c, v, 2, NOW, &s));
    snprintf(c.kind, sizeof c.kind, "series");
    assert(!next_to_item(&c, NULL, 0, NOW, &s));
  }

  puts("proximo: PASS (ancora absoluta, janela de novidade, virada de temporada,"
       " fim da serie, sem progresso)");
  return 0;
}
