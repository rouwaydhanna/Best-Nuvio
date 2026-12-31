// NOTICE CENTER — the only place where the app "calls" the person.
//
// Neither webOS nor Tizen delivers a notification to a closed app, and this app
// has no background service (see schedule_notice.h). What can be done is to notify
// with the app OPEN, and before this each thing notified in its own way: the
// update card opened by itself, the series reminder opened another card, and the
// friend recommendation only appeared for whoever opened the Saved panel.
// Owner's request (19/09/2026): a toast when something arrives, BLUE/CH+ opens,
// and a list with everything — plus a channel for HIM to warn about a known
// defect while it is not fixed, and a way to send the log when the app
// crashes.
//
// FIVE ORIGINS, one same item:
//   rec      friend recommendation (recommend.c)         -> opens Saved
//   agenda   a followed series has a new season or episode, and the person is up to
//            date (schedule.h, EVERYTHING FOLLOWED) -> opens the title
//   update   new version on GitHub (update.c)       -> opens the card
//   canal    owner's notice, from avisos.json in the repo
//            itself (raw.githubusercontent.com)          -> read only
//   crash    the app closed without goodbye last time    -> "Enviar registro"
//
// THE CRASH is detected by a MARK: sessao-viva.txt is written at startup and
// erased on clean exit. Mark present at the next startup = the previous session
// died (crash, SAM kill for memory, power). There is no way to know which; the
// log is what tells. main.c preserves the previous session's log in
// /tmp/nuvio-anterior.log BEFORE truncating the current one, and that is the
// file "Enviar registro" sends (last 200 KB) to the recommendations service
// (server/recommendations, route /v1/registro). Only with the button; never by
// itself. The log already leaves without credentials (net_url_public in
// net.h). On Tizen there is no file: only version, platform and date go.
//
// THE OWNER'S CHANNEL is a JSON file in the repository, read every 30 min:
//   [{"id":"2026-09-19-guia","desde":"2026-09-19","ate":"2026-10-01",
//     "plataforma":"todas|lg|tizen","ate_versao":"1.3.1",
//     "titulo":"...","titulo_en":"...","texto":"...","texto_en":"..."}]
// `ate_versao` lets you warn only those still on a version with the defect.
//
// DISCIPLINE: network on its own thread, state behind a mutex, the drawing loop
// only reads. Screen keys in lang_tab.h.
#ifndef NV_NOTICES_H
#define NV_NOTICES_H
#include <SDL2/SDL.h>

int  notices_crash_detected(void);   // previous session left its mark (no clean exit)
void notices_start(void);   // after data_start; writes the session mark
void notices_end(void);  // clean exit: erase the mark
void notices_reload(void);  // what was read before came back from a copy (backup.h)
// Last sign of life in the session mark: window event ("oculto",
// "visivel", "foco-perdido"...) writes immediately; NULL is the periodic beat
// (at most 1 per 60 s). See brandStore in notices.c.
void notices_signal(const char *event, float rssMb);
void notices_update(float dt, Uint32 now);
void notices_draw(Uint32 now);
// 1 when it consumed the event (toast on screen with BLUE/CH+, or panel open).
int  notices_event(const SDL_Event *e);
int  notices_is_open(void);
void notices_open(void);
int  notices_n_new(void);
// THE CRASH CARD: opens once per crash, when the home is up and no
// other card is in front (app.c calls it like schedule_notice_show_if_any).
// While open, notices_event eats the whole keyboard.
void notices_show_if_any(void);
int  notices_card_is_open(void);

// ACTIONS REQUESTED BY THE PANEL, delivered to app.c once each (the same
// contract as spanel_asked_open): the IMDb of a title to open, or one of the codes.
const char *notices_asked_open(void);
enum { NOTICES_NOTHING = 0, NOTICES_OPEN_SAVED, NOTICES_OPEN_UPDATE };
int  notices_asked(void);

// MANUAL SENDING OF THIS SESSION'S LOG, through the "Enviar registro" line in
// Settings. Same destination and same cap (200 KB) as the crash card; the state
// is the same counter: 0 nothing, 1 sending, 2 sent, 3 failed.
void notices_send_log_current(void);
// Link of the last log sent to dpaste.com (without https://), "" if none.
const char *notices_send_link(void);
// Sends only the structured report of a diagnostic session. Success
// requires HTTP 2xx and a log identifier returned by the
// server; the general log is not captured nor mixed into this operation.
int  notices_send_diagnostics(const char *exec_id, const char *report,
                               char *log_id, unsigned size_log_id);
// Envio automatico (ajuste "Enviar registros sozinho"): chamado por quadro.
void notices_send_auto_step(Uint32 now);
int  notices_send_state(void);

// THE LIST AS A COMPONENT, for the AVISOS tab of the Saved panel: the host
// draws in the box it has, keeps its own focus and calls _ok on OK. _ok
// returns 1 when the row opens something else (the host closes); _marcar_lidos
// on close. A row measures NOTICES_LINE_H, EXCEPT the focused row of a
// channel notice, which grows to the full text: the host positions via
// notices_list_y / notices_list_height_line, which know this.
#define NOTICES_LINE_H 164.0f
int   notices_list_n(void);
float notices_list_height(void);
float notices_list_height_line(int line, int focusLine);
float notices_list_y(int line, int focusLine);
void  notices_list_draw(float x, float y, float w, float a, int focusLine);
int   notices_list_ok(int line);
void  notices_mark_read(void);

// FOR THE LIST THAT OPENS OUT OF THE CLOCK (alerts.c), which draws them its own way.
enum { AV_REC, AV_SCHEDULE, AV_UPDATE, AV_CHANNEL, AV_CRASH, AV_STREAM, AV_TV };
typedef struct {
  char id[72];
  int  kind;
  char title_text[160];
  char text[420];
  char target[24];        // imdb (schedule, streaming) or version (update)
  int  watched;
} Notice;
int  notices_all(Notice *out, int max);          // what is new first, then the latest
const char *notices_action(const Notice *a);     // what OK does, translated; NULL = nothing
int  notices_do(const Notice *a);                // 1 = it opens something else: close
int  notices_asked_play(void);                   // the title asked for should play at once
void notices_seen(const Notice *a);
void notices_dismiss(const char *id);            // off the list, for good
int  notices_new_posters(char (*poster)[512], int max);   // of what is new, for the bell
const char *notices_icon(int kind);

#endif
