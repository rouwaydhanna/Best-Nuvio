// Real video playback on this TV (webOS 4.10), via direct LS2.
//
// The module draws NOTHING. The video lives on a separate HARDWARE PLANE, behind
// the app's GL surface; what the app does is open a transparent hole through
// which that plane shows (see gfx_furo). A consequence that saves hours:
// glReadPixels and the TV's capture service will NEVER photograph the video. That
// is the model, not a defect — verifying playback is done via state, or via the
// access log of whoever serves the file.
//
// Why direct LS2 and not StarfishMediaAPIs, all measured on the device:
// StarfishMediaAPIs's constructor calls exit(0) when the process doesn't match
// the LS2 role's "exeName" (not a crash: atexit fires and the journal goes quiet),
// and even with the right role it never gets to talk to com.webos.media here —
// it responds with error 202 "Media Not Found", which is the lib's own internal string.
// The sequence below, on the other hand, came from an ls-monitor capture of the TV's
// browser playing the same file: it is what demonstrably works.
#ifndef NV_VIDEO_H
#define NV_VIDEO_H

// Registers on the bus and brings up the event loop. 1 if it worked.
// Failing here is not fatal: the app goes on without video.
int  video_iniciar(void);
// THE SAME, for whoever offers itself on its own (the detail trailer): follows the backoff
// of lsregistro.h and gives up after a few refusals, instead of calling
// LSRegister every 15 s for the whole session (records 1720-1774). Where there
// is no LS2 hub it is just video_iniciar.
int  video_iniciar_auto(void);
// 1 when the LS2 hub denied the registration for PERMISSION (LS_ERROR_CODE_PERMISSION)
// in this session: no video opens, and the player says so instead of "nao foi
// possivel abrir a fonte" — the source is not to blame.
int  video_registro_negado(void);

// Starts playing. `url` is http(s):// or file://. Do NOT send mediaTransportType:
// the transport comes from the URL prefix, and sending the field makes the load accept,
// return mediaId and never fetch the file — a silent failure.
int  video_tocar(const char *url);

// Call ONCE PER FRAME. Today it serves the Dolby Vision fallback deadline
// (see the comment in video.c): without this beat, a file the TV refuses
// with DolbyHdrInfo would stay without an image until the user gave up and left.
void video_bombear(void);
void video_parar(void);
void video_pausar(int pausado);
// Pipeline volume, 0..100 (uMS setVolume). It exists for the muted trailer in the
// background of the title page (trailer.h); normal playback doesn't touch this.
void video_volume(int pct);
void video_buscar(double segundos);

// Video plane rectangle, in 1920x1080 screen coordinates. It stays pinned to the
// screen: asking for a negative origin or a size larger than the panel BLANKS the plane — a
// hardware plane doesn't crop the excess. To enlarge, use the function below.
void video_janela(int x, int y, int w, int h);

// Real zoom: crops the SOURCE (decoded frame coordinates, see
// video_largura/video_altura) and draws into the destination (screen coordinates). Asking for
// a smaller piece of the source for the same destination is what enlarges the image, and what
// takes the black bar embedded in the frame out of view.
void video_janela_fonte(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh);

// 1 when the target CAN crop the source; 0 when it only knows how to fit and
// stretch. Whoever offers the aspect modes asks first, so as not to announce
// a zoom that won't happen.
//
// MEASURED on the QN85Q70AAGXZD (Tizen 6.0), testing the API on the TV itself:
//   * setVideoRoi EXISTS but only applies to 360 video. Values outside 0..1 give
//     InvalidValuesError and values INSIDE 0..1 give NotSupportedErr — the change
//     of error is the proof: 0..1 passes validation and the implementation refuses.
//   * setDisplayRect accepts a rectangle BIGGER than the screen, but requires x and y >= 0.
//     "-521,-79 2966x1242" -> InvalidValuesError; "0,0,2966x1242" -> OK. Without a
//     negative origin there is no way to center the crop.
//   * setDisplayMethod only has LETTER_BOX, FULL_SCREEN and AUTO_ASPECT_RATIO.
//     CROPPED_FULL, ORIGIN_SIZE, DST_ROI and ORIGIN_OR_LETTER: InvalidValuesError.
//
// With these three, fit and stretch work; crop and enlarge don't.
int  video_recorte_fonte(void);
// Sends the last source/destination pair to the plane again, without the dedup. It exists for
// the trailer (trailer.c): the pipeline pins the plane at more than one point after
// the load and may swallow a crop requested early.
void video_recorte_reaplicar(void);

// URL of the current playback ("" when there is none). It exists so the tracks
// sheet can have mkvass.c read the ASS subtitle from inside the SAME file that
// is playing — it is the only thing that identifies the file, on both targets.
const char *video_url_atual(void);
double video_pos(void);      // segundos decorridos
double video_duracao(void);  // 0 enquanto desconhecida

