#include "trailer.h"
#include "trailerapple.h"
#include "layout.h"
#include "ajustes.h"
#include "trailerfonte.h"
#include "gfx.h"
#include "text.h"
#include "idioma.h"
#include "anim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

static int    aberto, cheia, comSom;
static int    falhouUltima;
static GfxRect rect;
static char   fonteAtual[1024];
static Uint32 abertoEm;   // SDL_GetTicks of the current font's opening, for the log
#ifndef __EMSCRIPTEN__
static Uint32 premiumVisto;   // abertoEm of the trailer already reported as playing
#endif

#ifdef __EMSCRIPTEN__
// The iframe stays BEHIND the canvas (z-index 0 against the canvas's 1), in the
// same 16:9 framing that the stylesheet gives the canvas — that is why the
// measurements are computed from the canvas's REAL rectangle in the window, and
// not directly from 1920x1080. `origin` in the embed is what the IFrame API
// requires to accept postMessage; a wgt's origin is "file://" or "null", and
// then it goes without.
EM_JS(int, trailer_js_abrir, (const char *fonte, float x, float y, float w, float h, int som, float zoom, const char *proxy), {
  var id = UTF8ToString(fonte);
  var base = proxy ? UTF8ToString(proxy) : '';
  // TWO ELEMENTS, one per source: YouTube id -> <iframe> embed; http URL
  // (IMDb MP4, trailerimdb.h) -> the browser's own <video>, muted through the
  // attribute, without AVPlay (AVPlay's open costs ~1,8 s of main thread on this
  // TV, and the hero changes title on every arrow press).
  // No regex with "//" here: the C preprocessor reads it as a comment.
  var ehVideo = (id.indexOf('http://') === 0 || id.indexOf('https://') === 0);
  if (!ehVideo && !/^[A-Za-z0-9_-]{6,20}$/.test(id)) return 0;
  var T = Module.nvTrailer || (Module.nvTrailer = {
    f: null, id: '', estado: -1, som: 0, ehVideo: 0, geracao: 0
  });
  var cv = document.getElementById('canvas');
  if (!cv) return 0;
  var r = cv.getBoundingClientRect();
  var sx = r.width / 1920, sy = r.height / 1080;
  if (!T.f || T.id !== id) {
    var geracao = (T.geracao || 0) + 1;
    if (T.f && T.f.parentNode) { try { if (T.ehVideo) { T.f.pause(); T.f.removeAttribute('src'); T.f.load(); } } catch (e) {} T.f.parentNode.removeChild(T.f); }
    var f;
    if (ehVideo) {
      f = document.createElement('video');
      f.muted = !som; f.autoplay = true; f.playsInline = true; f.preload = 'auto';
      // The previous element can emit `error`/`ended` after being
      // removed. Publishing that state to the global object made the new
      // session close or sit in buffering as soon as A -> B -> A happened.
      // DIAGNOSTIC (log 1646, Samsung 1.4.1: the C opened the HLS and then
      // there was not ONE line about the video). One line per transition,
      // through the same channel as printf (window.__nvDiag -> panel, nv-log,
      // "Enviar registro"); waiting/stalled only the first of each, so as not
      // to flood.
      var t0 = Date.now(), vistos = {};
      var diz = function (ev, extra) {
        if (vistos[ev]) return; vistos[ev] = 1;
        var s = '[trailer-js] g' + geracao + ' ' + ev + ' +' + (Date.now() - t0) + 'ms' + (extra ? ' ' + extra : '');
        try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
      };
      f.addEventListener('loadedmetadata', function () { diz('loadedmetadata', f.videoWidth + 'x' + f.videoHeight + ' dur=' + (f.duration || 0).toFixed(1)); });
      f.addEventListener('canplay', function () { diz('canplay'); });
      f.addEventListener('stalled', function () { diz('stalled'); });
      f.addEventListener('playing', function () { diz('playing'); if (T.f === f && T.geracao === geracao) T.estado = 1; });
      f.addEventListener('waiting', function () { diz('waiting'); if (T.f === f && T.geracao === geracao && T.estado === 1) T.estado = 3; });
      f.addEventListener('ended', function () { diz('ended'); if (T.f === f && T.geracao === geracao) T.estado = 0; });
      f.addEventListener('error', function () {
        var me = f.error;
        diz('error', 'code=' + (me ? me.code : '?') + ' ' + (me && me.message ? me.message : ''));
        if (T.f === f && T.geracao === geracao) T.estado = -3;
      });
      setTimeout(function () { if (!vistos.playing && T.f === f) diz('sem playing em 8 s', 'readyState=' + f.readyState + ' networkState=' + f.networkState); }, 8000);
      T.f = f; T.id = id; T.estado = -1; T.som = som; T.ehVideo = 1; T.geracao = geracao;
      f.src = id;
      f.style.cssText = 'position:absolute;border:0;z-index:0;background:#000;pointer-events:none;object-fit:cover;';
      (document.body || document.documentElement).appendChild(f);
      var pr = f.play(); if (pr && pr.catch) pr.catch(function (e) { diz('play() recusado', e && e.name ? e.name : ''); if (T.f === f && T.geracao === geracao) T.estado = -3; });
    } else {
      f = document.createElement('iframe');
      // ERROR 153 (#136, AU7000): the direct embed from a wgt goes without Referer
      // and without origin, and YouTube answers "Video player configuration
      // error". With the recommendations service in the build, the iframe opens
      // ITS PAGE (/v1/trailer/yt), which embeds the player with a valid https
      // origin and relays the postMessage. Without the service, the direct embed
      // as before.
      var viaProxy = base.indexOf('https://') === 0;
      var org = (location.origin && location.origin !== 'null' && location.origin.indexOf('http') === 0) ? '&origin=' + encodeURIComponent(location.origin) : '';
      f.src = viaProxy
        ? base + '/v1/trailer/yt?id=' + id + '&mute=' + (som ? 0 : 1)
        : 'https://www.youtube.com/embed/' + id + '?autoplay=1&mute=' + (som ? 0 : 1) +
          '&controls=0&enablejsapi=1&rel=0&modestbranding=1&playsinline=1&iv_load_policy=3&fs=0&disablekb=1' + org;
      f.nvOrigem = viaProxy ? base.replace(/^(https:[/][/][^/]+).*$/, '$1') : '';
      f.setAttribute('allow', 'autoplay; encrypted-media');
      f.setAttribute('frameborder', '0');
      f.tabIndex = -1;
      f.style.cssText = 'position:absolute;border:0;z-index:0;background:#000;pointer-events:none;';
      f.nvGeracao = geracao;
      T.f = f; T.id = id; T.estado = -1; T.som = som; T.ehVideo = 0; T.geracao = geracao;
      T.pronto = 0;
      (document.body || document.documentElement).appendChild(f);
      // NO onReady IN 10 s = the player is not going to talk (route down, error
      // before the API, network): becomes an error (-3) and the caller moves on
      // to the next source or closes, instead of leaving YouTube's error
      // screen.
      setTimeout(function () {
        if (T.f !== f || T.geracao !== geracao || T.pronto || T.estado === 1 || T.estado === 3) return;
        var s = '[trailer-js] g' + geracao + ' youtube sem onReady em 10 s';
        try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
        T.estado = -3;
      }, 10000);
      if (!T.ouvinte) {
        T.ouvinte = 1;
        window.addEventListener('message', function (ev) {
          // Direct: the message comes from youtube.com. Through the service's page:
          // it comes from its origin (f.nvOrigem), relayed from the player
          // inside.
          if (T.ehVideo || !T.f || !T.f.contentWindow || ev.source !== T.f.contentWindow ||
              T.f.nvGeracao !== T.geracao || typeof ev.data !== 'string' ||
              !(ev.origin.indexOf('youtube.com') >= 0 || (T.f.nvOrigem && ev.origin === T.f.nvOrigem))) return;
          var m; try { m = JSON.parse(ev.data); } catch (e) { return; }
          if (!m) return;
          if (m.event === 'onReady' && T.f) {
            T.pronto = 1;
            T.f.contentWindow.postMessage(JSON.stringify({ event: 'listening', id: 1 }), '*');
          }
          // 2/5/100/101/150/152/153: the video does not play here. 153 is the AU7000's
          // (#136), without a valid Referer. -3 is the same error as the <video>:
          // the C closes and passes the turn, YouTube's error screen does not
          // stay.
          if (m.event === 'onError') {
            var s = '[trailer-js] g' + T.geracao + ' youtube onError ' + m.info;
            try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
            T.estado = -3;
            return;
          }
          if (T.estado === -3) return;   // error is final for this element
          if (m.event === 'infoDelivery' && m.info && typeof m.info.playerState === 'number') T.estado = m.info.playerState;
          if (m.event === 'onStateChange' && typeof m.info === 'number') T.estado = m.info;
        });
      }
      // The IFrame API only talks after "listening"; we send on load.
      f.addEventListener('load', function () {
        if (T.f !== f || T.geracao !== geracao) return;
        try { f.contentWindow.postMessage(JSON.stringify({ event: 'listening', id: 1 }), '*'); } catch (e) {}
      });
    }
  }
  // `zoom` > 1 enlarges the element around the center of the rectangle: the
  // canvas hole only lets you see the rectangle, so what is left over is cut —
  // and that is what removes the black bars of a 2.39:1 trailer inside a 16:9
  // frame.
  T.f.style.left = (r.left + (x - w * (zoom - 1) / 2) * sx) + 'px';
  T.f.style.top = (r.top + (y - h * (zoom - 1) / 2) * sy) + 'px';
  T.f.style.width = (w * zoom * sx) + 'px';
  T.f.style.height = (h * zoom * sy) + 'px';
  if (T.som !== som) {
    T.som = som;
    if (T.ehVideo) T.f.muted = !som;
    else if (T.f.contentWindow) { try { T.f.contentWindow.postMessage(JSON.stringify({ event: 'command', func: som ? 'unMute' : 'mute', args: [] }), '*'); } catch (e) {} }
  }
  return 1;
});
EM_JS(void, trailer_js_cmd, (const char *cmd), {
  var T = Module.nvTrailer;
  if (!T || !T.f) return;
  var c = UTF8ToString(cmd);
  if (T.ehVideo) { try { if (c === 'pauseVideo') T.f.pause(); else if (c === 'playVideo') T.f.play(); } catch (e) {} return; }
  if (!T.f.contentWindow) return;
  try { T.f.contentWindow.postMessage(JSON.stringify({ event: 'command', func: c, args: [] }), '*'); } catch (e) {}
});
EM_JS(void, trailer_js_fechar, (), {
  var T = Module.nvTrailer;
  if (!T) return;
  if (T.f) { try { if (T.ehVideo) { T.f.pause(); T.f.removeAttribute('src'); T.f.load(); } } catch (e) {} if (T.f.parentNode) T.f.parentNode.removeChild(T.f); }
  T.f = null; T.id = ''; T.estado = -1; T.geracao = (T.geracao || 0) + 1;
});
EM_JS(int, trailer_js_estado, (), {
  var T = Module.nvTrailer;
  return (T && T.f) ? T.estado : -2;
});
EM_JS(int, trailer_js_pausado, (), {
  var T = Module.nvTrailer;
  if (!T || !T.f) return 0;
  return T.ehVideo ? (T.f.paused ? 1 : 0) : (T.estado === 2 ? 1 : 0);
});
int trailer_suportado(void) { return 1; }
#else
// LG (and Mac, where video_iniciar returns 0 and none of this happens): the
// trailer is an MP4 on the TV's video plane. The volume can only be changed
// after the pipeline exists (mediaId), and the crop that removes the black bar
// only after the frame has a size — both stay pending and trailer_atualizar
// applies them.
#include "video.h"
static int volumePendente, recortePendente, pausado;
// The crop is REPEATED in the first seconds (see reaplicarAte): this TV's
// pipeline pins the plane at more than one point after the load (ACB bind,
// `playing`), and a crop requested too early can be swallowed by one of them.
static Uint32 reaplicarAte, reaplicarEm, tocandoDesde;
static int quadroInteiroEnviado;
// The volume is said AGAIN a few times after `playing` (0.4 s, 2 s, 5 s): the
// same reason as the crop, the pipeline settles in steps and a muted trailer
// was still heard (Roro, 06/12/2026, the expanded-poster trailer).
static int volumeReafirmado;
// SOUND SWAP IN PROGRESS (gemea): from the reload until the twin plays again.
// Meanwhile trailer_tocando stays 1, so no page takes the gap for a failure
// (no timeout, no rotation, the sound button stays), and trailer_imagem is 0,
// so the pages cover the empty video plane with their art instead of black.
static Uint32 trocandoDesde;
#define TRAILER_TROCA_MAX_MS 8000
// Sound swap in two steps (recarregarGemea / reabrirPasso).
static char   reabreFonte[1024];
static double reabrePos;
static Uint32 reabreEm;            // 0 = no load owed

