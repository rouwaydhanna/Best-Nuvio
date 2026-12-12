// The per-addon catalog quota picks by the person's CHOICE, and not by position
// in the manifest (issue #126).
//
// The report, from the log of the LG 50NANO75SPA: "[desc] Ultra MAX: 32 catalog(s)
// declarado(s) (cota 32, manifesto tem 174 — 142 de fora por cota)". What the
// person wanted on the home was among the 142 and no setting brought it in.
//
//   bash tests/cat_quota.sh
#include "cat_quota.h"
#include <stdio.h>
#include <string.h>

static int failures;
static void check(const char *o_that, int got, int expected) {
  int ok = got == expected;
  printf("  %-60s %s (got %d, expected %d)\n", o_that, ok ? "ok   " : "FALHOU",
         got, expected);
  if (!ok) failures++;
}

#define N_ULTRA 174
#define QUOTA    32

static QuotaPrio pr[N_ULTRA];
static char esc[N_ULTRA];

static void noChoice(void) {
  int i;
  for (i = 0; i < N_ULTRA; i++) { pr[i].level = QUOTA_MANIFEST; pr[i].pos = 0; }
}
static int marked(void) {
  int i, k = 0;
  for (i = 0; i < N_ULTRA; i++) k += esc[i] ? 1 : 0;
  return k;
}

int main(void) {
  int prom;

  printf("with nothing chosen, the old rule (the manifest's first ones):\n");
  noChoice();
  prom = quota_choose(pr, N_ULTRA, QUOTA, esc);
  check("marca exatamente a cota", marked(), QUOTA);
  check("o primeiro entra", esc[0], 1);
  check("the last within the quota goes in", esc[QUOTA - 1], 1);
  check("o seguinte fica de fora", esc[QUOTA], 0);
  check("ninguem promovido", prom, 0);

  printf("\nin the ACCOUNT order, past position 32 of the manifest (#126):\n");
  noChoice();
  pr[150].level = QUOTA_ORDER_ACCOUNT; pr[150].pos = 0;
  pr[100].level = QUOTA_ORDER_ACCOUNT; pr[100].pos = 1;
  prom = quota_choose(pr, N_ULTRA, QUOTA, esc);
  check("the manifest's 151st, account's first, goes in", esc[150], 1);
  check("the 101st, account's second, goes in", esc[100], 1);
  check("a cota continua sendo 32", marked(), QUOTA);
  check("who gives up the slot is the LAST one not chosen", esc[QUOTA - 1], 0);
  check("the second-to-last not chosen stays", esc[QUOTA - 3], 1);
  check("dois promovidos", prom, 2);

  printf("\nchosen ON THE TV beats the account order:\n");
  noChoice();
  { int i;
    for (i = 0; i < 40; i++) { pr[100 + i].level = QUOTA_ORDER_ACCOUNT; pr[100 + i].pos = i; } }
  pr[170].level = QUOTA_CHOSEN_TV; pr[170].pos = 5;
  quota_choose(pr, N_ULTRA, QUOTA, esc);
  check("the one chosen on the TV goes in", esc[170], 1);
  check("the account's first 31 go in", esc[100] && esc[130], 1);
  check("the account's 32nd gives up the slot", esc[131], 0);
  check("none unchosen goes in with the account full", esc[0], 0);

  printf("\ndisabled only gets a leftover slot:\n");
  noChoice();
  { int i; for (i = 0; i < 10; i++) pr[i].level = QUOTA_OFF; }
  quota_choose(pr, N_ULTRA, QUOTA, esc);
  check("o primeiro do manifesto, desligado, sai", esc[0], 0);
  check("e o 42o, ligado, entra no lugar", esc[41], 1);
  check("the 43rd doesn't", esc[42], 0);

  printf("\nall fit:\n");
  noChoice();
  prom = quota_choose(pr, 20, QUOTA, esc);
  check("all marked", esc[0] && esc[19], 1);
  check("none promoted", prom, 0);

  // GUARANTEED SLOT (#37, restricted on 24/09). Window of 4; addon 0 with three
  // candidates in front, addon 1 with one, addon 2 only at the end (positions 5
  // and 6). Candidates: c0..c3 from addon 0 and 1 in the window, c4 from 0, c5
  // and c6 from addon 2.
  printf("\nguaranteed slot only for a new addon:\n");
  { static const int addonOf[7] = { 0, 0, 1, 0, 0, 2, 2 };
    char desl[7];
    QuotaAddon ad[3];
    int order[7], va[4], vc[4], k, given;
#define RESTARTS() do { for (k = 0; k < 7; k++) order[k] = k; memset(desl, 0, sizeof desl); \
      ad[0].active = ad[1].active = ad[2].active = 1; ad[0].new_one = ad[1].new_one = 0; ad[2].new_one = 1; } while (0)

    RESTARTS();
    given = quota_slot_guaranteed(order, 7, addonOf, desl, ad, 3, 4, 0, va, vc, 4);
    check("new addon without its own order gets a slot", given, 1);
    check("entra a primeira dele (c5)", order[3], 5);
    check("the one giving way is addon 0's second row (c3 leaves the window)", order[4], 3);
    check("o log diz o addon", va[0], 2);
    check("e o candidato", vc[0], 5);
    check("a unica do addon 1 fica", order[2], 2);

    RESTARTS();
    given = quota_slot_guaranteed(order, 7, addonOf, desl, ad, 3, 4, 1, va, vc, 4);
    check("with ITS OWN ORDER there is no guaranteed slot", given, 0);
    check("e a ordem fica intacta", order[3] == 3 && order[5] == 5, 1);

    RESTARTS();
    ad[2].new_one = 0;   // the profile has already seen the addon, or removed a row from it
    given = quota_slot_guaranteed(order, 7, addonOf, desl, ad, 3, 4, 0, va, vc, 4);
    check("addon already seen (or with a row removed) gets no slot", given, 0);

    RESTARTS();
    ad[2].active = 0;  // turned off on the account
    given = quota_slot_guaranteed(order, 7, addonOf, desl, ad, 3, 4, 0, va, vc, 4);
    check("addon disabled in the account gets no slot", given, 0);

    RESTARTS();
    desl[5] = desl[6] = 1;   // todas as fileiras dele desligadas
    given = quota_slot_guaranteed(order, 7, addonOf, desl, ad, 3, 4, 0, va, vc, 4);
    check("addon with all rows disabled stays out", given, 0);
    check("no disabled one enters the window", order[3], 3);

    RESTARTS();
    desl[5] = 1;             // the first one off, the second not
    given = quota_slot_guaranteed(order, 7, addonOf, desl, ad, 3, 4, 0, va, vc, 4);
    check("a vaga pula a desligada e leva a ligada (c6)", given == 1 && order[3] == 6, 1);
#undef RESTARTS
  }

  printf("\n%s\n", failures ? "FALHOU" : "PASSOU");
  return failures ? 1 : 0;
}
