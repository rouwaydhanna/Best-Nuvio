// Registration with the LS2 hub (lsregistro.c): code decoding and retry
// policy. Records 1720-1774 (webOS 4, 964 MB): 1327 LSRegister calls
// refused with code=4294966269, one every 15 s for the whole session.
#include "lsregistro.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define OK(s) fprintf(stderr, "ok  %s\n", s)

int main(void) {
  LsRegEstado e;
  unsigned t = 1000;
  int n, i;

  // 4294966269 read as int is -1027: PERMISSION, not DUPLICATE_NAME
  assert((int)4294966269u == -1027);
  assert(!strcmp(lsreg_nome_codigo((int)4294966269u), "PERMISSION"));
  assert(!strcmp(lsreg_nome_codigo(-1028), "DUPLICATE_NAME"));
  assert(lsreg_nome_codigo(0) == NULL && lsreg_nome_codigo(-1) == NULL);
  assert(lsreg_recusa_da_sessao(-1027) && !lsreg_recusa_da_sessao(-1028));
  OK("code=4294966269 e LS_ERROR_CODE_PERMISSION (-3 - 1024)");

  // AUTOMATIC (trailer) with PERMISSION: 2 attempts and gives up — before they were
  // unlimited. Simulates 30 min of screen calling on every 16 ms frame.
  memset(&e, 0, sizeof e);
  for (n = 0, i = 0; i < 30 * 60 * 60; i++, t += 16)
    if (lsreg_pode_tentar(&e, t, 1)) { n++; lsreg_falhou(&e, -1027, t); }
  assert(n == 2);
  assert(lsreg_desistiu(&e));
  OK("trailer: PERMISSION para depois de 2 tentativas em 30 min (eram ~120)");

  // pedido da pessoa (play) sempre tenta
  assert(lsreg_pode_tentar(&e, t, 0));
  OK("play continua tentando depois da desistencia do automatico");

  // refusal that may pass (name still held after a deploy): 5, with backoff
  memset(&e, 0, sizeof e); t = 5000;
  assert(lsreg_pode_tentar(&e, t, 1));
  lsreg_falhou(&e, -1028, t);
  assert(!lsreg_pode_tentar(&e, t + 2999, 1));
  assert(lsreg_pode_tentar(&e, t + 3000, 1));
  for (n = 1, i = 0; i < 30 * 60 * 60; i++, t += 16)
    if (lsreg_pode_tentar(&e, t, 1)) { n++; lsreg_falhou(&e, -1028, t); }
  assert(n == 5 && lsreg_desistiu(&e));
  OK("DUPLICATE_NAME: recuo 3/8/15/30 s e teto de 5");

  // sucesso zera tudo
  lsreg_deu_certo(&e);
  assert(!lsreg_desistiu(&e) && lsreg_pode_tentar(&e, t, 1));
  // clock going back (49 days): does not hang
  memset(&e, 0, sizeof e);
  lsreg_falhou(&e, -1028, 0xFFFFF000u);
  assert(!lsreg_pode_tentar(&e, 0xFFFFF100u, 1));
  assert(lsreg_pode_tentar(&e, 0x00001000u, 1));
  OK("sucesso zera; volta do SDL_GetTicks nao trava o recuo");

  puts("lsregistro: tudo ok");
  return 0;
}
