// THE ORDERING RULE for "Continue watching" (issue #127), with no network or
// screen: src/cw_order.c alone. The assembly (discovery.c) and the separate row
// (home.c) are in tests/cwordem_desc.c and tests/cw_order_home.c.
//
//   bash tests/cw_order.sh
#include "../src/cw_order.h"
#include "../src/progress.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define DAY (24LL * 60 * 60 * 1000)
static const long long NOW = 1790000000000LL;

int main(void) {
  // They arrive in order by instant (most recent first), as montarContinuar
  // delivers them:
  //   0 in progress
  //   1 up next, premieres in 5 days             -> future
  //   2 up next, already aired yesterday         -> aired
  //   3 up next, premieres tomorrow              -> future
  //   4 up next, no date                         -> aired (web: hasAired !== false)
  //   5 in progress with future date (not "up next") -> aired
  CwoItem v[6] = {
    { 0, CWO_NO_DATA },
    { 1, NOW + 5 * DAY },
    { 1, NOW - DAY },
    { 1, NOW + DAY },
    { 1, CWO_NO_DATA },
    { 0, NOW + 3 * DAY },
  };
  int perm[6], p, i;

  p = cwo_sort(v, 6, CWO_DEFAULT, NOW, perm);
  assert(p == 6);
  for (i = 0; i < 6; i++) assert(perm[i] == i);
  puts("ok  padrao: mais recente primeiro, nada se move");

  { static const int expected[6] = { 0, 2, 4, 5, 3, 1 };
    p = cwo_sort(v, 6, CWO_STREAMING, NOW, perm);
    assert(p == 4);
    for (i = 0; i < 6; i++) assert(perm[i] == expected[i]);
    puts("ok  streaming: exibidos pelo instante, depois futuros pela estreia");
    p = cwo_sort(v, 6, CWO_SPLIT, NOW, perm);
    assert(p == 4);
    for (i = 0; i < 6; i++) assert(perm[i] == expected[i]);
    puts("ok  separar: mesma ordem, os 2 futuros depois da parte principal"); }

  // Premiering exactly now has already aired (`released <= Date.now()`).
  { CwoItem x = { 1, NOW };
    assert(!cwo_future(&x, NOW)); x.premiereMs = NOW + 1; assert(cwo_future(&x, NOW)); }
  // Premiere tie: input order.
  { CwoItem e[3] = { { 1, NOW + DAY }, { 1, NOW + DAY }, { 0, CWO_NO_DATA } };
    p = cwo_sort(e, 3, CWO_SPLIT, NOW, perm);
    assert(p == 1 && perm[0] == 2 && perm[1] == 0 && perm[2] == 1); }
  assert(cwo_sort(v, 0, CWO_SPLIT, NOW, perm) == 0);
  puts("ok  bordas: estreia agora = exibido, empate estavel, lista vazia");

  // Tabela de estreias.
  assert(cwo_premiere("tt1:1:2") == CWO_NO_DATA);
  cwo_mark_premiere("tt1:1:2", NOW);
  cwo_mark_premiere("tt1:1:2", NOW + DAY);   // regravar troca, nao duplica
  assert(cwo_premiere("tt1:1:2") == NOW + DAY);
  { char id[32];
    for (i = 0; i < PROG_MAX+200; i++) { snprintf(id, sizeof id, "tt9:%d:1", i); cwo_mark_premiere(id, i); }
    assert(cwo_premiere("tt9:2247:1") == 2247);   // cheia: a mais nova fica
    assert(cwo_premiere("tt9:0:1") == CWO_NO_DATA); }
  puts("ok  estreias: regravar troca, tabela cheia gira");

  { const char *ids[2] = { "tt5:2:1", "tt6:1:9" };
    cwo_publish_future(ids, 2);
    assert(cwo_e_future("tt5:2:1") && cwo_e_future("tt6:1:9") && !cwo_e_future("tt5:2:2"));
    cwo_publish_future(NULL, 0);
    assert(!cwo_e_future("tt5:2:1")); }
  puts("ok  futuros publicados: substitui o conjunto inteiro");
  // The cut with reserve (Brothers, C9 24/09: 21 aired + 1 future, 12 slots).
  { int mp, mf;
    cwo_cut(21, 1, 12, &mp, &mf); assert(mp == 11 && mf == 1);
    cwo_cut(21, 9, 12, &mp, &mf); assert(mp == 8 && mf == 4);    // ate um terco
    cwo_cut(3, 9, 12, &mp, &mf);  assert(mp == 3 && mf == 9);    // sobra vai p/ futuros
    cwo_cut(5, 0, 12, &mp, &mf);  assert(mp == 5 && mf == 0);
    cwo_cut(20, 0, 12, &mp, &mf); assert(mp == 12 && mf == 0);
    cwo_cut(3, 2, 4, &mp, &mf);   assert(mp == 3 && mf == 1);    // minimo 1
    cwo_cut(0, 0, 0, &mp, &mf);   assert(mp == 0 && mf == 0); }
  puts("ok  corte: futuros ganham ate um terco da fileira cheia");
  // The future label: Brothers S1E6, `released` 2026-10-21T08:00Z measured on the
  // C9 (1792569600000), with "now" at 24/09/2026.
  { char b[32];
    const long long brothers = 1792569600000LL, now = 1790290800000LL;
    assert(cwo_data_short(brothers, now, 0, 0, b, sizeof b) && !strcmp(b, "21 out"));
    assert(cwo_data_short(brothers, now, 1, 0, b, sizeof b) && !strcmp(b, "Oct 21"));
    assert(cwo_data_short(brothers, now, 0, 1, b, sizeof b) && !strcmp(b, "21 OUT"));
    assert(cwo_data_short(brothers, now, 1, 1, b, sizeof b) && !strcmp(b, "OCT 21"));
    // Outro ano leva o ano; 2027-01-05T00:00Z.
    assert(cwo_data_short(1799107200000LL, now, 0, 0, b, sizeof b) && !strcmp(b, "5 jan 2027"));
    assert(cwo_data_short(1799107200000LL, now, 1, 0, b, sizeof b) && !strcmp(b, "Jan 5, 2027"));
    // Day by UTC: 23:30Z on 20/10 is day 20, whatever the TV's timezone.
    assert(cwo_data_short(1792539000000LL, now, 0, 0, b, sizeof b) && !strcmp(b, "20 out"));
    assert(!cwo_data_short(CWO_NO_DATA, now, 0, 0, b, sizeof b) && !b[0]); }
  puts("ok  rotulo do futuro: 21 out / Oct 21, ano so quando outro, UTC");
  { CwoItem many[137];int order[137],seen[137]={0};
    for(i=0;i<137;i++)many[i]=(CwoItem){i%2,NOW+(137-i)*DAY};
    assert(cwo_sort(many,137,CWO_STREAMING,NOW,order)==69);
    for(i=0;i<137;i++){assert(order[i]>=0 && order[i]<137 && !seen[order[i]]);seen[order[i]]=1;}
    assert(order[136]==1);
    char names[137][32];const char *ids[137];
    for(i=0;i<137;i++){snprintf(names[i],sizeof names[i],"future-%d",i);ids[i]=names[i];}
    cwo_publish_future(ids,137);assert(cwo_e_future(ids[136]));
    cwo_publish_future(NULL,0);
    puts("ok complete ordering and future publication beyond 64 titles"); }
  puts("cwordem: tudo ok");
  return 0;
}
