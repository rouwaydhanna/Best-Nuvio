// Registration with the LS2 hub (ls_log.c): code decoding and retry
// policy. Records 1720-1774 (webOS 4, 964 MB): 1327 LSRegister calls
// refused with code=4294966269, one every 15 s for the whole session.
#include "ls_log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define OK(s) fprintf(stderr, "ok  %s\n", s)

int main(void) {
  LsRegState e;
  unsigned t = 1000;
  int n, i;

  // 4294966269 read as int is -1027: PERMISSION, not DUPLICATE_NAME
  assert((int)4294966269u == -1027);
  assert(!strcmp(ls_reg_name_code((int)4294966269u), "PERMISSION"));
  assert(!strcmp(ls_reg_name_code(-1028), "DUPLICATE_NAME"));
  assert(ls_reg_name_code(0) == NULL && ls_reg_name_code(-1) == NULL);
  assert(ls_reg_refuses_da_session(-1027) && !ls_reg_refuses_da_session(-1028));
  OK("code=4294966269 e LS_ERROR_CODE_PERMISSION (-3 - 1024)");

  // AUTOMATIC (trailer) with PERMISSION: 2 attempts and gives up — before they were
  // unlimited. Simulates 30 min of screen calling on every 16 ms frame.
  memset(&e, 0, sizeof e);
  for (n = 0, i = 0; i < 30 * 60 * 60; i++, t += 16)
    if (ls_reg_can_try(&e, t, 1)) { n++; ls_reg_failed(&e, -1027, t); }
  assert(n == 2);
  assert(ls_reg_gaveup(&e));
  OK("trailer: PERMISSION stops after 2 tries in 30 min (it was ~120)");

  // the person's request (play) always tries
  assert(ls_reg_can_try(&e, t, 0));
  OK("play keeps trying after the automatic one gave up");

  // refusal that may pass (name still held after a deploy): 5, with backoff
  memset(&e, 0, sizeof e); t = 5000;
  assert(ls_reg_can_try(&e, t, 1));
  ls_reg_failed(&e, -1028, t);
  assert(!ls_reg_can_try(&e, t + 2999, 1));
  assert(ls_reg_can_try(&e, t + 3000, 1));
  for (n = 1, i = 0; i < 30 * 60 * 60; i++, t += 16)
    if (ls_reg_can_try(&e, t, 1)) { n++; ls_reg_failed(&e, -1028, t); }
  assert(n == 5 && ls_reg_gaveup(&e));
  OK("DUPLICATE_NAME: recuo 3/8/15/30 s e teto de 5");

  // sucesso zera tudo
  ls_reg_gave_right(&e);
  assert(!ls_reg_gaveup(&e) && ls_reg_can_try(&e, t, 1));
  // clock going back (49 days): does not hang
  memset(&e, 0, sizeof e);
  ls_reg_failed(&e, -1028, 0xFFFFF000u);
  assert(!ls_reg_can_try(&e, 0xFFFFF100u, 1));
  assert(ls_reg_can_try(&e, 0x00001000u, 1));
  OK("success resets; SDL_GetTicks wraparound doesn't lock the backoff");

  puts("lsregistro: tudo ok");
  return 0;
}