// SOUND BY PLAYLIST, NOT BY VOLUME. Apple trailers on the LG come as two local
// playlists of the same variant (trailerapple.c): "-mudo.m3u8" without the
// audio rendition and "-play.m3u8" with it. Muted plays the silent one, so
// nothing can leak, whatever the TV does with setVolume (Roro's C4 ignored it,
// 06/12/2026). Writes in `dst` the twin that matches `som` and returns 1 when
// it differs from `fonte`; IMDb MP4s have no twin and stay on the volume.
static int gemea(const char *fonte, int som, char *dst, size_t n) {
  const char *de = som ? "-mudo.m3u8" : "-play.m3u8";
  const char *para = som ? "-play.m3u8" : "-mudo.m3u8";
  const char *p = fonte ? strstr(fonte, de) : NULL;
  if (!p || strncmp(fonte, "file://", 7)) return 0;
  snprintf(dst, n, "%.*s%s%s", (int)(p - fonte), fonte, para, p + strlen(de));
  { FILE *f = fopen(dst + 7, "r"); if (!f) return 0; fclose(f); }
  return 1;
}
// SOUND ON/OFF = PLAYLIST SWAP: "-play" (with Apple's audio rendition) and
// "-mudo" (without), reloaded at the same second. 1.5.86-1.5.90 tried a second
// audio-only media next to the video to keep it rolling, but LG's rule is ONE
// media (audio or video) at a time per app
// (webostv.developer.lge.com/faq "Can I use two video tags at the same time"),
// and CH+ crashed on the TV in every one of those versions. Never load a
// second media while a trailer plays.
static void somMudou(void);
#ifndef __EMSCRIPTEN__
static void recarregarGemea(int som);
static void recarregar(const char *fonte);
#endif

