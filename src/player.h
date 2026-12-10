// Native playback interface, following the official Nuvio.
// The video comes from video.c on the LG and from video_mac.c on the
// interactive Mac build.
#ifndef NV_PLAYER_H
#define NV_PLAYER_H

// VideoLegendaEstilo comes from here: the subtitle style is stored in the
// player preferences, but the video module is the one that defines it.
#include "video.h"
#include "catalogo.h"
#include <SDL2/SDL.h>

// Opens playback of title `indiceCatalogo` (circular index, same as the
// catalog's). Title, logo, synopsis and art come from there.
//
// With NULL, waits for the source query; does not simulate a playback.
void player_abrir(int indiceCatalogo, const char *url);
void player_definir_episodio(int temporada, int episodio);
void player_do_inicio(void);
void player_episodio_atual(int *temporada, int *episodio);
int player_indice(void);
const char *player_linha_episodio(void);
int player_pediu_fontes(void);
// OK on the error card: try the next source (1.6.22). Consumed on read.
int player_pediu_proxima_fonte(void);
int player_pediu_proximo(int *temporada, int *episodio);
const CatEp *player_proximo_episodio(void);
// 1 in the last minutes of an episode that has a next one (source preload).
int player_preload_proximo(void);
// THE NEXT EPISODE CARD RULE, isolated from the player state so it can be
// exercised by a test. `cred` is the second at which the credits begin
// (0 when neither source has a marker). Returns 1 when the card should be
// on screen.
int player_regra_proximo(double posSeg, double durSeg, double cred);

// DOES THE EPISODE COUNT AS WATCHED ON EXIT? — issue #100.
//
// There were TWO numbers for the same event, and they disagreed:
//   - the "next episode" card (player_regra_proximo) declares the episode
//     finished at the credits marker or 120 s from the end;
//   - the progress sent to Trakt only became /scrobble/stop ("watched") at
//     >= 90% of the time, because player_encerrar only rounded the position
//     to the end within the LAST 60 s.
// In every episode under 20 min the 120 s fall BELOW 90% — in an 18 min one
// the card comes up at 88.9% —, so accepting the next episode the app itself
// offered sent /scrobble/pause and nothing marked it. You had to mark it by
// hand, which is the report in #100.
//
// One number only: the same one that opens the card. Plus the usual 60 s of
// slack, for those who leave over the end without going through the card.
int player_regra_concluiu(double posSeg, double durSeg, double cred);
void player_erro_fonte(void);
// The same card, with the cause in place of the generic phrases (issue #112):
// `titulo` replaces "Nao foi possivel abrir a fonte" and `dica` the line
// below. Both already translated; "" or NULL keeps the generic phrase.
void player_erro_fonte_motivo(const char *titulo, const char *dica);
// Short notice at the top of the player screen (the same pill as the aspect
// mode), for `ms`. Disappears on its own; the new player session clears
// whatever is up.
void player_toast(const char *texto, unsigned ms);
void player_limpar_erro_fonte(void);   // "dead" source that went back to delivering
// 1 when the current source failed. The app uses it in the channel watchdog:
// a live TV stream that doesn't open switches by itself to the next in the
// list.
int  player_fonte_falhou(void);
int  player_tem_video(void);   // this session opened a video (not the trailer)

// 1 when there is a real video behind this session. The drawing uses this so
// as not to paint the key art over the video plane.
int  player_com_video(void);
int  player_pediu_faixas(void);
// The queued title picked in the player's Up next panel (IMDb id), once.
int  player_pediu_fila(char *imdb, size_t n);   // CIMA no player abre audio/legendas

// 1 while the source opens. The screen shows the key art and an indicator;
// without this the user presses Play and stares at a frozen screen without
// knowing whether it worked.
int  player_carregando(void);
// Exposed for D-pad regression: DOWN on the row must close the bar.
int  player_controles_visiveis(void);
void player_esconder_controles(void);
// Same, for #121: focus on the time bar and the position it shows.
int   player_foco_na_barra(void);
// #128: 1 on a seek that started with the controls hidden, when only the bar
// and the time are on screen.
int   player_so_barra(void);
// #122: text of the embedded subtitle delivered by the native player, already
// cleaned.
void  player_limpar_legenda_nativa(char *s);
int   player_texto_legenda_nativa(char *dst, int tam);
float player_posicao_seg(void);
// Same interpolated clock used to draw the subtitles in this frame.
double player_posicao_legenda_seg(void);

