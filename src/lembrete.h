// GUIDE PROGRAM REMINDERS — "notify me about a program that has yet to
// start" (the owner's request, 25/09/2026).
//
// WHAT IT IS: the list of FUTURE programs the person marked in the guide. Each one is
// identified by what the XMLTV gives that survives a republication of the schedule:
// channel id + start + title. The on-screen notice (guialembrete.c) reads from here.
//
// PER PROFILE, ON DISK: guia-lembretes-p<N>.txt in the data folder, one line
// per reminder. It is NOT the Agenda's lembretes-p<N>.txt (series premieres, another
// module, another format) — the distinct name keeps one from erasing the other.
//
// VALIDITY: the reminder dies when the program ends (lembrete_podar). Notified
// is marked in the file, and the app restarted in the middle of the program does not notify
// again.
//
// SCHEDULE THAT CHANGES: the XMLTV is downloaded again every 12 h and a program may change
// time. lembrete_achar matches the same channel and title within up to
// LEMBRETE_TOLERANCIA_S of the stored start, and lembrete_ajustar moves the
// reminder to the new time — the caller is the guide, which sees the schedule.
//
// This part is only the LIST: no drawing, no SDL, testable on its own
// (tests/lembrete.c).
#ifndef NV_LEMBRETE_H
#define NV_LEMBRETE_H
#include <time.h>
#include <stddef.h>

#define LEMBRETE_MAX          64
#define LEMBRETE_TOLERANCIA_S (30 * 60)
// Notifies one minute before the start: time for the person to get to the sofa.
#define LEMBRETE_ANTECEDE_S   60

typedef struct {
  char   canal[80];     // channel id in the guide (the same as GCanal.id)
  char   nome[120];     // channel name, for the notice
  char   titulo[120];   // titulo do programa
  char   base[600];     // source addon of the channel ("" for portal)
  time_t ini, fim;
  int    avisado;
} Lembrete;

// Reads the list of profile `perfil` (clears the previous one). No file = empty list.
void lembrete_carregar(int perfil);
int  lembrete_perfil(void);       // o perfil carregado, -1 = nenhum
int  lembrete_n(void);
const Lembrete *lembrete_item(int i);
// Index of this program's reminder, or -1.
int  lembrete_achar(const char *canal, time_t ini, const char *titulo);
// Marca ou desmarca. Devolve 1 = marcado, 0 = desmarcado, -1 = lista cheia.
int  lembrete_alternar(const char *canal, const char *nome, const char *titulo,
                       const char *base, time_t ini, time_t fim);
// The schedule changed the program's time: moves the reminder along (and saves).
void lembrete_ajustar(int i, time_t ini, time_t fim);
// Removes the ones that already ended. Returns how many left.
int  lembrete_podar(time_t agora);
// The first one that should already notify (ini - LEMBRETE_ANTECEDE_S <= now < fim) and
// has not notified yet, or -1.
int  lembrete_vencido(time_t agora);
void lembrete_marcar_avisado(int i);
// File serialization (exposed for the test).
size_t lembrete_texto(char *dst, size_t tam);
int  lembrete_de_texto(const char *t);
// Logout: erases the lists of all profiles.
void lembrete_esquecer_todos(void);

#endif
