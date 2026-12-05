// Sleep timer and "Still watching?" counter (src/sono.c).
#include "../src/sono.h"
#include <stdio.h>
#include <string.h>

const char *i18n(const char *s) { return s; }
static int falhas;
#define CHECA(c) do { if (!(c)) { printf("FALHOU %s:%d %s\n", __FILE__, __LINE__, #c); falhas++; } } while (0)

int main(void) {
  Uint32 t = 1000;
  CHECA(!sono_ligado() && !sono_venceu(t));
  sono_ciclar(t);                                   // 15 min
  CHECA(sono_ligado() && !sono_fim_episodio());
  CHECA(strstr(sono_rotulo(t), "15 min (faltam 15)") != NULL);
  CHECA(strstr(sono_rotulo(t + 60000 * 5), "(faltam 10)") != NULL);
  CHECA(!sono_venceu(t + 15 * 60000 - 1));
  CHECA(sono_venceu(t + 15 * 60000));
  CHECA(!sono_ligado() && !sono_venceu(t + 16 * 60000));   // fires once, then off
  for (int i = 0; i < 6; i++) sono_ciclar(t);        // 15,30,45,60,90,end
  CHECA(sono_fim_episodio() && !sono_venceu(t + 999 * 60000));
  sono_ciclar(t);                                    // wraps to off
  CHECA(!sono_ligado());

  for (int i = 0; i < SONO_AUTO_MAX - 1; i++) sono_auto_avancou();
  CHECA(!sono_perguntar());
  sono_auto_avancou();
  CHECA(sono_perguntar());
  sono_tecla();
  CHECA(!sono_perguntar());
  if (!falhas) printf("sono: tudo ok\n");
  return falhas != 0;
}