// Attaches the source to an already open session. It exists because the link
// can only be requested at the last moment (see stream_idade_ms), so the
// screen opens before there is a URL and the video comes in when it arrives.
void player_definir_fonte(const char *url);

int  player_aberto(void);   // 1 while the screen exists, including during the exit fade
// Requests that only exist with a CHANNEL on air (type "channel"/"tv"):
// `player_pediu_guia` — DOWN or the blue key asked for the guide overlay.
// `player_pediu_zap` — the remote's CH+/CH- (NV_SCANCODE_CH_UP/DOWN): +1/-1.
int  player_pediu_guia(void);
int  player_pediu_zap(void);
// Channel identity frozen at opening: the catalog index can be remapped by a
// republication of the discovery in the middle of playback, and the guide's
// zap/focus can't depend on it. "" when the session isn't a channel's.
const char *player_id_canal(void);
// Marks the session as a CHANNEL with the whole item of whoever opened it —
// used by the guide, which is the one that knows what it asked to play.
void player_marcar_canal(const CatItem *item);
void player_evento(const SDL_Event *e);
void player_atualizar(float dt, Uint32 agora);
void player_desenhar(Uint32 agora);
int  player_quer_sair(void);  // 1 as soon as Back was pressed
void player_encerrar(void);

// --- CHANNEL MINI-PLAYER (PiP) ----------------------------------------------
// Leaving a channel for the home doesn't kill the broadcast: the video
// plane's destination shrinks to a corner and the app punches the surface
// there. The decode doesn't change — only where the frame goes.
//
// `player_minimizavel`: 1 when the session is a channel's with a pipeline on
//   air — the app calls player_minimizar() in place of player_encerrar() on exit.
// `player_restaurar`:  goes back to full screen instantly (the stream never
//   stopped). `player_fechar_mini`: closes for good. `player_manter_mini`: marks
//   the next opening as a zap inside the PiP (CH+/- calls it before
//   tocarCanal) — without it, opening a channel goes back to full screen.
int  player_minimizavel(void);
void player_minimizar(void);
int  player_mini_ativo(void);
void player_manter_mini(void);
void player_restaurar(void);
void player_fechar_mini(void);
void player_mini_desenhar(Uint32 agora);
// MINI IN THE GUIDE: the "mini" whose destination is the guide's preview (no
// frame: the guide punches and draws around it). `player_mini_no_guia` defines
// the box and turns the mode on — before player_manter_mini()+open, the new
// session is already born in the preview; with a corner PiP on air, it slides
// to the box.
// `player_minimizar_para_guia`: from full screen to the preview, shrinking,
// with the same stream. `player_restaurar` with the mini in the guide takes the
// reverse path, growing. `player_janela_animando` returns 1 and the step's
// rectangle while the window moves — the guide punches there during the shrink.
void player_mini_no_guia(float x, float y, float w, float h);
int  player_mini_no_guia_ativo(void);
void player_minimizar_para_guia(float x, float y, float w, float h);
int  player_janela_animando(float *x, float *y, float *w, float *h);

// --- ASPECT MODES -----------------------------------------------------------
// The EIGHT modes of the web app, in the same order and with the same factors
// (js/core/player/playerAspect.js). The order matters: it is what the cycle
// walks through, and changing the order here changes what the owner finds
// when pressing the key.
//
// WHY ZOOM, and not object-fit: a widescreen movie's black bar is EMBEDDED in
// the frame. A 2.39:1 delivered as 3840x2160 has a frame ratio of 1.778 — the
// same as the screen — so "fit" and "fill" give exactly the same image and
// neither cuts anything. Cutting requires ENLARGING and letting the excess
// leave the screen.
//
// The factors are 16/9 divided by the movie's ratio, not numbers chosen at
// will:  2.35:1 -> 1.32,  2.39:1 -> 1.34,  2.76:1 -> 1.55. ULTRA exists
// because CINEMA (1.34) still leaves a visible bar on a 2.76:1 — observed on
// the owner's TV, not deduced.
//
// On native the video is NOT an HTML element: it is a hardware plane behind
// the GL surface, positioned by video_janela(). So each mode becomes a
// RECTANGLE, and the web's "excess leaving the viewport" becomes a rectangle
// with negative coordinates and a size larger than the screen.
typedef enum {
  PLR_ASP_ORIGINAL = 0,   // "Fit (Original)"  contain, sem zoom  — PADRAO
  PLR_ASP_CROP,           // "Crop"            cover
  PLR_ASP_ESTICAR,        // "Stretch"         fill
  PLR_ASP_ZOOM_LEVE,      // "Slight Zoom"     cover x 1.15
  PLR_ASP_ZOOM_CINEMA,    // "Cinema Zoom"     cover x 1.34
  PLR_ASP_ZOOM_ULTRA,     // "Ultra Zoom"      contain x 1.55
  PLR_ASP_FIT_ALTURA,     // "Fit Height"      cover
  PLR_ASP_FIT_LARGURA,    // "Fit Width"       contain
  PLR_ASP_N
} PlrAspecto;

