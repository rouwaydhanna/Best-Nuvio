#include "trailer.h"
#include "trailer_apple.h"
#include "layout.h"
#include "settings.h"
#include "trailer_source.h"
#include "gfx.h"
#include "text.h"
#include "lang.h"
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

static int    is_open, full, withSound;
static int    failedLast;
static GfxRect rect;
static char   sourceCurrent[1024];
static Uint32 isOpenEm;   // SDL_GetTicks of the current font's opening, for the log
#ifndef __EMSCRIPTEN__
static Uint32 premiumWatched;   // isOpenEm of the trailer already reported as playing
#endif

#ifdef __EMSCRIPTEN__
// The iframe stays BEHIND the canvas (z-index 0 against the canvas's 1), in the
// same 16:9 framing that the stylesheet gives the canvas — that is why the
// measurements are computed from the canvas's REAL rectangle in the window, and
// not directly from 1920x1080. `origin` in the embed is what the IFrame API
// requires to accept postMessage; a wgt's origin is "file://" or "null", and
// then it goes without.
EM_JS(int, trailer_js_open, (const char *source2, float x, float y, float w, float h, int sound, float zoom, const char *proxy), {
  var id = UTF8ToString(source2);
  var base = proxy ? UTF8ToString(proxy) : '';
  // TWO ELEMENTS, one per source: YouTube id -> <iframe> embed; http URL
  // (IMDb MP4, trailer_imdb.h) -> the browser's own <video>, muted through the
  // attribute, without AVPlay (AVPlay's open costs ~1,8 s of main thread on this
  // TV, and the hero changes title on every arrow press).
  // No regex with "//" here: the C preprocessor reads it as a comment.
  var ehVideo = (id.indexOf('http://') === 0 || id.indexOf('https://') === 0);
  if (!ehVideo && !/^[A-Za-z0-9_-]{6,20}$/.test(id)) return 0;
  var T = Module.nvTrailer || (Module.nvTrailer = {
    f: null, id: '', state: -1, sound: 0, ehVideo: 0, gen: 0
  });
  var cv = document.getElementById('canvas');
  if (!cv) return 0;
  var r = cv.getBoundingClientRect();
  var sx = r.width / 1920, sy = r.height / 1080;
  if (!T.f || T.id !== id) {
    var gen = (T.gen || 0) + 1;
    if (T.f && T.f.parentNode) { try { if (T.ehVideo) { T.f.pause(); T.f.removeAttribute('src'); T.f.load(); } } catch (e) {} T.f.parentNode.removeChild(T.f); }
    var f;
    if (ehVideo) {
      f = document.createElement('video');
      f.muted = !sound; f.autoplay = true; f.playsInline = true; f.preload = 'auto';
      // The previous element can emit `error`/`ended` after being
      // removed. Publishing that state to the global object made the new
      // session close or sit in buffering as soon as A -> B -> A happened.
      // DIAGNOSTIC (log 1646, Samsung 1.4.1: the C opened the HLS and then
      // there was not ONE line about the video). One line per transition,
      // through the same channel as printf (window.__nvDiag -> panel, nv-log,
      // "Enviar registro"); waiting/stalled only the first of each, so as not
      // to flood.
      var t0 = Date.now(), watched2 = {};
      var says = function (ev, extra) {
        if (watched2[ev]) return; watched2[ev] = 1;
        var s = '[trailer-js] g' + gen + ' ' + ev + ' +' + (Date.now() - t0) + 'ms' + (extra ? ' ' + extra : '');
        try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
      };
      f.addEventListener('loadedmetadata', function () { says('loadedmetadata', f.videoWidth + 'x' + f.videoHeight + ' dur=' + (f.duration || 0).toFixed(1)); });
      f.addEventListener('canplay', function () { says('canplay'); });
      f.addEventListener('stalled', function () { says('stalled'); });
      f.addEventListener('playing', function () { says('playing'); if (T.f === f && T.gen === gen) T.state = 1; });
      f.addEventListener('waiting', function () { says('waiting'); if (T.f === f && T.gen === gen && T.state === 1) T.state = 3; });
      f.addEventListener('ended', function () { says('ended'); if (T.f === f && T.gen === gen) T.state = 0; });
      f.addEventListener('error', function () {
        var me = f.error;
        says('error', 'code=' + (me ? me.code : '?') + ' ' + (me && me.message ? me.message : ''));
        if (T.f === f && T.gen === gen) T.state = -3;
      });
      setTimeout(function () { if (!watched2.playing && T.f === f) says('sem playing em 8 s', 'readyState=' + f.readyState + ' networkState=' + f.networkState); }, 8000);
      T.f = f; T.id = id; T.state = -1; T.sound = sound; T.ehVideo = 1; T.gen = gen;
      f.src = id;
      f.style.cssText = 'position:absolute;border:0;z-index:0;background:#000;pointer-events:none;object-fit:cover;';
      (document.body || document.documentElement).appendChild(f);
      var pr = f.play(); if (pr && pr.catch) pr.catch(function (e) { says('play() recusado', e && e.name ? e.name : ''); if (T.f === f && T.gen === gen) T.state = -3; });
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
        ? base + '/v1/trailer/yt?id=' + id + '&mute=' + (sound ? 0 : 1)
        : 'https://www.youtube.com/embed/' + id + '?autoplay=1&mute=' + (sound ? 0 : 1) +
          '&controls=0&enablejsapi=1&rel=0&modestbranding=1&playsinline=1&iv_load_policy=3&fs=0&disablekb=1' + org;
      f.nvOrigin = viaProxy ? base.replace(/^(https:[/][/][^/]+).*$/, '$1') : '';
      f.setAttribute('allow', 'autoplay; encrypted-media');
      f.setAttribute('frameborder', '0');
      f.tabIndex = -1;
      f.style.cssText = 'position:absolute;border:0;z-index:0;background:#000;pointer-events:none;';
      f.nvGen = gen;
      T.f = f; T.id = id; T.state = -1; T.sound = sound; T.ehVideo = 0; T.gen = gen;
      T.ready = 0;
      (document.body || document.documentElement).appendChild(f);
      // NO onReady IN 10 s = the player is not going to talk (route down, error
      // before the API, network): becomes an error (-3) and the caller moves on
      // to the next source or closes, instead of leaving YouTube's error
      // screen.
      setTimeout(function () {
        if (T.f !== f || T.gen !== gen || T.ready || T.state === 1 || T.state === 3) return;
        var s = '[trailer-js] g' + gen + ' youtube sem onReady em 10 s';
        try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
        T.state = -3;
      }, 10000);
      if (!T.listener) {
        T.listener = 1;
        window.addEventListener('message', function (ev) {
          // Direct: the message comes from youtube.com. Through the service's page:
          // it comes from its origin (f.nvOrigin), relayed from the player
          // inside.
          if (T.ehVideo || !T.f || !T.f.contentWindow || ev.source !== T.f.contentWindow ||
              T.f.nvGen !== T.gen || typeof ev.data !== 'string' ||
              !(ev.origin.indexOf('youtube.com') >= 0 || (T.f.nvOrigin && ev.origin === T.f.nvOrigin))) return;
          var m; try { m = JSON.parse(ev.data); } catch (e) { return; }
          if (!m) return;
          if (m.event === 'onReady' && T.f) {
            T.ready = 1;
            T.f.contentWindow.postMessage(JSON.stringify({ event: 'listening', id: 1 }), '*');
          }
          // 2/5/100/101/150/152/153: the video does not play here. 153 is the AU7000's
          // (#136), without a valid Referer. -3 is the same error as the <video>:
          // the C closes and passes the turn, YouTube's error screen does not
          // stay.
          if (m.event === 'onError') {
            var s = '[trailer-js] g' + T.gen + ' youtube onError ' + m.info;
            try { console.log(s); if (window.__nvDiag) window.__nvDiag(s); } catch (e) {}
            T.state = -3;
            return;
          }
          if (T.state === -3) return;   // error is final for this element
          if (m.event === 'infoDelivery' && m.info && typeof m.info.playerState === 'number') T.state = m.info.playerState;
          if (m.event === 'onStateChange' && typeof m.info === 'number') T.state = m.info;
        });
      }
      // The IFrame API only talks after "listening"; we send on load.
      f.addEventListener('load', function () {
        if (T.f !== f || T.gen !== gen) return;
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
  if (T.sound !== sound) {
    T.sound = sound;
    if (T.ehVideo) T.f.muted = !sound;
    else if (T.f.contentWindow) { try { T.f.contentWindow.postMessage(JSON.stringify({ event: 'command', func: sound ? 'unMute' : 'mute', args: [] }), '*'); } catch (e) {} }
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
EM_JS(void, trailer_js_close, (), {
  var T = Module.nvTrailer;
  if (!T) return;
  if (T.f) { try { if (T.ehVideo) { T.f.pause(); T.f.removeAttribute('src'); T.f.load(); } } catch (e) {} if (T.f.parentNode) T.f.parentNode.removeChild(T.f); }
  T.f = null; T.id = ''; T.state = -1; T.gen = (T.gen || 0) + 1;
});
EM_JS(int, trailer_js_state, (), {
  var T = Module.nvTrailer;
  return (T && T.f) ? T.state : -2;
});
EM_JS(int, trailer_js_paused, (), {
  var T = Module.nvTrailer;
  if (!T || !T.f) return 0;
  return T.ehVideo ? (T.f.paused ? 1 : 0) : (T.state === 2 ? 1 : 0);
});
int trailer_supported(void) { return 1; }
#else
// LG (and Mac, where video_start returns 0 and none of this happens): the
// trailer is an MP4 on the TV's video plane. The volume can only be changed
// after the pipeline exists (mediaId), and the crop that removes the black bar
// only after the frame has a size — both stay pending and trailer_update
// applies them.
#include "video.h"
static int volumePending, cropPending, paused;
// The crop is REPEATED in the first seconds (see reapplyUntil): this TV's
// pipeline pins the plane at more than one point after the load (ACB bind,
// `playing`), and a crop requested too early can be swallowed by one of them.
static Uint32 reapplyUntil, reapplyEm, playingSince;
static int frameWholeSent;
// The volume is said AGAIN a few times after `playing` (0.4 s, 2 s, 5 s): the
// same reason as the crop, the pipeline settles in steps and a muted trailer
// was still heard (Roro, 06/12/2026, the expanded-poster trailer).
static int volumeReaffirmed;
// SOUND SWAP IN PROGRESS (gemea): from the reload until the twin plays again.
// Meanwhile trailer_playing stays 1, so no page takes the gap for a failure
// (no timeout, no rotation, the sound button stays), and trailer_image is 0,
// so the pages cover the empty video plane with their art instead of black.
static Uint32 swappingSince;
#define TRAILER_SWAP_MAX_MS 8000
// Sound swap in two steps (reloadTwin / reopenStep).
static char   reopensSource[1024];
static double reopensPos;
static Uint32 reopensEm;            // 0 = no load owed

// SOUND BY PLAYLIST, NOT BY VOLUME. Apple trailers on the LG come as two local
// playlists of the same variant (trailer_apple.c): "-mudo.m3u8" without the
// audio rendition and "-play.m3u8" with it. Muted plays the silent one, so
// nothing can leak, whatever the TV does with setVolume (Roro's C4 ignored it,
// 06/12/2026). Writes in `dst` the twin that matches `som` and returns 1 when
// it differs from `fonte`; IMDb MP4s have no twin and stay on the volume.
static int twin(const char *source2, int sound, char *dst, size_t n) {
  const char *of = sound ? "-mudo.m3u8" : "-play.m3u8";
  const char *to = sound ? "-play.m3u8" : "-mudo.m3u8";
  const char *p = source2 ? strstr(source2, of) : NULL;
  if (!p || strncmp(source2, "file://", 7)) return 0;
  snprintf(dst, n, "%.*s%s%s", (int)(p - source2), source2, to, p + strlen(of));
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
static void soundChanged(void);
#ifndef __EMSCRIPTEN__
static void reloadTwin(int sound);
static void reload(const char *source2);
#endif

int trailer_supported(void) {
#ifdef __APPLE__
  return 0;
#else
  // FAILURE DOES NOT LOCK, BUT HAS A CAP. The deploy kills the process and
  // relaunches it right after, and the LS2 hub can take a while to release the
  // previous name; only SUCCESS is definitive. The backoff and the cap live in
  // video_start_auto (ls_log.h): without a cap, records 1720-1774 called
  // LSRegister every 15 s for the whole session — 1327 PERMISSION refusals,
  // which does not change by itself. Play keeps trying (video_start, the
  // person's request).
  static int knows = 0;
  if (knows) return 1;
  if (video_start_auto()) knows = 1;
  return knows;
#endif
}
// The open source carries audio: a "-play" twin, or a source without a
// silent twin (IMDb MP4). Muting it is the stream's own volume (uMS
// setVolume, the call the webOS web engine makes for video.muted), so only
// this app goes quiet. 1.5.95 used the TV's master mute instead; Roro (08/12)
// did not want the whole TV muted, so the trailer never touches it now.
static int sourceWithAudio(void) { return sourceCurrent[0] && !strstr(sourceCurrent, "-mudo.m3u8"); }
static void tvMuteAssert(void) { video_mute_tv(0); }
static void nativeApply(void) {
  if (!is_open) return;
  tvMuteAssert();
  // The uMS setVolume works on this TV (proven the other way around: without it
  // the trailer played with sound).
  if (volumePending && video_active()) { video_volume(withSound ? 100 : 0); volumePending = 0; }
  if (playingSince && volumeReaffirmed < 3) {
    static const Uint32 em[3] = { 400, 2000, 5000 };
    if (SDL_GetTicks() - playingSince >= em[volumeReaffirmed]) {
      volumeReaffirmed++;
      video_volume(withSound ? 100 : 0);
    }
  }
  // THE CROP ONLY AFTER `playing` + a breather. It is the player's order, the
  // only one in which the crop demonstrably takes on this TV: there the saved
  // mode goes to the plane in the videoInfo as a WHOLE frame and the real zoom
  // is only requested by the person with the movie already playing. Requested
  // before playing, the crop was accepted (-> 1) and ignored (20/09/2026, a
  // midnight of attempts).
  if (cropPending && video_ready() && video_width() > 0 && video_height() > 0 &&
      !video_playing() && !frameWholeSent) {
    video_window_source(0, 0, video_width(), video_height(),
                       (int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h);
    frameWholeSent = 1;
  }
  if (cropPending && video_playing() && !playingSince) playingSince = SDL_GetTicks();
  if (cropPending && video_ready() && video_width() > 0 && video_height() > 0 &&
      playingSince && SDL_GetTicks() - playingSince >= 800) {
    int vw = video_width(), vh = video_height();
    float z = settings_trailer_zoom();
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
    // EVEN, as the player does (player.c, applyAspect): the scaler
    // works in 4:2:0 and an odd origin or size gives half a pixel of chroma at
    // the edge — and 803 of height was what came out of here.
    sw &= ~1; sh &= ~1;
    sx = ((vw - sw) / 2) & ~1; sy = ((vh - sh) / 2) & ~1;
    if (video_crop_source())
      video_window_source(sx, sy, sw, sh,
                         (int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h);
    cropPending = 0;
    if (!reapplyUntil) { reapplyUntil = SDL_GetTicks() + 6000; reapplyEm = SDL_GetTicks() + 1500; }
  }
  if (reapplyUntil && SDL_GetTicks() >= reapplyEm) {
    if (SDL_GetTicks() >= reapplyUntil) reapplyUntil = 0;
    else { reapplyEm = SDL_GetTicks() + 1500; video_crop_reapply(); }
  }
}
#endif

static int (*openGuard)(int);
void trailer_set_guard(int (*guard)(int wanted)) { openGuard = guard; }

void trailer_open(const char *source2, GfxRect r, int sound, int modeFull) {
  int new2;
  if (!trailer_supported() || !source2 || !source2[0]) return;
  if (openGuard && openGuard(sound || modeFull)) return;
  // SAMSUNG IS ALWAYS MUTED, also in full screen (owner, 22/09/2026: "trailer
  // fica mudo"). The lock is HERE, on the only path to the element, and not just
  // in whoever calls: a forgotten `som` 1 in a new caller would unmute the
  // YouTube embed (mute=0) and go back to promising sound where Apple has none.
  if (!trailer_source_with_sound(trailer_source_tizen())) sound = 0;
#ifndef __EMSCRIPTEN__
  // ONE STREAM, ALWAYS WITH ITS AUDIO (Roro, 08/12: "everything seamless"):
  // the "-play" playlist even when muted. Muted is the stream's own volume
  // (uMS setVolume 0 + audioOutput:false, nativeApply), so sound on/off and
  // poster <-> full screen never reload. The "-mudo" copy is still written by
  // trailer_apple.c but no longer chosen.
  { static char effective[1024];
    if (twin(source2, 1, effective, sizeof effective)) source2 = effective; }
  // THE SAME TRAILER IN ANOTHER PLACE OR WITH THE OTHER SOUND (the poster
  // growing to full screen with sound and back, the title page's background
  // trailer growing on the button): not a new trailer, and not a window move
  // on the live pipeline either. Unload, then load again at the same second
  // in the new place (recarregar). Moving a cropped trailer plane and then
  // unloading it crashed the app on CH+ (Roro, 1.5.80); the new rect only goes
  // to the NEW pipeline, which the ACB bind places there.
  if (is_open && sourceCurrent[0]) {
    char sibling[1024];
    int same = !strcmp(sourceCurrent, source2) ||
                (twin(sourceCurrent, sound, sibling, sizeof sibling) && !strcmp(sibling, source2));
    int moved = SDL_fabsf(r.x - rect.x) > 1.0f || SDL_fabsf(r.y - rect.y) > 1.0f ||
                SDL_fabsf(r.w - rect.w) > 1.0f || SDL_fabsf(r.h - rect.h) > 1.0f;
    // Same stream: no reload; the window moves once and the volume follows
    // (the normal path below). Only a different playlist of the same trailer
    // (an old "-mudo" one) still goes through the unload/reload.
    if (same && !strcmp(sourceCurrent, source2) && sound != withSound) {
      soundChanged();
      printf("[trailer] sound %s (same stream, no reload)\n", sound ? "on" : "off");
      fflush(stdout);
    }
    if (same && strcmp(sourceCurrent, source2) && (moved || sound != withSound)) {
      rect = r; full = modeFull;
      if (sound != withSound) {
        withSound = sound; volumePending = 1;
        printf("[trailer] sound %s\n", sound ? "on" : "off"); fflush(stdout);
      }
      reload(source2);
      return;
    }
  }
#endif
  new2 = strcmp(sourceCurrent, source2) != 0;
#ifdef __EMSCRIPTEN__
  // THE SESSION STATE at each attempt (owner: "played a trailer and then none
  // plays anymore"). If something stayed stuck here — an old element still open,
  // an old failure, a JS state that does not go back to -2 — this line shows it
  // in the next Samsung's log, without needing a TV on the desk.
  if (new2) {
    printf("[trailer] attempt: open=%d full=%d failed=%d state=%d previous=%.40s\n",
           is_open, full, failedLast, trailer_js_state(), sourceCurrent[0] ? sourceCurrent : "-");
    fflush(stdout);
  }
#endif
  if (new2) failedLast = 0;
#ifdef __EMSCRIPTEN__
  if (!trailer_js_open(source2, r.x, r.y, r.w, r.h, sound, settings_trailer_zoom(), NV_REC_URL)) return;
#else
  if (new2) {
    if (!video_play(source2)) return;
    snprintf(sourceCurrent, sizeof sourceCurrent, "%s", source2);
    withSound = sound; is_open = 1;
    tvMuteAssert();
    volumePending = 1; cropPending = 1; paused = 0; reapplyUntil = 0;
    playingSince = 0; frameWholeSent = 0; volumeReaffirmed = 0; swappingSince = 0;
  } else if (withSound != sound) volumePending = 1;
  // A PLAYING trailer that moves (CH+ to full screen, Back to the poster)
  // gets ONE window call: the cropped one nativeApply sends next frame.
  // A plain window first and the crop right after was two plane changes in
  // one frame on the live pipeline.
  if (new2 || !video_playing()) video_window((int)r.x, (int)r.y, (int)r.w, (int)r.h);
  // Nothing to say again when it stays where it is.
  if (!new2 && (SDL_fabsf(r.x - rect.x) > 1.0f || SDL_fabsf(r.y - rect.y) > 1.0f ||
                SDL_fabsf(r.w - rect.w) > 1.0f || SDL_fabsf(r.h - rect.h) > 1.0f)) cropPending = 1;
  // Paused in full screen and sent back to the page: it plays again there.
  if (!new2 && paused && !modeFull) { paused = 0; video_pause(0); }
#endif
  if (new2) {
    snprintf(sourceCurrent, sizeof sourceCurrent, "%s", source2);
    isOpenEm = SDL_GetTicks();
    printf("[trailer] %.60s %s%s\n", source2, modeFull ? "fullscreen" : "in the background", sound ? " with sound" : " muted");
    fflush(stdout);
  }
  rect = r; is_open = 1; full = modeFull; withSound = sound;
#ifndef __EMSCRIPTEN__
  nativeApply();
#endif
}

void trailer_rect(GfxRect r) {
  if (!is_open) return;
  rect = r;
#ifdef __EMSCRIPTEN__
  trailer_js_open(sourceCurrent, r.x, r.y, r.w, r.h, withSound, settings_trailer_zoom(), NV_REC_URL);
#else
  video_window((int)r.x, (int)r.y, (int)r.w, (int)r.h);
  cropPending = 1;
  nativeApply();
#endif
}

void trailer_close(void) {
  if (!is_open) return;
#ifdef __EMSCRIPTEN__
  trailer_js_close();
#else
  video_stop();
  video_mute_tv(0);
#endif
  is_open = 0; full = 0; sourceCurrent[0] = 0;
#ifndef __EMSCRIPTEN__
  reopensEm = 0;
#endif
}

int trailer_is_open(void)  { return is_open; }
int trailer_sound(void)     { return is_open && withSound; }
int trailer_sound_available(void) { return is_open && trailer_source_with_sound(trailer_source_tizen()); }
void trailer_set_sound(int sound) {
  if (!is_open || !trailer_source_with_sound(trailer_source_tizen())) return;
  sound = sound != 0;
  if (sound == withSound) return;
  withSound = sound;
  soundChanged();
  printf("[trailer] sound %s\n", sound ? "on" : "off");
  fflush(stdout);
#ifndef __EMSCRIPTEN__
  // SEAMLESS (Roro, 08/12: "it should continue rolling"): the stream already
  // has its audio, so sound off/on is the stream's volume; the video never
  // stops. Only the silent twin needs the swap to get audio, once.
  if (!sourceWithAudio()) reloadTwin(sound);
  else { printf("[trailer] sound: stream volume %d, no reload\n", sound ? 100 : 0); fflush(stdout); }
  volumePending = 1;
  nativeApply();
#endif
}
#ifndef __EMSCRIPTEN__
// THE SOUND SWAP: unload, wait, load the twin playlist ("-play" with the
// audio rendition, "-mudo" without) at the same second. video_play_em holds
// "play" until the pipeline has sought, so the twin never shows its first
// frames. The new rect (a poster growing to full screen) only goes to the NEW
// pipeline.
//
// NEVER unload and load back to back, and never load while the TV is still
// binding the previous load to its plane: CH+ crashed the TV in 1.5.80-1.5.90
// on swaps done in one frame, while the poster-to-poster path (unload, then a
// load at least ~0.3 s later) never did. So the swap follows that same proven
// order: unload now, load TRAILER_REOPENS_MS later, once video_bind_active() is 0.
// Meanwhile trailer_swapping() is 1, so the pages cover the plane with art.
#define TRAILER_REOPENS_MS 500u
static void reload(const char *other) {
  char new2[1024];
  double pos = reopensEm ? reopensPos : video_pos();
  snprintf(new2, sizeof new2, "%s", other);   // `outra` may be sourceCurrent itself
  if (!reopensEm) video_stop();
  snprintf(reopensSource, sizeof reopensSource, "%s", new2);
  snprintf(sourceCurrent, sizeof sourceCurrent, "%s", new2);
  reopensPos = pos;
  reopensEm = SDL_GetTicks() + TRAILER_REOPENS_MS; if (!reopensEm) reopensEm = 1;
  cropPending = 1; paused = 0; reapplyUntil = 0;
  playingSince = 0; frameWholeSent = 0; volumeReaffirmed = 0;
  swappingSince = SDL_GetTicks(); if (!swappingSince) swappingSince = 1;
  printf("[trailer] swap: unloaded in %.1f s, reloads in %u ms\n", pos, TRAILER_REOPENS_MS);
  fflush(stdout);
}
static void reloadTwin(int sound) {
  char other[1024];
  if (twin(sourceCurrent, sound, other, sizeof other)) reload(other);
}
static void reopenStep(void) {
  if (!reopensEm || (Sint32)(SDL_GetTicks() - reopensEm) < 0) return;
  if (video_bind_active()) return;
  reopensEm = 0;
  swappingSince = SDL_GetTicks(); if (!swappingSince) swappingSince = 1;
  video_window((int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h);
  printf("[trailer] swap: loads %.60s in %.1f s\n", reopensSource, reopensPos);
  fflush(stdout);
  if (!video_play_em(reopensSource, reopensPos)) { failedLast = 1; trailer_close(); return; }
  tvMuteAssert();
}
#endif
int trailer_key_sound(const SDL_Event *e) {
  SDL_Keycode k;
  int sc;
  if (e->type != SDL_KEYDOWN || !trailer_sound_available()) return 0;
  k = e->key.keysym.sym; sc = e->key.keysym.scancode;
  if (sc == NV_SCANCODE_CH_UP || k == SDLK_PAGEUP)     { trailer_set_sound(1); return 1; }
  if (sc == NV_SCANCODE_CH_DOWN || k == SDLK_PAGEDOWN) { trailer_set_sound(0); return 1; }
  if (sc == NV_SCANCODE_GREEN || k == SDLK_m) {
    if (!e->key.repeat) trailer_set_sound(!trailer_sound());
    return 1;
  }
  return 0;
}
int trailer_full(void)   { return is_open && full; }
int trailer_swapping(void) {
#ifdef __EMSCRIPTEN__
  return 0;
#else
  if (!swappingSince) return 0;
  if (!is_open || video_failed() || SDL_GetTicks() - swappingSince > TRAILER_SWAP_MAX_MS ||
      (video_ready() && video_playing())) swappingSince = 0;
  return swappingSince != 0;
#endif
}
int trailer_playing(void) {
#ifdef __EMSCRIPTEN__
  // 1 = PLAYING, 3 = BUFFERING (there is already an image), in the IFrame API.
  int e = is_open ? trailer_js_state() : -2;
  return e == 1 || e == 3;
#else
  if (trailer_swapping()) return 1;
  return is_open && video_ready() && !video_failed() && !video_finished();
#endif
}
int trailer_image(void) { return trailer_playing() && !trailer_swapping(); }
// The playing picture already has its cropped window (nativeApply). Until
// then the plane shows the whole frame squeezed into the rect.
int trailer_cropped(void) { return is_open && !cropPending; }
const char *trailer_source(void) { return is_open ? sourceCurrent : ""; }

// SOUND CUE (Roro, 09/12: "some small UI volume icon pop up and fade in and
// out as I mute/unmute"): a small dark glass disc with the Lucide speaker,
// top-right of wherever the trailer plays, for ~1.2 s after each toggle.
static Uint32 soundChangedEm;
#define CUE_ENTERS_MS 160u
#define CUE_STAYS_MS  750u
#define CUE_LEAVES_MS   380u
static void soundChanged(void) { soundChangedEm = SDL_GetTicks(); if (!soundChangedEm) soundChangedEm = 1; }
void trailer_draw_sound(Uint32 now) {
  Uint32 d;
  float a, esc, size, m, cx, cy;
  GfxRect disk, ic;
  if (!soundChangedEm || !is_open) return;
  d = now - soundChangedEm;
  if (d >= CUE_ENTERS_MS + CUE_STAYS_MS + CUE_LEAVES_MS) { soundChangedEm = 0; return; }
  if (d < CUE_ENTERS_MS) { float p = (float)d / CUE_ENTERS_MS; a = anim_smooth(p); esc = 0.82f + 0.18f * anim_smooth(p); }
  else if (d < CUE_ENTERS_MS + CUE_STAYS_MS) { a = 1.0f; esc = 1.0f; }
  else { float p = (float)(d - CUE_ENTERS_MS - CUE_STAYS_MS) / CUE_LEAVES_MS; a = 1.0f - anim_smooth(p); esc = 1.0f - 0.06f * p; }
  // Smaller on a poster, a touch bigger over a full-screen picture.
  size = (rect.w >= NV_SCREEN_W * 0.9f ? 76.0f : 56.0f) * esc;
  m = rect.w >= NV_SCREEN_W * 0.9f ? 56.0f : 16.0f;
  cx = rect.x + rect.w - m - 38.0f * (rect.w >= NV_SCREEN_W * 0.9f ? 1.0f : 0.737f);
  cy = rect.y + m + 38.0f * (rect.w >= NV_SCREEN_W * 0.9f ? 1.0f : 0.737f);
  disk = (GfxRect){ cx - size * 0.5f, cy - size * 0.5f, size, size };
  gfx_color(disk, NV_RADIUS_PILL, 0.06f, 0.06f, 0.07f, 0.62f * a);
  ic = (GfxRect){ cx - size * 0.23f, cy - size * 0.23f, size * 0.46f, size * 0.46f };
  gfx_icon(ic, withSound ? "plr_volume-2" : "plr_volume-x", 1.0f, 1.0f, 1.0f, 0.96f * a);
}

// Full-screen trailer: the sound state and the arrows, bottom left, so the
// person knows UP/DOWN toggle the sound.
void trailer_draw_help(float a) {
  TxtLine l;
  GfxRect r;
  if (!is_open || !full || a <= 0.01f || !trailer_sound_available()) return;
  l = txt_line(TXT_CAPTION2, trailer_sound()
                ? i18n("Sound on · ↓ mutes · Back closes")
                : i18n("Muted · ↑ turns sound on · Back closes"), 245, 245, 245, 255);
  r = (GfxRect){ 96, NV_SCREEN_H - 96 - l.h - 28, l.w + 56, l.h + 28 };
  gfx_color(r, NV_RADIUS_PILL, 0.08f, 0.08f, 0.09f, 0.72f * a);
  txt_draw_alpha(l, r.x + 28, r.y + 14, a);
}
GfxRect trailer_rect_box(void) { return rect; }
int trailer_state(void) {
#ifdef __EMSCRIPTEN__
  return is_open ? trailer_js_state() : -2;
#else
  return -9;
#endif
}

int trailer_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || !full || e->type != SDL_KEYDOWN) return 0;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { trailer_close(); return 1; }
  // UP / DOWN: sound on and off. Every trailer starts muted (Roro, 05/12/2026);
  // the full-screen page shows which arrow does what.
  if (trailer_key_sound(e)) return 1;
  if (k == SDLK_UP)   { trailer_set_sound(1); return 1; }
  if (k == SDLK_DOWN) { trailer_set_sound(0); return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
#ifdef __EMSCRIPTEN__
    trailer_js_cmd(trailer_js_paused() ? "playVideo" : "pauseVideo");
#else
    paused = !paused;
    video_pause(paused);
#endif
    return 1;
  }
  return 1;   // in full screen the rest of the keyboard does not go to the page behind
}

void trailer_update(Uint32 now) {
  (void)now;
#ifdef __EMSCRIPTEN__
  // STATE TRANSITION as the C sees it (-1 created, 1 playing, 3 buffering,
  // 0 end, -3 error, -2 no element), with the time since opening. With the
  // element's `[trailer-js]` next to it, the log says whether the video failed,
  // whether it stayed without `playing`, or whether the screen was what closed
  // it. Only on the edge: 1 line per change, not per frame.
  { static int watched = -2;
    int e = is_open ? trailer_js_state() : -2;
    if (e != watched) {
      // `agora` comes from the start of the frame and isOpenEm from SDL_GetTicks in
      // the middle of it: in the opening frame the difference is negative, it
      // becomes 0.
      Sint32 ms = isOpenEm ? (Sint32)(now - isOpenEm) : 0;
      printf("[trailer] state %d -> %d +%dms\n", watched, e, ms > 0 ? (int)ms : 0);
      fflush(stdout);
      watched = e;
    } }
  // Ended (0 = ENDED) or failed (-3, only the <video>): closes and the art comes
  // back.
  if (is_open && trailer_js_state() == -3) {
    failedLast = 1;
    trailer_close();
  } else if (is_open && trailer_js_state() == 0) trailer_close();
#else
  if (!is_open) return;
  reopenStep();
  video_pump();
  nativeApply();
  // Ended or the source failed: closes and the page goes back to the art.
  // A 4K/HEVC/HDR Apple variant this TV can't play: the same trailer again
  // on H.264, in place (trailer_apple_premium_failed rewrote the playlist).
  if (!reopensEm && video_failed() && sourceCurrent[0] && !video_finished() &&
      trailer_apple_premium_failed(sourceCurrent)) {
    printf("[trailer] premium variant failed: reloading in H.264\n");
    fflush(stdout);
    reload(sourceCurrent);
    return;
  }
  if (premiumWatched != isOpenEm && video_playing() && video_pos() > 0.5) {
    premiumWatched = isOpenEm;
    trailer_apple_premium_played(sourceCurrent);
  }
  if (!reopensEm && (video_finished() || video_failed())) {
    if (video_failed()) trailer_apple_h264_failed(sourceCurrent);
    failedLast = video_failed() ? 1 : 0;
    trailer_close();
  }
#endif
}

int trailer_failed(void) { return failedLast; }