// Second at which the CREDITS start, or 0 when the file doesn't say. It comes from the
// Matroska final chapter, read in the same header chunk that is already
// downloaded to find out the tracks' language — see mkv.h. Only applies to MKV with
// chapters; the caller needs a plan B.
double video_creditos(void);
double video_buffer_fim(void); // how far the buffer covers (s); 0 if unknown
// For how long (ms) the pipeline has been stopped waiting for data, from uMS's
// bufferingStart/bufferingEnd event pair; 0 when it is NOT buffering.
//
// It exists because filling and emptying the buffer goes through neither `paused` nor an
// error: a source that dies in the middle of playback leaves the app with a
// frozen image and video_falhou() at 0 forever. Whoever watches the channel
// source (app.c) needs this number to know the source died without saying so.
unsigned video_bufferando_ms(void);
// Dolby Vision claim of the chosen SOURCE (the addon describes the file).
// Call BEFORE video_tocar/definir_fonte: it is what decides the hdrType that the
// ACB describes to tv.display.
void video_definir_dv(int dv);

// HEADERS THAT THE ADDON REQUIRES (behaviorHints.proxyHeaders), one
// "Name: value" line per header. Call BEFORE video_tocar, together with
// video_definir_dv. An empty string clears.
//
// MEASURED ON THE C9 on 09/18, with the addon from a report: the CDN responds 403 without a
// Referer and 200 with it — and charges on EVERY SEGMENT, not just the playlist, so
// it's no use only fetching the list with a header and handing the rest to the pipeline.
// Proven that the TV knows how to do it:
//   gst-launch-1.0 souphttpsrc location=<url> ! fakesink            -> Forbidden
//   ... extra-headers="headers,Referer=(string)\"<ref>\"" ! fakesink -> downloads
void video_definir_cabecalhos(const char *cabs);

// Is the source an MP4? Call BEFORE video_tocar, together with video_definir_dv.
//
// It serves to NOT probe the Matroska header on a file that will never have one.
// That probe downloads the start of the file over the SAME connection that is
// streaming, and on an MP4 it is guaranteed wasted work — the log itself
// said "nenhuma faixa lida" every time.
void video_definir_mp4(int ehMp4);
int    video_tocando(void);
int    video_pronto(void);   // 1 after loadCompleted
int    video_ativo(void);    // 1 as soon as there is a mediaId — it is what opens the hole
int    video_falhou(void);   // 1 after a real errorText on the current source
int    video_audio_nao_suportado(void);  // uMS errorCode 200: video segue sem som
int    video_terminou(void); // 1 after the end of the stream (endOfStream) of the current source

// --- tracks -----------------------------------------------------------------
// All of this comes from the sourceInfo event of the uMS subscription: the addon doesn't report
// any of it, and only the pipeline knows what is INSIDE the file.

// 32 and not 12 (#92): an anime "Multi-Subs" goes past twelve subtitles, and the
// TV's list cut at 12 never matches by ordinal with the whole file —
// no ASS track went to the app's overlay, all stayed with the TV.
#define NV_FAIXA_MAX 32

typedef struct {
  char rotulo[48];   // "Ingles · Atmos 5.1" ou "Legenda 3"
  char idioma[8];    // "en"; empty when the file doesn't label
  int  numero;       // index that selectTrack expects
  int  ordinalMkv;   // AVPlay subtitleTrack ordinal; -1 if not reported
  // Matroska CodecID ("S_TEXT/ASS", "S_TEXT/UTF8", "S_HDMV/PGS"), read from the
  // MKV header; empty outside MKV. The tracks sheet marks the ASS subtitle
  // with this (#92): it is the track that the TV's pipeline draws badly.
  char codec[24];
} VideoFaixa;

int  video_n_audio(void);
int  video_n_legenda(void);
const VideoFaixa *video_audio(int i);
const VideoFaixa *video_legenda(int i);
int  video_legenda_ordinal_mkv(int i); // Tizen ordinal to match against TrackEntry
// Probe of the MKV header (language, codec and ordinal of the subtitles): 0 = not
// back yet (pending or running), 1 = back (with or without a match), 2 = there is no
// probe (MP4 source, no URL). The subtitles sheet waits for 1 before deciding
// whether the ASS track goes to the app's overlay or stays with the TV (#92).
int  video_mkv_sondado(void);
// Fires the probe now, without waiting for the buffer trigger. Harmless if it already ran.
void video_sondar_mkv_agora(void);
int  video_audio_atual(void);
int  video_legenda_atual(void);   // -1 = desligada

