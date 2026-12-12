// GUIDE PROGRAM REMINDERS — "notify me about a program that has yet to
// start" (the owner's request, 25/09/2026).
//
// WHAT IT IS: the list of FUTURE programs the person marked in the guide. Each one is
// identified by what the XMLTV gives that survives a republication of the schedule:
// channel id + start + title. The on-screen notice (guide_reminder.c) reads from here.
//
// PER PROFILE, ON DISK: guia-lembretes-p<N>.txt in the data folder, one line
// per reminder. It is NOT the Agenda's lembretes-p<N>.txt (series premieres, another
// module, another format) — the distinct name keeps one from erasing the other.
//
// VALIDITY: the reminder dies when the program ends (reminder_prune). Notified
// is marked in the file, and the app restarted in the middle of the program does not notify
// again.
//
// SCHEDULE THAT CHANGES: the XMLTV is downloaded again every 12 h and a program may change
// time. reminder_find matches the same channel and title within up to
// REMINDER_TOLERANCE_S of the stored start, and reminder_adjust moves the
// reminder to the new time — the caller is the guide, which sees the schedule.
//
// This part is only the LIST: no drawing, no SDL, testable on its own
// (tests/reminder.c).
#ifndef NV_REMINDER_H
#define NV_REMINDER_H
#include <time.h>
#include <stddef.h>

#define REMINDER_MAX          64
#define REMINDER_TOLERANCE_S (30 * 60)
// Notifies one minute before the start: time for the person to get to the sofa.
#define REMINDER_PRECEDES_S   60

typedef struct {
  char   channel[80];     // channel id in the guide (the same as GCanal.id)
  char   name_str[120];     // channel name, for the notice
  char   title_text[120];   // titulo do programa
  char   base[600];     // source addon of the channel ("" for portal)
  time_t ini, end_pos;
  int    notified;
} Reminder;

// Reads the list of profile `perfil` (clears the previous one). No file = empty list.
void reminder_load(int profile);
int  reminder_profile(void);       // o perfil carregado, -1 = nenhum
int  reminder_n(void);
const Reminder *reminder_item(int i);
// Index of this program's reminder, or -1.
int  reminder_find(const char *channel, time_t ini, const char *title_text);
// Marca ou desmarca. Devolve 1 = marcado, 0 = desmarcado, -1 = lista cheia.
int  reminder_toggle(const char *channel, const char *name_str, const char *title_text,
                       const char *base, time_t ini, time_t end_pos);
// The schedule changed the program's time: moves the reminder along (and saves).
void reminder_adjust(int i, time_t ini, time_t end_pos);
// Removes the ones that already ended. Returns how many left.
int  reminder_prune(time_t now);
// The first one that should already notify (ini - REMINDER_PRECEDES_S <= now < fim) and
// has not notified yet, or -1.
int  reminder_expired(time_t now);
void reminder_mark_notified(int i);
// File serialization (exposed for the test).
size_t reminder_text(char *dst, size_t size);
int  reminder_of_text(const char *t);
// Logout: erases the lists of all profiles.
void reminder_forget_all(void);

#endif
