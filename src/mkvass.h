// Text subtitle EMBEDDED in a Matroska, harvested by HTTP Range and delivered to the
// app's overlay — without downloading the movie (#92, phase 3).
//
// WHY IT EXISTS. LG's uMS pipeline draws S_TEXT/ASS as running text:
// no position, no color, and swallowing simultaneous events (the line at the bottom and the
// sign at the top). The app already has an overlay that understands ASS (legenda.c +
// player.c), but it only received an EXTERNAL file. What was missing was getting the TEXT
// of the track from inside the MKV that is already playing.
//
// HOW. The spike tests/spike_mkv_ass.py proved that ffmpeg and mkvmerge write
// ONE CuePoint PER BLOCK of the subtitle track, with CueRelativePosition. So:
// SeekHead -> Cues (normally at the END of the file) -> the track's CuePoints ->
// one small Range per block. Measured cost: 0.07% of the bytes; the real cost is
// LATENCY (~2 Ranges per line), which is why the harvest is done AHEAD OF THE
// PLAYHEAD, in a window of MKVASS_JANELA_SEG seconds, with a cap on requests
// per second — and not all at once.
//
// IT IS NOT A DEMUXER. It decodes nothing. With the track's index, it reads ONLY the bytes
// it points to. WITHOUT the track's index (mkvmerge --cues none, a remux that only
// indexes the video, a CuePoint without CueRelativePosition) it SCANS the Clusters in
// windows, skipping the other tracks' payload — it costs bandwidth, and that is why it only
// kicks in in that case and warns in the log (#92: before it was a no-go and the track went back to the
// TV's renderer, which flickers and cuts half the sentence).
//
// SIDECAR. On finishing (or on leaving with what it harvested), the ASS or SRT body goes
// to dados_dir()/mkvass-<url hash>.ass; on the next opening of the SAME URL
// it comes back from there without a single Range. A debrid URL that changes every session
// is not reused — it is the price of having no other identifier for the file.
//
// TIME. Each event's Start is the Cluster's timestamp + the block's relative,
// in the Segment's TimestampScale (1 ms by default), counted from the START OF THE
// FILE. The player's posSeg comes from uMS's currentTime, which ALSO counts from the
// start of the file — the same origin that the external SRT subtitle already uses and that
// works. There is no offset compensation: if one day a file starts at a
// Cluster with Timestamp != 0 and uMS reports 0 there, the drift shows up the same
// for the external SRT, and the sheet's "Atraso" (delay) adjustment is the remedy.
//
// SAMSUNG (Tizen): the AVPlay URL also feeds this collector. The overlay uses
// Range via rede.c's XHR; while it collects, the native track stays silent.
// If the server/file does not allow recoverable extraction, the module hands the
// track back to AVPlay as a fallback.
#ifndef NV_MKVASS_H
#define NV_MKVASS_H

// States. Those >= MKVASS_NOGO are terminal: the sheet shows the reason and goes back to
// letting the pipeline draw.
enum {
  MKVASS_OCIOSO = 0,       // nada pedido
  MKVASS_PREPARANDO,       // lendo cabecalho e Cues
  MKVASS_COLHENDO,         // index ready, harvesting ahead of the playhead
  MKVASS_COMPLETO,         // all blocks delivered (or complete sidecar)
  MKVASS_NOGO = 10,
  MKVASS_NOGO_NAO_MKV = 10, // no EBML signature (MP4, error HTML...)
  MKVASS_NOGO_SEM_RANGE,   // server returned the start of the file where we asked for the end
  MKVASS_NOGO_FAIXA,       // the requested track is not ASS/SSA nor S_TEXT/UTF8
  MKVASS_NOGO_SEM_INDICE,  // no Cues, or no CuePoint for the subtitle track
  MKVASS_NOGO_SEM_REL,     // CuePoints exist but without CueRelativePosition
  MKVASS_NOGO_REDE,        // Range falhou repetidamente (PASSAGEIRO: timeout, 5xx, 429, 403 com varias conexoes)
  MKVASS_NOGO_HTTP,        // the server REFUSED for good (404, 410, 401, 400, 416 at byte 0,
                           // 403 with a single connection) — see mkvass_ultima_falha
  MKVASS_NOGO_RESTO        // the server refused the REST of a cut-off Range (0 bytes, #92
                           // v1.4.7): TRANSIENT, but with a long backoff (20, 30, 45, 60 s)
};

// Starts harvesting track `numeroFaixa` (Matroska's TrackNumber, the same
// `numero` as VideoFaixa) of `url`, in its own thread. Replaces any
// previous harvest. Does NOT block.
void mkvass_iniciar(const char *url, int numeroFaixa);
// Tizen variant: uses the subtitleTrack ordinal published by AVPlay and
// resolves it to TrackNumber by reading Tracks before querying the CuePoints.
void mkvass_iniciar_ordinal(const char *url, int ordinalFaixa);

// Call ONCE PER FRAME with the player's position: it is what moves the harvest
// window. Cheap — it only compares and wakes the thread when the position moved.
void mkvass_passo(double posSeg);
// The app's track only replaces the native subtitle when the blocks near the
// playhead have already been published. After a seek, goes back to 0 until the new
// window is ready; avoids silence and lines that arrive late from the network.
int mkvass_janela_pronta(double posSeg, double adianteSeg);
// How much VIDEO buffer there is ahead of the playhead, in seconds; negative =
// unknown. Only the SCAN uses it: below 20 s it pauses, so as not to
// compete for the connection with the video. Call together with mkvass_passo.
void mkvass_folga(double segundosAFrente);

