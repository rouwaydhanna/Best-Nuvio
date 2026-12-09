// NOTICE CENTER — the only place where the app "calls" the person.
//
// Neither webOS nor Tizen delivers a notification to a closed app, and this app
// has no background service (see agendaviso.h). What can be done is to notify
// with the app OPEN, and before this each thing notified in its own way: the
// update card opened by itself, the series reminder opened another card, and the
// friend recommendation only appeared for whoever opened the Saved panel.
// Owner's request (19/09/2026): a toast when something arrives, BLUE/CH+ opens,
// and a list with everything — plus a channel for HIM to warn about a known
// defect while it is not fixed, and a way to send the log when the app
// crashes.
//
// FIVE ORIGINS, one same item:
//   rec      friend recommendation (recomenda.c)         -> opens Saved
//   agenda   episode of a series with a reminder premiered -> opens the title
//   update   new version on GitHub (atualizacao.c)       -> opens the card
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
// (servidor/recomendacoes, route /v1/registro). Only with the button; never by
// itself. The log already leaves without credentials (rede_url_publica in
// rede.h). On Tizen there is no file: only version, platform and date go.
//
// THE OWNER'S CHANNEL is a JSON file in the repository, read every 30 min:
//   [{"id":"2026-09-19-guia","desde":"2026-09-19","ate":"2026-10-01",
//     "plataforma":"todas|lg|tizen","ate_versao":"1.3.1",
//     "titulo":"...","titulo_en":"...","texto":"...","texto_en":"..."}]
// `ate_versao` lets you warn only those still on a version with the defect.
//
// DISCIPLINE: network on its own thread, state behind a mutex, the drawing loop
// only reads. Screen keys in idioma_tab.h.
#ifndef NV_AVISOS_H
#define NV_AVISOS_H
#include <SDL2/SDL.h>

int  avisos_crash_detectado(void);   // previous session left its mark (no clean exit)
void avisos_iniciar(void);   // after dados_iniciar; writes the session mark
void avisos_encerrar(void);  // saida limpa: apaga a marca
// Last sign of life in the session mark: window event ("oculto",
// "visivel", "foco-perdido"...) writes immediately; NULL is the periodic beat
// (at most 1 per 60 s). See marcaGravar in avisos.c.
void avisos_sinal(const char *evento, float rssMb);
void avisos_atualizar(float dt, Uint32 agora);
void avisos_desenhar(Uint32 agora);
// 1 when it consumed the event (toast on screen with BLUE/CH+, or panel open).
int  avisos_evento(const SDL_Event *e);
int  avisos_aberto(void);
void avisos_abrir(void);
int  avisos_n_novos(void);
// THE CRASH CARD: opens once per crash, when the home is up and no
// other card is in front (app.c calls it like agendaviso_mostrar_se_houver).
// While open, avisos_evento eats the whole keyboard.
void avisos_mostrar_se_houver(void);
int  avisos_cartao_aberto(void);

// ACTIONS REQUESTED BY THE PANEL, delivered to app.c once each (the same
// contract as spainel_pediu_abrir): the IMDb of a title to open, or one of the codes.
const char *avisos_pediu_abrir(void);
enum { AVISOS_NADA = 0, AVISOS_ABRIR_SALVOS, AVISOS_ABRIR_ATUALIZACAO };
int  avisos_pediu(void);

// MANUAL SENDING OF THIS SESSION'S LOG, through the "Enviar registro" line in
// Settings. Same destination and same cap (200 KB) as the crash card; the state
// is the same counter: 0 nothing, 1 sending, 2 sent, 3 failed.
void avisos_enviar_registro_atual(void);
// Link of the last log sent to dpaste.com (without https://), "" if none.
const char *avisos_envio_link(void);
// Sends only the structured report of a diagnostic session. Success
// requires HTTP 2xx and a log identifier returned by the
// server; the general log is not captured nor mixed into this operation.
int  avisos_enviar_diagnostico(const char *execucao_id, const char *relatorio,
                               char *registro_id, unsigned tam_registro_id);
// Envio automatico (ajuste "Enviar registros sozinho"): chamado por quadro.
void avisos_envio_auto_passo(Uint32 agora);
int  avisos_envio_estado(void);

// THE LIST AS A COMPONENT, for the AVISOS tab of the Saved panel: the host
// draws in the box it has, keeps its own focus and calls _ok on OK. _ok
// returns 1 when the row opens something else (the host closes); _marcar_lidos
// on close. A row measures AVISOS_LINHA_H, EXCEPT the focused row of a
// channel notice, which grows to the full text: the host positions via
// avisos_lista_y / avisos_lista_altura_linha, which know this.
#define AVISOS_LINHA_H 164.0f
int   avisos_lista_n(void);
float avisos_lista_altura(void);
float avisos_lista_altura_linha(int linha, int focoLinha);
float avisos_lista_y(int linha, int focoLinha);
void  avisos_lista_desenhar(float x, float y, float w, float a, int focoLinha);
int   avisos_lista_ok(int linha);
void  avisos_marcar_lidos(void);

#endif