// Zoom factors, equal to the web's resolveAspectScale.
#define PLR_ZOOM_LEVE    1.15f
#define PLR_ZOOM_CINEMA  1.34f
#define PLR_ZOOM_ULTRA   1.55f
// How long the mode change notice stays on screen. 1400ms is the web's
// showAspectToast setTimeout.
#define PLR_TOAST_MS     1400u

int         player_aspecto(void);              // modo atual (PlrAspecto)
const char *player_aspecto_rotulo(int modo);   // "Cinema Zoom", "Encaixar"...
void        player_aspecto_definir(int modo);  // aplica e grava
void        player_aspecto_ciclar(void);       // next mode + on-screen notice

// SUBTITLE STYLE, stored in art/player.txt along with the aspect: it is a
// preference of the DEVICE and not of the title. The tracks sheet edits the
// struct and calls player_leg_estilo_mudou(), which applies it to the pipeline
// and saves.
VideoLegendaEstilo *player_leg_estilo(void);
void player_leg_estilo_mudou(void);
void player_leg_sincronizacao_limpar(void);
double player_leg_tempo_arquivo(double posSeg);
// Frame-rate fix of an external subtitle (autosync): media = file * scale + delay.
// Reset to 1 with the delay. Out-of-range values become 1.
void player_leg_escala_definir(double escala);
double player_leg_escala(void);
// PIECES (autosync for a subtitle made for another cut): from player time
// u = position - delay inicio[k] on, extra[k] more seconds apply. n = 0 clears.
// Survive CH +/- (they move the base delay); cleared with the delay.
#define PLAYER_LEG_MAX_PECAS 8
void player_leg_pecas_definir(int n, const double *inicio, const double *extra);
int  player_leg_pecas(double *inicio, double *extra);   // returns n; arrays may be NULL
int player_leg_sincronizar_fala(double posSeg, double inicioFala);

// WHICH FIELDS THE PERSON ACTUALLY CHANGED.
//
// It exists because of ASS subtitles: the file brings its own color (the
// yellow sign, the narrator in blue) and the tracks sheet also offers color.
// When both speak, THE PERSON WINS — a setting they changed is an explicit
// intent, and overriding it with what the file thinks would be the app arguing
// with whoever is using it. While they haven't changed it, the file speaks.
//
// "Restore default" CLEARS the mark (PLR_LEG_NADA): going back to default is
// saying "I want the app's normal behavior", and the app's normal is to
// respect the file. Size, font and border don't enter this accounting — they
// ALWAYS beat ASS, because subtitle size on a TV is accessibility, not style.
//
// All this applies to the REDUCED parser (legenda.c). With libass drawing,
// the file decides color, font, background, position and border (owner's
// decision on 25/09/2026, aligned with web app 1.2.0): changing the color
// erased karaoke and signs. Size remains the person's, as libass's
// proportional scale.
#define PLR_LEG_NADA  0
#define PLR_LEG_COR   1
void player_leg_estilo_tocou(int campos);  // PLR_LEG_NADA zera
int  player_leg_estilo_tocado(int campo);
// DATA directory (not art) where art/player.txt is saved. Called by main.c
// with the same value as ajustes_dir — without this the file ended up in the
// art folder, which the TV doesn't treat as persistent. See the note in
// prefsArquivo (player.c).
void player_dir(const char *dir);

#endif