// New attempt at the SAME url and track as the last request, after a transient
// no-go (see mkvass_recuo_ms). The document already in the overlay
// stays on screen: the new thread's first delivery is an update, not a
// load from scratch — as long as the subtitle is still of the same generation.
void mkvass_retomar(void);
// Same, for when the TV is drawing FOR NOW (faixas.c): the thread does NOT
// deliver what it already had (partial sidecar) — only from the first NEW
// block, or the end of the track. Without this the overlay turned back on with the old text
// on top of the TV's subtitle until the network was really back.
void mkvass_retomar_segurando(void);

// FALLBACK-TO-TV POLICY. Receives the no-go, how many attempts have already been
// made in this track choice and how many times the Range has already been refused.
// Returns the backoff in ms before trying again, or 0 when the track must
// go back to the TV FOR GOOD.
//   TRANSIENT (network, timeout, 5xx, CDN brake, Range refused once):
//     2, 5, 15, 30 s and then 60 s, with NO LIMIT on attempts (#92: three failures
//     in a row handed the track to the TV forever, with "network failure").
//   REST REFUSED (MKVASS_NOGO_RESTO): 20, 30, 45 and then 60 s. The server
//     that refused to continue a cut-off Range refuses again 2 s later.
//   DEFINITIVE (not MKV, codec not ASS, no index, Range refused again,
//     definitive HTTP refusal): 0.
// The caller (faixas.c) keeps the app's overlay for the first
// MKVASS_TENTATIVAS_OVERLAY attempts; from there on the TV draws FOR NOW
// and the app keeps trying in the background — when an attempt
// delivers again, the track goes back to the overlay.
#define MKVASS_TENTATIVAS_OVERLAY 2
long mkvass_recuo_ms(int estado, int falhas, int recusasRange);

// PREFETCH BEFORE THE VIDEO (#92, v1.4.7, webOS 25 + Real-Debrid). In the reporter's
// log, every mkvass Range made WITH THE VIDEO PLAYING was cut (77465
// and 11929 bytes, always the same) and the request for the rest came back with zero bytes;
// the video, of the same file, played. One hypothesis (not proven) is the CDN
// limiting connections to the same file while the pipeline holds one. So
// what the subtitle needs to start — header, Tracks, attached fonts,
// Cues and the blocks of the first minutes — is read BEFORE the URL goes to the
// pipeline, with a cap of MKVASS_PREBUSCA_MS; once the cap is reached the video starts with
// what arrived and the thread continues in the background, as always.
//
// `escolher` receives the languages of the file's subtitles IN TrackEntry ORDER
// (the same as the ordinal) and returns the ordinal to harvest, or -1. If the chosen one is
// neither ASS/SSA nor S_TEXT/UTF8, or nothing matches, the thread ends after the header.
// `fracInicio` (0..1) is where the player will resume, as a fraction of the duration: the
// prefetched window starts there (the duration comes from the file's own Info).
//
// The thread does NOT DELIVER to the overlay while nobody adopts it: when faixas.c
// calls mkvass_iniciar_ordinal with the SAME url and the SAME ordinal, the live thread is
// ADOPTED — nothing is requested again — and the first delivery goes out immediately. A different
// track, mkvass_parar or another url end the prefetch.
// Returns 1 if the prefetch started.
#ifndef MKVASS_PREBUSCA_MS
#define MKVASS_PREBUSCA_MS 4000
#endif
typedef int (*MkvassEscolher)(const char *const *idiomas, int n);
int  mkvass_prebuscar(const char *url, MkvassEscolher escolher, double fracInicio);
// 0 = no prefetch; 1 = running; 2 = finished (ready, gave up, or there was no
// compatible text track). The player holds the video until != 1 or the cap.
int  mkvass_prebusca_fase(void);
// Copy of the START of the file that the prefetch read (the same chunk where the
// header probe looks for Tracks), so video.c's probe does not request it
// again over the network while the video plays. 1 if there was one; *buf belongs to the caller.
// With buf or n NULL it only answers whether there is one, without copying.
int  mkvass_cabecalho(const char *url, unsigned char **buf, long *n);
// Does the video pipeline have the URL open? Diagnostic for #92: every Range failure
// says whether it happened "with the video open" or "before the video", so the
// next log separates "the CDN refuses while the video plays" from the rest.
void mkvass_video_aberto(int aberto);

// The last Range failure of the current harvest: HTTP code (0 = no response) and
// libcurl's (28 = deadline; 0 on Tizen). For the log and the fallback notice.
void mkvass_ultima_falha(int *http, int *curl);

// Stops the harvest and writes the partial sidecar with what already came. Does NOT block:
// the thread ends on its own (it may be in the middle of a Range).
void mkvass_parar(void);

int  mkvass_estado(void);
// 1 when the state is one of the no-gos.
int  mkvass_nogo(void);
// 1 when the harvest is by SCANNING the Clusters (the index did not point to the
// track's blocks: no CuePoint for it, or no CueRelativePosition). It costs
// bandwidth; the sheet says so next to the track.
int  mkvass_varredura(void);
// 1 while a harvest thread is alive (the test waits on this).
int  mkvass_ocupado(void);

// Telemetria: Ranges feitos, bytes baixados, blocos colhidos e total de
// blocos indexados. Qualquer ponteiro pode ser NULL.
void mkvass_estatisticas(long *pedidos, long *bytes, int *colhidos, int *total);

#endif