int trailer_suportado(void) {
#ifdef __APPLE__
  return 0;
#else
  // FAILURE DOES NOT LOCK, BUT HAS A CAP. The deploy kills the process and
  // relaunches it right after, and the LS2 hub can take a while to release the
  // previous name; only SUCCESS is definitive. The backoff and the cap live in
  // video_iniciar_auto (lsregistro.h): without a cap, records 1720-1774 called
  // LSRegister every 15 s for the whole session — 1327 PERMISSION refusals,
  // which does not change by itself. Play keeps trying (video_iniciar, the
  // person's request).
  static int sabe = 0;
  if (sabe) return 1;
  if (video_iniciar_auto()) sabe = 1;
  return sabe;
#endif
}
// The open source carries audio: a "-play" twin, or a source without a
// silent twin (IMDb MP4). Muting it is the stream's own volume (uMS
// setVolume, the call the webOS web engine makes for video.muted), so only
// this app goes quiet. 1.5.95 used the TV's master mute instead; Roro (08/12)
// did not want the whole TV muted, so the trailer never touches it now.
static int fonteComAudio(void) { return fonteAtual[0] && !strstr(fonteAtual, "-mudo.m3u8"); }
static void tvMudoAfirmar(void) { video_mudo_tv(0); }
static void nativoAplicar(void) {
  if (!aberto) return;
  tvMudoAfirmar();
  // The uMS setVolume works on this TV (proven the other way around: without it
  // the trailer played with sound).
  if (volumePendente && video_ativo()) { video_volume(comSom ? 100 : 0); volumePendente = 0; }
  if (tocandoDesde && volumeReafirmado < 3) {
    static const Uint32 em[3] = { 400, 2000, 5000 };
    if (SDL_GetTicks() - tocandoDesde >= em[volumeReafirmado]) {
      volumeReafirmado++;
      video_volume(comSom ? 100 : 0);
    }
  }
  // THE CROP ONLY AFTER `playing` + a breather. It is the player's order, the
  // only one in which the crop demonstrably takes on this TV: there the saved
  // mode goes to the plane in the videoInfo as a WHOLE frame and the real zoom
  // is only requested by the person with the movie already playing. Requested
  // before playing, the crop was accepted (-> 1) and ignored (20/09/2026, a
  // midnight of attempts).
  if (recortePendente && video_pronto() && video_largura() > 0 && video_altura() > 0 &&
      !video_tocando() && !quadroInteiroEnviado) {
    video_janela_fonte(0, 0, video_largura(), video_altura(),
                       (int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h);
    quadroInteiroEnviado = 1;
  }
  if (recortePendente && video_tocando() && !tocandoDesde) tocandoDesde = SDL_GetTicks();
  if (recortePendente && video_pronto() && video_largura() > 0 && video_altura() > 0 &&
      tocandoDesde && SDL_GetTicks() - tocandoDesde >= 800) {
    int vw = video_largura(), vh = video_altura();
    float z = ajustes_trailer_zoom();
    int sw, sh, sx, sy;
    // MATTED FRAME (Apple: 1920x804, 3836x1606) has no embedded bar — the bar is
    // the plane itself fitting 2.39 into 16:9. Fill the screen and crop the
    // SIDES down to 16:9, without the fixed zoom. A 16:9 frame (IMDb, with the
    // bar inside the image) gets the setting's zoom. "Original" (1.0) crops
    // nothing in either.
    if (z <= 1.001f) { sw = vw; sh = vh; }
    else if ((float)vw / (float)vh > 1.85f) { sh = vh; sw = (int)(vh * 16.0f / 9.0f); if (sw > vw) sw = vw; }
    else { sw = (int)(vw / z); sh = (int)(vh / z); }
    // NEVER STRETCHED: a card that is not 16:9 (the 4:3 editorial cards on the
    // Home, Roro 09/12) gets the middle of the frame at ITS shape, like the
    // art's own cover crop. Within 2% (the 565x320 poster, full screen) no
    // change.
    { float ra = rect.h > 1.0f ? rect.w / rect.h : 0.0f, fa = (float)sw / (float)sh;
      if (ra > 0.1f && SDL_fabsf(ra / fa - 1.0f) > 0.02f) {
        if (ra < fa) sw = (int)((float)sh * ra); else sh = (int)((float)sw / ra);
      } }
    // EVEN, as the player does (player.c, aplicarAspecto): the scaler
    // works in 4:2:0 and an odd origin or size gives half a pixel of chroma at
    // the edge — and 803 of height was what came out of here.
    sw &= ~1; sh &= ~1;
    sx = ((vw - sw) / 2) & ~1; sy = ((vh - sh) / 2) & ~1;
    if (video_recorte_fonte())
      video_janela_fonte(sx, sy, sw, sh,
                         (int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h);
    recortePendente = 0;
    if (!reaplicarAte) { reaplicarAte = SDL_GetTicks() + 6000; reaplicarEm = SDL_GetTicks() + 1500; }
  }
  if (reaplicarAte && SDL_GetTicks() >= reaplicarEm) {
    if (SDL_GetTicks() >= reaplicarAte) reaplicarAte = 0;
    else { reaplicarEm = SDL_GetTicks() + 1500; video_recorte_reaplicar(); }
  }
}
#endif

void trailer_abrir(const char *fonte, GfxRect r, int som, int modoCheia) {
  int nova;
  if (!trailer_suportado() || !fonte || !fonte[0]) return;
  // SAMSUNG IS ALWAYS MUTED, also in full screen (owner, 22/09/2026: "trailer
  // fica mudo"). The lock is HERE, on the only path to the element, and not just
  // in whoever calls: a forgotten `som` 1 in a new caller would unmute the
  // YouTube embed (mute=0) and go back to promising sound where Apple has none.
  if (!trailerfonte_com_som(trailerfonte_tizen())) som = 0;
#ifndef __EMSCRIPTEN__
  // ONE STREAM, ALWAYS WITH ITS AUDIO (Roro, 08/12: "everything seamless"):
  // the "-play" playlist even when muted. Muted is the stream's own volume
  // (uMS setVolume 0 + audioOutput:false, nativoAplicar), so sound on/off and
  // poster <-> full screen never reload. The "-mudo" copy is still written by
  // trailerapple.c but no longer chosen.
  { static char efetiva[1024];
    if (gemea(fonte, 1, efetiva, sizeof efetiva)) fonte = efetiva; }
  // THE SAME TRAILER IN ANOTHER PLACE OR WITH THE OTHER SOUND (the poster
  // growing to full screen with sound and back, the title page's background
  // trailer growing on the button): not a new trailer, and not a window move
  // on the live pipeline either. Unload, then load again at the same second
  // in the new place (recarregar). Moving a cropped trailer plane and then
  // unloading it crashed the app on CH+ (Roro, 1.5.80); the new rect only goes
  // to the NEW pipeline, which the ACB bind places there.
  if (aberto && fonteAtual[0]) {
    char irma[1024];
    int mesma = !strcmp(fonteAtual, fonte) ||
                (gemea(fonteAtual, som, irma, sizeof irma) && !strcmp(irma, fonte));
    int moveu = SDL_fabsf(r.x - rect.x) > 1.0f || SDL_fabsf(r.y - rect.y) > 1.0f ||
                SDL_fabsf(r.w - rect.w) > 1.0f || SDL_fabsf(r.h - rect.h) > 1.0f;
    // Same stream: no reload; the window moves once and the volume follows
    // (the normal path below). Only a different playlist of the same trailer
    // (an old "-mudo" one) still goes through the unload/reload.
    if (mesma && !strcmp(fonteAtual, fonte) && som != comSom) {
      somMudou();
      printf("[trailer] som %s (mesmo stream, sem recarregar)\n", som ? "ligado" : "desligado");
      fflush(stdout);
    }
    if (mesma && strcmp(fonteAtual, fonte) && (moveu || som != comSom)) {
      rect = r; cheia = modoCheia;
      if (som != comSom) {
        comSom = som; volumePendente = 1;
        printf("[trailer] som %s\n", som ? "ligado" : "desligado"); fflush(stdout);
      }
      recarregar(fonte);
      return;
    }
  }
#endif
  nova = strcmp(fonteAtual, fonte) != 0;
#ifdef __EMSCRIPTEN__
  // THE SESSION STATE at each attempt (owner: "played a trailer and then none
  // plays anymore"). If something stayed stuck here — an old element still open,
  // an old failure, a JS state that does not go back to -2 — this line shows it
  // in the next Samsung's log, without needing a TV on the desk.
  if (nova) {
    printf("[trailer] tentativa: aberto=%d cheia=%d falhou=%d estado=%d anterior=%.40s\n",
           aberto, cheia, falhouUltima, trailer_js_estado(), fonteAtual[0] ? fonteAtual : "-");
    fflush(stdout);
  }
#endif
  if (nova) falhouUltima = 0;
#ifdef __EMSCRIPTEN__
  if (!trailer_js_abrir(fonte, r.x, r.y, r.w, r.h, som, ajustes_trailer_zoom(), NV_REC_URL)) return;
#else
  if (nova) {
    if (!video_tocar(fonte)) return;
    snprintf(fonteAtual, sizeof fonteAtual, "%s", fonte);
    comSom = som; aberto = 1;
    tvMudoAfirmar();
    volumePendente = 1; recortePendente = 1; pausado = 0; reaplicarAte = 0;
    tocandoDesde = 0; quadroInteiroEnviado = 0; volumeReafirmado = 0; trocandoDesde = 0;
  } else if (comSom != som) volumePendente = 1;
  // A PLAYING trailer that moves (CH+ to full screen, Back to the poster)
  // gets ONE window call: the cropped one nativoAplicar sends next frame.
  // A plain window first and the crop right after was two plane changes in
  // one frame on the live pipeline.
  if (nova || !video_tocando()) video_janela((int)r.x, (int)r.y, (int)r.w, (int)r.h);
  if (!nova) recortePendente = 1;
#endif
  if (nova) {
    snprintf(fonteAtual, sizeof fonteAtual, "%s", fonte);
    abertoEm = SDL_GetTicks();
    printf("[trailer] %.60s %s%s\n", fonte, modoCheia ? "tela cheia" : "no fundo", som ? " com som" : " mudo");
    fflush(stdout);
  }
  rect = r; aberto = 1; cheia = modoCheia; comSom = som;
#ifndef __EMSCRIPTEN__
  nativoAplicar();
#endif
}

void trailer_rect(GfxRect r) {
  if (!aberto) return;
  rect = r;
#ifdef __EMSCRIPTEN__
  trailer_js_abrir(fonteAtual, r.x, r.y, r.w, r.h, comSom, ajustes_trailer_zoom(), NV_REC_URL);
#else
  video_janela((int)r.x, (int)r.y, (int)r.w, (int)r.h);
  recortePendente = 1;
  nativoAplicar();
#endif
}

void trailer_fechar(void) {
  if (!aberto) return;
#ifdef __EMSCRIPTEN__
  trailer_js_fechar();
#else
  video_parar();
  video_mudo_tv(0);
#endif
  aberto = 0; cheia = 0; fonteAtual[0] = 0;
#ifndef __EMSCRIPTEN__
  reabreEm = 0;
#endif
}

int trailer_aberto(void)  { return aberto; }
int trailer_som(void)     { return aberto && comSom; }
int trailer_som_disponivel(void) { return aberto && trailerfonte_com_som(trailerfonte_tizen()); }
void trailer_definir_som(int som) {
  if (!aberto || !trailerfonte_com_som(trailerfonte_tizen())) return;
  som = som != 0;
  if (som == comSom) return;
  comSom = som;
  somMudou();
  printf("[trailer] som %s\n", som ? "ligado" : "desligado");
  fflush(stdout);
#ifndef __EMSCRIPTEN__
  // SEAMLESS (Roro, 08/12: "it should continue rolling"): the stream already
  // has its audio, so sound off/on is the stream's volume; the video never
  // stops. Only the silent twin needs the swap to get audio, once.
  if (!fonteComAudio()) recarregarGemea(som);
  else { printf("[trailer] som: volume do stream %d, sem recarregar\n", som ? 100 : 0); fflush(stdout); }
  volumePendente = 1;
  nativoAplicar();
#endif
}
#ifndef __EMSCRIPTEN__
// THE SOUND SWAP: unload, wait, load the twin playlist ("-play" with the
// audio rendition, "-mudo" without) at the same second. video_tocar_em holds
// "play" until the pipeline has sought, so the twin never shows its first
// frames. The new rect (a poster growing to full screen) only goes to the NEW
// pipeline.
//
// NEVER unload and load back to back, and never load while the TV is still
// binding the previous load to its plane: CH+ crashed the TV in 1.5.80-1.5.90
// on swaps done in one frame, while the poster-to-poster path (unload, then a
// load at least ~0.3 s later) never did. So the swap follows that same proven
// order: unload now, load TRAILER_REABRE_MS later, once video_bind_ativo() is 0.
// Meanwhile trailer_trocando() is 1, so the pages cover the plane with art.
#define TRAILER_REABRE_MS 500u
static void recarregar(const char *outra) {
  char nova[1024];
  double pos = reabreEm ? reabrePos : video_pos();
  snprintf(nova, sizeof nova, "%s", outra);   // `outra` may be fonteAtual itself
  if (!reabreEm) video_parar();
  snprintf(reabreFonte, sizeof reabreFonte, "%s", nova);
  snprintf(fonteAtual, sizeof fonteAtual, "%s", nova);
  reabrePos = pos;
  reabreEm = SDL_GetTicks() + TRAILER_REABRE_MS; if (!reabreEm) reabreEm = 1;
  recortePendente = 1; pausado = 0; reaplicarAte = 0;
  tocandoDesde = 0; quadroInteiroEnviado = 0; volumeReafirmado = 0;
  trocandoDesde = SDL_GetTicks(); if (!trocandoDesde) trocandoDesde = 1;
  printf("[trailer] troca: descarregado em %.1f s, recarrega em %u ms\n", pos, TRAILER_REABRE_MS);
  fflush(stdout);
}
static void recarregarGemea(int som) {
  char outra[1024];
  if (gemea(fonteAtual, som, outra, sizeof outra)) recarregar(outra);
}
static void reabrirPasso(void) {
  if (!reabreEm || (Sint32)(SDL_GetTicks() - reabreEm) < 0) return;
  if (video_bind_ativo()) return;
  reabreEm = 0;
  trocandoDesde = SDL_GetTicks(); if (!trocandoDesde) trocandoDesde = 1;
  video_janela((int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h);
  printf("[trailer] troca: carrega %.60s em %.1f s\n", reabreFonte, reabrePos);
  fflush(stdout);
  if (!video_tocar_em(reabreFonte, reabrePos)) { falhouUltima = 1; trailer_fechar(); return; }
  tvMudoAfirmar();
}
#endif
int trailer_tecla_som(const SDL_Event *e) {
  SDL_Keycode k;
  int sc;
  if (e->type != SDL_KEYDOWN || !trailer_som_disponivel()) return 0;
  k = e->key.keysym.sym; sc = e->key.keysym.scancode;
  if (sc == NV_SCANCODE_CH_UP || k == SDLK_PAGEUP)     { trailer_definir_som(1); return 1; }
  if (sc == NV_SCANCODE_CH_DOWN || k == SDLK_PAGEDOWN) { trailer_definir_som(0); return 1; }
  if (sc == NV_SCANCODE_GREEN || k == SDLK_m) {
    if (!e->key.repeat) trailer_definir_som(!trailer_som());
    return 1;
  }
  return 0;
}
int trailer_cheia(void)   { return aberto && cheia; }
int trailer_trocando(void) {
#ifdef __EMSCRIPTEN__
  return 0;
#else
  if (!trocandoDesde) return 0;
  if (!aberto || video_falhou() || SDL_GetTicks() - trocandoDesde > TRAILER_TROCA_MAX_MS ||
      (video_pronto() && video_tocando())) trocandoDesde = 0;
  return trocandoDesde != 0;
#endif
}
int trailer_tocando(void) {
#ifdef __EMSCRIPTEN__
  // 1 = PLAYING, 3 = BUFFERING (there is already an image), in the IFrame API.
  int e = aberto ? trailer_js_estado() : -2;
  return e == 1 || e == 3;
#else
  if (trailer_trocando()) return 1;
  return aberto && video_pronto() && !video_falhou() && !video_terminou();
#endif
}
int trailer_imagem(void) { return trailer_tocando() && !trailer_trocando(); }
// The playing picture already has its cropped window (nativoAplicar). Until
// then the plane shows the whole frame squeezed into the rect.
int trailer_recortado(void) { return aberto && !recortePendente; }
const char *trailer_fonte(void) { return aberto ? fonteAtual : ""; }

// SOUND CUE (Roro, 09/12: "some small UI volume icon pop up and fade in and
// out as I mute/unmute"): a small dark glass disc with the Lucide speaker,
// top-right of wherever the trailer plays, for ~1.2 s after each toggle.
static Uint32 somMudouEm;
#define CUE_ENTRA_MS 160u
#define CUE_FICA_MS  750u
#define CUE_SAI_MS   380u
static void somMudou(void) { somMudouEm = SDL_GetTicks(); if (!somMudouEm) somMudouEm = 1; }
void trailer_desenhar_som(Uint32 agora) {
  Uint32 d;
  float a, esc, tam, m, cx, cy;
  GfxRect disco, ic;
  if (!somMudouEm || !aberto) return;
  d = agora - somMudouEm;
  if (d >= CUE_ENTRA_MS + CUE_FICA_MS + CUE_SAI_MS) { somMudouEm = 0; return; }
  if (d < CUE_ENTRA_MS) { float p = (float)d / CUE_ENTRA_MS; a = anim_suave(p); esc = 0.82f + 0.18f * anim_suave(p); }
  else if (d < CUE_ENTRA_MS + CUE_FICA_MS) { a = 1.0f; esc = 1.0f; }
  else { float p = (float)(d - CUE_ENTRA_MS - CUE_FICA_MS) / CUE_SAI_MS; a = 1.0f - anim_suave(p); esc = 1.0f - 0.06f * p; }
  // Smaller on a poster, a touch bigger over a full-screen picture.
  tam = (rect.w >= NV_TELA_W * 0.9f ? 76.0f : 56.0f) * esc;
  m = rect.w >= NV_TELA_W * 0.9f ? 56.0f : 16.0f;
  cx = rect.x + rect.w - m - 38.0f * (rect.w >= NV_TELA_W * 0.9f ? 1.0f : 0.737f);
  cy = rect.y + m + 38.0f * (rect.w >= NV_TELA_W * 0.9f ? 1.0f : 0.737f);
  disco = (GfxRect){ cx - tam * 0.5f, cy - tam * 0.5f, tam, tam };
  gfx_cor(disco, NV_RAIO_PILL, 0.06f, 0.06f, 0.07f, 0.62f * a);
  ic = (GfxRect){ cx - tam * 0.23f, cy - tam * 0.23f, tam * 0.46f, tam * 0.46f };
  gfx_icone(ic, comSom ? "plr_volume-2" : "plr_volume-x", 1.0f, 1.0f, 1.0f, 0.96f * a);
}

// Full-screen trailer: the sound state and the arrows, bottom left, so the
// person knows UP/DOWN toggle the sound.
void trailer_desenhar_ajuda(float a) {
  TxtLinha l;
  GfxRect r;
  if (!aberto || !cheia || a <= 0.01f || !trailer_som_disponivel()) return;
  l = txt_linha(TXT_CAPTION2, trailer_som()
                ? i18n("Som ligado · ↓ silencia · Voltar fecha")
                : i18n("Sem som · ↑ liga o som · Voltar fecha"), 245, 245, 245, 255);
  r = (GfxRect){ 96, NV_TELA_H - 96 - l.h - 28, l.w + 56, l.h + 28 };
  gfx_cor(r, NV_RAIO_PILL, 0.08f, 0.08f, 0.09f, 0.72f * a);
  txt_desenhar_alpha(l, r.x + 28, r.y + 14, a);
}
GfxRect trailer_retangulo(void) { return rect; }
int trailer_estado(void) {
#ifdef __EMSCRIPTEN__
  return aberto ? trailer_js_estado() : -2;
#else
  return -9;
#endif
}

int trailer_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || !cheia || e->type != SDL_KEYDOWN) return 0;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { trailer_fechar(); return 1; }
  // UP / DOWN: sound on and off. Every trailer starts muted (Roro, 05/12/2026);
  // the full-screen page shows which arrow does what.
  if (trailer_tecla_som(e)) return 1;
  if (k == SDLK_UP)   { trailer_definir_som(1); return 1; }
  if (k == SDLK_DOWN) { trailer_definir_som(0); return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
#ifdef __EMSCRIPTEN__
    trailer_js_cmd(trailer_js_pausado() ? "playVideo" : "pauseVideo");
#else
    pausado = !pausado;
    video_pausar(pausado);
#endif
    return 1;
  }
  return 1;   // in full screen the rest of the keyboard does not go to the page behind
}

void trailer_atualizar(Uint32 agora) {
  (void)agora;
#ifdef __EMSCRIPTEN__
  // STATE TRANSITION as the C sees it (-1 created, 1 playing, 3 buffering,
  // 0 end, -3 error, -2 no element), with the time since opening. With the
  // element's `[trailer-js]` next to it, the log says whether the video failed,
  // whether it stayed without `playing`, or whether the screen was what closed
  // it. Only on the edge: 1 line per change, not per frame.
  { static int visto = -2;
    int e = aberto ? trailer_js_estado() : -2;
    if (e != visto) {
      // `agora` comes from the start of the frame and abertoEm from SDL_GetTicks in
      // the middle of it: in the opening frame the difference is negative, it
      // becomes 0.
      Sint32 ms = abertoEm ? (Sint32)(agora - abertoEm) : 0;
      printf("[trailer] estado %d -> %d +%dms\n", visto, e, ms > 0 ? (int)ms : 0);
      fflush(stdout);
      visto = e;
    } }
  // Ended (0 = ENDED) or failed (-3, only the <video>): closes and the art comes
  // back.
  if (aberto && trailer_js_estado() == -3) {
    falhouUltima = 1;
    trailer_fechar();
  } else if (aberto && trailer_js_estado() == 0) trailer_fechar();
#else
  if (!aberto) return;
  reabrirPasso();
  video_bombear();
  nativoAplicar();
  // Ended or the source failed: closes and the page goes back to the art.
  // A 4K/HEVC/HDR Apple variant this TV can't play: the same trailer again
  // on H.264, in place (trailerapple_premium_falhou rewrote the playlist).
  if (!reabreEm && video_falhou() && fonteAtual[0] && !video_terminou() &&
      trailerapple_premium_falhou(fonteAtual)) {
    printf("[trailer] variante premium falhou: recarregando em H.264\n");
    fflush(stdout);
    recarregar(fonteAtual);
    return;
  }
  if (premiumVisto != abertoEm && video_tocando() && video_pos() > 0.5) {
    premiumVisto = abertoEm;
    trailerapple_premium_tocou(fonteAtual);
  }
  if (!reabreEm && (video_terminou() || video_falhou())) {
    if (video_falhou()) trailerapple_h264_falhou(fonteAtual);
    falhouUltima = video_falhou() ? 1 : 0;
    trailer_fechar();
  }
#endif
}

int trailer_falhou(void) { return falhouUltima; }