void video_escolher_audio(int i);
void video_escolher_legenda(int i);   // -1 desliga
// Text of the EMBEDDED subtitle in effect when the native player doesn't draw it
// (Samsung: AVPlay only delivers the text in onsubtitlechange, issue #122).
// Returns 1 and fills `dst` when there is dialogue on screen now; 0 on webOS (uMS
// draws) and on the Mac.
int  video_legenda_nativa(char *dst, int tam);

// External-file subtitle (OpenSubtitles). uMS downloads and syncs
// by itself; the app only passes the URL.
void video_legenda_externa(const char *url);
// uMS identifies the format by the URI's extension. Addons usually deliver
// /file/123 without .srt; this function makes the URI recognizable without changing the file.
void video_normalizar_url_legenda(const char *url, char *dst, unsigned tam);

// --- SUBTITLE STYLE -------------------------------------------------------
//
// PROVEN ON THE DEVICE (LG C9, webOS 4.10, 2026-09-02) with a movie playing: the
// five methods below really change the subtitle on screen. The test was visual and
// not by the return, because uMS responds `returnValue:true` FOR ANYTHING
// — it even accepted values I made up for `charEdgeType`. In this
// API the return code is evidence of nothing.
//
// The subtitle is drawn by the PIPELINE, below the GL surface: it doesn't show up
// in glReadPixels, same as the video. Verifying a change here requires looking at the screen.
//
// The values are the indices of the options offered in the sheet, not uMS's: the
// translation to the device's vocabulary lives in video.c, which is the one that knows the
// pipeline.
typedef struct {
  int tamanho;    // 50..200%, passo 10 (100 = padrao)
  int cor;        // indice em VIDEO_LEG_CORES
  int fundo;      // 0 nenhum; 1..4 = escuro 25/50/75/100%
  int posicao;    // -20..50, passo 5 (padrao 5); quantizado no uMS
  int borda;      // 0 nenhuma, 2 sombra projetada (1 legado migra para 2)
  int atrasoMs;   // negativo adianta
  int opacidade;  // 0..3 = texto 100/75/50/25%
  int negrito;    // 0 Netflix Sans Regular, 1 Netflix Sans Medium
} VideoLegendaEstilo;

#define VIDEO_LEG_NCORES 6
// Names that uMS accepts in charColor. Exposed because the sheet draws the
// labels and needs the same order.
extern const char *const VIDEO_LEG_CORES[VIDEO_LEG_NCORES];
extern const char *const VIDEO_LEG_CORES_PT[VIDEO_LEG_NCORES];

// Applies now, if there is a session. The style is KEPT and reapplied on each
// load: the pipeline is born anew with each video and doesn't carry the previous adjustment.
void video_legenda_estilo(const VideoLegendaEstilo *e);

// Truth about the stream, so the screen's badges don't lie.
int  video_tem_atmos(void);
// 1 only when the PIPELINE's hdrType says DolbyVision. The source's claim
// (video_definir_dv) deliberately doesn't count here: see the comment in video.c.
int  video_tem_dolby_vision(void);
const char *video_hdr(void);   // hdrType cru: "none", "HDR10", "DolbyVision"...
// Dimensions of the decoded FRAME, from videoInfo. They are what give the aspect ratio
// used by the player's zoom modes.
int  video_largura(void);
int  video_altura(void);

// --- BLACK SCREEN WITH AUDIO PLAYING -------------------------------------------
//
// IT CAN'T BE DETECTED, and this was MEASURED on this device, not supposed: uMS
// reports videoInfo, sourceInfo and loadCompleted normally on files that
// end up without an image (recorded case: videoInfo 3840x1606 hdrType=DolbyVision,
// loadCompleted at 3212 ms, black screen with the audio running). There is no
// DISPLAYED FRAME signal in uMS — currentTime advances driven by the audio. The attempt at
// automatic fallback by deadline is recorded as removed in video.c.
//
// The two automatic fallbacks that EXIST cover the case where the pipeline
// contradicts the source (we asked for DolbyVision and the hdrType comes back HDR10 or none). The
// remaining case is the worst: the pipeline CONFIRMS DolbyVision, the ACB accepts, and there is no
// frame. Automatically falling back there would break the DV that really works
// on MP4 profile 5 and 8 — and that is why the way out is for the person to say the screen is
// black, instead of the app guessing.
//
// video_forcar_sdr reloads the SAME source, at the current position, without claiming any
// HDR. The choice holds for the session: a later pipeline recovery doesn't
// bring Dolby Vision back behind their back.
//
// video_pode_forcar_sdr says whether the target has anything to renegotiate — only webOS does.
// On Tizen HDR is decided by the firmware's AVPlay and there is no equivalent; the
// interface uses this so as not to offer a button that does nothing.
int  video_pode_forcar_sdr(void);
void video_forcar_sdr(void);

void video_encerrar(void);

#endif
