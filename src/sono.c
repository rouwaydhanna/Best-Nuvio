#include "sono.h"
#include "idioma.h"
#include <stdio.h>

// The cycle OK walks through on the Playback panel row. 0 = off; -1 = end of
// episode. Short list on purpose: a sleep timer is set half asleep.
static const int OPCOES[] = { 0, 15, 30, 45, 60, 90, -1 };
#define N_OPCOES ((int)(sizeof OPCOES / sizeof OPCOES[0]))

static int    modo;          // index into OPCOES
static Uint32 fimEm;         // SDL tick when the minutes run out
static int    autoSeguidos;  // episodes started by the countdown, no key since

void sono_tecla(void) { autoSeguidos = 0; }

void sono_ciclar(Uint32 agora) {
  modo = (modo + 1) % N_OPCOES;
  fimEm = OPCOES[modo] > 0 ? agora + (Uint32)OPCOES[modo] * 60000u : 0;
  if (OPCOES[modo] > 0 && !fimEm) fimEm = 1;
}

const char *sono_rotulo(Uint32 agora) {
  static char b[96];
  int m = OPCOES[modo];
  if (m == 0) snprintf(b, sizeof b, "%s", i18n("Timer de sono: desligado"));
  else if (m < 0) snprintf(b, sizeof b, "%s", i18n("Timer de sono: fim do episódio"));
  else {
    int resta = fimEm > agora ? (int)((fimEm - agora + 59999u) / 60000u) : 0;
    snprintf(b, sizeof b, i18n("Timer de sono: %d min (faltam %d)"), m, resta);
  }
  return b;
}

int sono_ligado(void) { return OPCOES[modo] != 0; }
int sono_fim_episodio(void) { return OPCOES[modo] < 0; }
void sono_desligar(void) { modo = 0; fimEm = 0; }

int sono_venceu(Uint32 agora) {
  if (OPCOES[modo] <= 0 || !fimEm || (int)(agora - fimEm) < 0) return 0;
  sono_desligar();
  return 1;
}

void sono_auto_avancou(void) { autoSeguidos++; }
int  sono_perguntar(void) { return autoSeguidos >= SONO_AUTO_MAX; }
