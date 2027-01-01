// Video playback on the Samsung Tizen target, via the firmware's AVPlay API.
//
// WHY A SEPARATE FILE AND NO LONGER AN #else INSIDE video.c. video.c
// has 1600 lines of LS2, dlopen and libAcbAPI — none of that exists in the Samsung
// TV's browser, and the worst part is that ALL OF THAT COMPILES under emcc: Emscripten's dlfcn.h
// brings dlopen/dlsym stubs that return NULL without error. The Tizen
// target fell into that branch by mistake, linked, came up, and simply had no
// video — without a log line saying why. Now all of video.c is
// inside #ifndef __EMSCRIPTEN__ and the Tizen target's body is this file, in the
// same pattern src/net.c already uses for the same problem (there libcurl via
// dlopen became XHR).
//
// THE COMPOSITION MODEL IS THE SAME AS webOS AND DOES NOT CHANGE. The video plays on a HARDWARE
// PLANE behind the page (the <object type="application/avplayer"> of
// tools/tizen-shell.html, z-index 0); the GL canvas sits on top (z-index 1) with a
// transparent background, and gfx_hole() writes alpha 0 in the video's area to open
// the hole through which the plane shows. An inherited consequence: glReadPixels will NEVER
// photograph the video, here as on the LG.
//
// -----------------------------------------------------------------------------
// THREAD: how this file guarantees AVPlay is only touched on the main thread
// -----------------------------------------------------------------------------
// The video_* functions are called from the frame loop AND from worker threads (the
// subtitle path, for example). `webapis.avplay` is a page DOM object:
// it does NOT exist in the scope of a Web Worker. An EM_JS called from a
// worker runs in the WORKER'S JS, where `webapis` is undefined — the exception dies
// inside the worker and the only symptom is the video never starting, silently.
//
// The solution here is a SINGLE GATE: there is exactly ONE point of contact with
// JS (the function nv_av below), and everyone goes through avCall(), which checks
// emscripten_is_main_browser_thread() and, when not on the main thread,
// hands the request over via emscripten_sync_run_in_main_runtime_thread(). The request
// travels as a POINTER to a struct on the caller's stack — with -pthread the
// memory is shared, and the call is SYNCHRONOUS, so the stack is still
// alive when the main thread reads. A single signature (EM_FUNC_SIG_II, "int
// f(int)") serves the ~15 operations, instead of one per function.
//
// The main thread drains this queue when it yields the frame (nv_yield_frame in
// main.c, which awaits requestAnimationFrame): as long as there is a frame, there is
// draining. A worker thread that asks for something during an expensive frame waits at
// most that frame.
//
// WHY NOT MAIN_THREAD_EM_ASM, which would do the same: its body is the
// argument of a variadic macro and the C preprocessor BREAKS AT THE FIRST top-level
// comma of the JS — object literal, `var a = 1, b = 2`, argument list. With a
// JS block of this size that is a matter of time. EM_JS is variadic in the BODY
// precisely to accept commas, and that is why all the JS
// lives in EM_JS and only the thread detour is done in C.
//
// WHY NOT EM_ASYNC_JS, even with -sASYNCIFY on: awaiting a promise
// solves nothing here. AVPlay's prepareAsync doesn't return a promise, it delivers two
// callbacks; and ASYNCIFY would suspend the CALLING thread, which may be a worker —
// exactly the place where AVPlay doesn't exist. What is needed is to change thread,
// not to wait.
//
// -----------------------------------------------------------------------------
// WHAT HAS NO EQUIVALENT IN AVPlay (degrades honestly, doesn't invent)
// -----------------------------------------------------------------------------
//   * hdrType and Dolby Atmos: on webOS they come from uMS's videoInfo/sourceInfo. AVPlay
//     exposes neither one nor the other. video_hdr() returns "unknown" and
//     video_has_atmos()/video_has_dolby_vision() return 0 — with that
//     player.c simply DOESN'T DRAW any badge (see player.c:1480), which is
//     the right result: an absent badge is honest, an invented badge lies to the
//     owner precisely at the point where he trusts it to know whether he got the good
//     version of the file.
//   * SOURCE crop (video_window_source): DONE with setVideoRoi. This note
//     said the opposite until 09/17, when listing webapis.avplay on the TV showed
//     the 46 methods it really has — setVideoRoi among them. What
//     was missing was reading the object instead of the documentation.
//   * external subtitle by URL: see video_subtitle_external.
//   * end of the buffer (video_buffer_end): AVPlay only reports the PERCENTAGE of
//     buffering (onbufferingprogress), never an instant. Returns 0, which
//     video.h already defines as "unknown".
//
// NOTHING HERE WAS EXECUTED ON A SAMSUNG TV — there isn't one on this bench, and
// `webapis.avplay` doesn't exist in desktop Chrome. What is verified is:
// it compiles and links; with AVPlay absent all the functions fail without taking down the
// app; and, against a double of `webapis.avplay` that records calls, the
// opening sequence goes out open -> setListener -> setDisplayMethod ->
// prepareAsync -> setDisplayRect -> play with the right arguments.
#ifdef __EMSCRIPTEN__

#include "video.h"
#include "langs.h"
#include "lang.h"
#include "milestone.h"
#include "mkv.h"
#include <SDL2/SDL.h>
#include <emscripten.h>
#include <emscripten/threading.h>
#include <emscripten/proxying.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// ============================================================================
// THE SINGLE GATE TO JS
// ============================================================================
//
// A single function, with a text command. The command is TEXT and not a numeric enum
// on purpose: it is what shows up in the test double's log, and a number there would force
// consulting this table to read the sequence of calls —
// which is precisely the only test that can be done without the TV.
//
// `dst`/`dstSize` are the output buffer when the operation returns data. Two
// rules that already cost time at other points of this port:
//   * the buffer comes from C's malloc/stack and the write happens LATER, so the
//     view (HEAPF64/HEAPU8) has to be indexed at the time of use — never kept
//     between calls. Here that is automatic because each operation reindexes.
//   * "estado" returns ONLY DOUBLES, eight of them, and not a mixed struct. An
//     int field in the middle would force getting offset and alignment right in two
//     languages; a vector of a single type can't go out of phase.
EM_JS(double, nv_av, (const char *cmd, const char *txt,
                      double a, double b, double c, double d,
                      char *dst, int dstSize), {
  var op = UTF8ToString(cmd);
  var s  = txt ? UTF8ToString(txt) : "";

  // Session state, in the PAGE scope. It can't live in a module var:
  // this same JS code is also emitted in the workers' bundle, and each worker
  // would have its own copy. Hanging it on the global object makes clear that the only copy
  // that counts is the main thread's — which is the only one that gets here.
  // window, and not globalThis: globalThis is Chrome 71 and the 2020 TV (Tizen 5.5) is
  // M69. The polyfill in tools/tizen-globalthis.js would already cover it, but this code
  // doesn't need to depend on the order in which tizen.sh assembles the file.
  var G = (typeof window !== "undefined") ? window : self;
  if (!G.__nvav) {
    G.__nvav = {
      pl: null,          // referencia ao webapis.avplay
      is_open: 0,         // open() foi aceito
      is_playing: 0,
      ready: 0,         // prepareAsync terminou
      posMs: 0,
      error: "",
      end_pos: 0,
      bufPct: 0,
      larg: 0, alt: 0,
      tracks: null,     // cache of getTotalTrackInfo(), see the note in "prepareAsync"
      gen: 0,        // monotonic identity of the session that installed callbacks
      subTxt: "",        // ultimo texto do onsubtitlechange (issue #122)
      subUntil: 0,         // posMs at which it takes effect; 0 = until the next event
      subN: 0,           // events received this session (diagnostics)
      rect: [0, 0, 1920, 1080]
    };
  }
  var S = G.__nvav;

  // AVPlay only exists inside the .wgt on the TV. In desktop Chrome it doesn't exist, and
  // that is NOT A DEFECT: it is the degraded mode the app has to withstand standing up.
  function pl() {
    if (S.pl) return S.pl;
    try {
      if (typeof webapis !== "undefined" && webapis && webapis.avplay) {
        S.pl = webapis.avplay;
        return S.pl;
      }
    } catch (e) {}
    return null;
  }

  // IDENTITY, ON PURPOSE: the app's coordinate space IS ALREADY what
  // setDisplayRect wants.
  //
  // Samsung documents that "the TV screen resolution is always treated as
  // 1920x1080 px, regardless of the application resolution", and tells you to convert
  // from the application's viewport TO that space. Our drawing buffer is
  // fixed 1920x1080 (the canvas's width/height attributes) and video.h delivers a
  // rectangle at that same scale — so the requested conversion is the identity.
  //
  // THIS FUNCTION ONCE DID THE CALCULATION BACKWARDS: it scaled from 1920 TO the size of the
  // canvas on screen, using getBoundingClientRect. It was invisible while the TV's
  // CSS viewport was exactly 1920 (ratio 1), and would put the video at 2/3
  // of the size in the top-left corner on a TV whose CSS viewport was 1280.
  // The scale existed for the DESKTOP, where CSS shrinks the canvas — but on the desktop
  // THERE IS NO webapis.avplay, so neither of the calls here ever runs
  // there. It was test convenience contaminating the only path that matters.
  function toScreen(x, y, w, h) {
    return [Math.round(x), Math.round(y), Math.round(w), Math.round(h)];
  }

  function listen(p, gen) {
    // The four events that video.h needs to mirror. On webOS they arrive
    // via the LS2 subscription and fall into toEvent; here they arrive by callback and fall into
    // this same object S, which the "estado" below hands to C once per
    // frame. C is never called FROM INSIDE the callback: re-entering C from
    // JS at any moment is how the app hangs without a message.
    try {
      p.setListener({
        onbufferingprogress: function (pct) {
          if (S.gen !== gen) return;
          S.bufPct = pct | 0;
        },
        onbufferingcomplete: function () {
          if (S.gen !== gen) return;
          S.bufPct = 100;
        },
        onstreamcompleted:   function () {
          if (S.gen !== gen) return;
          S.is_playing = 0; S.end_pos = 1;
        },
        oncurrentplaytime:   function (ms) {
          if (S.gen !== gen) return;
          S.posMs = +ms || 0;
        },
        onerror:             function (e) {
          if (S.gen !== gen) return;
          S.error = "" + e; S.is_playing = 0;
        },
        onevent:             function () {},
        // THE EMBEDDED SUBTITLE BELONGS TO THE APP (issue #122). AVPlay hands over
        // the text here and does NOT draw it: Samsung's official sample
        // (SamsungDForum/PlayerAVPlaySubtitle, main.js) does
        // innerHTML = text in this callback. Up to 1.4.2 this was empty and the
        // chosen track never showed up. `duration` in ms from now on;
        // empty text clears.
        onsubtitlechange:    function (duration, text) {
          if (S.gen !== gen) return;
          var d = parseInt(duration, 10) || 0;
          S.subTxt = text ? "" + text : "";
          S.subUntil = S.subTxt && d > 0 ? S.posMs + d : 0;
          S.subN = (S.subN | 0) + 1;
        },
        ondrmevent:          function () {}
      });
    } catch (e) {}
  }

  // MARKS EVERY SYNCHRONOUS AVPLAY CALL THAT SITS INSIDE THE prepareAsync
  // CALLBACK. Log D1 1106 showed a 6.4 s longtask before "avplay prepared", but
  // without this separation there is no way to tell whether the time came
  // from the firmware in prepareAsync, from setDisplayRect/play or from reading
  // metadata. The shell already exposes __nvDiag; in Chrome/contract it may
  // not exist, so the meter must be inert outside the diagnostic build.
  function avNow() {
    try {
      if (typeof performance !== "undefined" && performance && performance.now)
        return performance.now();
    } catch (e) {}
    return Date.now();
  }
  function avMeasure(name_str, before) {
    var dt = avNow() - before;
    try {
      if (window.__nvDiag)
        window.__nvDiag("[video] " + name_str + " " + (dt | 0) + " ms", 0);
    } catch (e) {}
  }

  if (op === "disp") return pl() ? 1 : 0;

  if (op === "abrir") {
    var p = pl();
    if (!p) return 0;
    var gen = ++S.gen;
    // Close before opening. Without this the session's second title finds the
    // player in the PLAYING state and open() is refused — the same shape as the
    // "open -> leave -> open" bug the LG path already had.
    try { if (S.is_open) { p.stop(); p.close(); } } catch (e) {}
    S.is_open = 0; S.is_playing = 0; S.ready = 0; S.posMs = 0;
    S.error = ""; S.end_pos = 0; S.bufPct = 0; S.larg = 0; S.alt = 0;
    S.tracks = null;   // new title: the previous title's track list no longer applies
    S.subTxt = ""; S.subUntil = 0; S.subN = 0;
    try { p.open(s); } catch (e) { S.error = "open: " + e; return 0; }
    S.is_open = 1;
    listen(p, gen);
    // PLAYER_DISPLAY_MODE_FULL_SCREEN fills the requested rectangle, with no
    // letterbox of its own. That is right here: player.c ALREADY computed the
    // destination from the frame's aspect ratio (see player.c:594), and letting
    // AVPlay fit again inside it would apply the same black bar twice.
    try { p.setDisplayMethod("PLAYER_DISPLAY_MODE_FULL_SCREEN"); } catch (e) {}
    // Two different timings: `retorno` measures whether the JS call blocked before
    // returning; `ate-callback` includes the normal network/demuxer wait until
    // the firmware signals it is done. Without both, a late callback looks
    // automatically like a block of our thread.
    var tPrepare = avNow();
    try {
      p.prepareAsync(function () {
        if (S.gen !== gen) return;
        avMeasure("prepareAsync.ate-callback", tPrepare);
        S.ready = 0;
        // Reapplies the rectangle after prepare. The API also allows IDLE;
        // the test double does not prove that an earlier call would be lost on the TV.
        // Order of this callback:
        // open -> setListener -> setDisplayMethod -> prepareAsync ->
        // setDisplayRect -> play -> getTotalTrackInfo.
        var r = toScreen(S.rect[0], S.rect[1], S.rect[2], S.rect[3]);
        var tRect = avNow();
        try { p.setDisplayRect(r[0], r[1], r[2], r[3]); }
        catch (e) {}
        finally { avMeasure("prepare.setDisplayRect", tRect); }
        // READY allows getTotalTrackInfo only with a SYNCHRONOUS prepare.
        // Here we use prepareAsync: enter PLAYING before reading metadata.
        var tPlay = avNow();
        try { p.play(); S.is_playing = 1; S.ready = 1; }
        catch (e) {
          S.ready = 0; S.is_playing = 0; S.is_open = 0;
          S.tracks = null; S.error = "play: " + e;
          ++S.gen;
          try { p.stop(); } catch (e2) {}
          try { p.close(); } catch (e3) {}
          return;
        }
        finally { avMeasure("prepare.play", tPlay); }
        // Dimensions used by the player's zoom modes.
        //
        // THE LIST STAYS CACHED (S.trilhas), not just the dimensions: getTotalTrackInfo
        // is a synchronous firmware call, and until 21/09/2026 this same prepare
        // asked for that list TWICE — here, only to find the VIDEO track, and
        // again via the "faixas" op (readTracks in video_tizen.c), only for AUDIO/TEXT,
        // a few frames later. Log 1106 (D1, Tizen 6) measures
        // raf-max=7508 right on top of the "avplay prepared" mark, which is exactly
        // this window: prepareAsync -> play -> getTotalTrackInfo (here) followed,
        // on the next frame, by another getTotalTrackInfo (faixas) and getCurrentStreamInfo
        // (infofluxo). There is no proof that THIS call alone costs seconds —
        // without a Samsung TV on the bench the firmware cannot be measured — but calling it
        // twice costs double what once would, and the second one need not
        // exist: the "faixas" op below now reads S.trilhas instead of asking again.
        var tTracks = avNow();
        try {
          var tr = p.getTotalTrackInfo();
          if (!tr) tr = [];
          S.tracks = tr;
          // Diagnostic of shape/count only: does not log extra_info,
          // names or any value that could carry a URL. This is the raw read
          // done after play; the `faixas` operation below may reuse the
          // same vector without turning an empty cache into a silent "no subtitle".
          if (window.__nvDiag) {
            var kindsRaw = [];
            for (var ti = 0; ti < (tr || []).length; ti++)
              kindsRaw.push(("" + (tr[ti] && tr[ti].type || "?")).toUpperCase());
            window.__nvDiag("[video] getTotalTrackInfo raw n=" +
                            ((tr || []).length | 0) + " types=" + kindsRaw.join(","), 0);
          }
          for (var i = 0; i < tr.length; i++) {
            if (("" + tr[i].type).toUpperCase() !== "VIDEO") continue;
            var x = tr[i].extra_info;
            if (typeof x === "string") { try { x = JSON.parse(x); } catch (e2) { x = {}; } }
            S.larg = parseInt(x.Width || x.width || 0, 10) || 0;
            S.alt  = parseInt(x.Height || x.height || 0, 10) || 0;
          }
        } catch (e) {}
        finally { avMeasure("prepare.getTotalTrackInfo", tTracks); }
      }, function (e) {
        if (S.gen !== gen) return;
        S.error = "prepare: " + e;
      });
    } catch (e) { S.error = "prepareAsync: " + e; return 0; }
    finally { avMeasure("prepareAsync.retorno", tPrepare); }
    return 1;
  }

  if (op === "parar") {
    var p2 = pl();
    ++S.gen;
    S.is_playing = 0; S.ready = 0; S.end_pos = 0; S.posMs = 0;
    S.tracks = null; S.subTxt = ""; S.subUntil = 0;
    if (!p2 || !S.is_open) { S.is_open = 0; return 0; }
    S.is_open = 0;
    try { p2.stop(); } catch (e) {}
    try { p2.close(); } catch (e) {}
    return 1;
  }

  if (op === "pausar") {
    var p3 = pl();
    if (!p3 || !S.is_open) return 0;
    try {
      if (a) { p3.pause(); S.is_playing = 0; }
      else   { p3.play();  S.is_playing = 1; }
    } catch (e) { return 0; }
    return 1;
  }

  if (op === "buscar") {
    var p4 = pl();
    if (!p4 || !S.is_open) return 0;
    // seekTo wants MILLISECONDS. Both callbacks are mandatory on several
    // firmwares: omitting them throws TypeError and the seek does not happen.
    // MEASURED IN THE LOGS OF 20/09/2026 (muresis, Tizen 6.0; 5ac57481): each
    // seek leaves the main thread stalled for 1 to 8.5 s INSIDE video_pump
    // ([quadro] upd=8280 right after "[t] seek para 820s"). This clock
    // tells whether seekTo itself blocks (the documentation calls it
    // asynchronous, the callbacks exist, but the firmware may wait for the demuxer
    // right here) or something else in the same frame. Only after that is it worth
    // trying pause/seek/play or another strategy.
    S.subTxt = ""; S.subUntil = 0;   // the speech from before the jump does not apply at the destination
    var t0 = performance.now();
    try { p4.seekTo(a | 0, function () {}, function () {}); } catch (e) { return 0; }
    var dt = performance.now() - t0;
    if (dt > 50 && window.__nvDiag) window.__nvDiag("[video] seekTo blocked " + (dt | 0) + " ms", 0);
    return 1;
  }

  // SOURCE-CROP GROUND TRUTH: setVideoRoi.
  //
  // This file claimed in three places that AVPlay "does not crop the SOURCE" and
  // that there was only setDisplayRect. Wrong. Listing webapis.avplay on the
  // QN85Q70AAGXZD itself on 17/09 shows 46 methods, and among them setVideoRoi — the
  // Samsung equivalent of the sourceInput/displayOutput pair of LG's tv.display.
  //
  // The claim came from reading the documentation, not the object. The device was
  // one Object.keys away the whole time.
  //
  // Returns 1 only when the call went through: the caller needs to know, because the
  // alternative (growing the destination beyond the screen) does not work here.
  if (op === "roi") {
    var p8 = pl();
    if (!p8 || !S.is_open) return 0;
    try { p8.setVideoRoi(a, b, c, d); } catch (e) {
      if (!S.warnedRoi) { S.warnedRoi = 1;
        try { console.log("[video] setVideoRoi recusou: " + e); } catch (e2) {} }
      return 0;
    }
    return 1;
  }

  if (op === "rect") {
    S.rect = [a, b, c, d];
    var p5 = pl();
    if (!p5 || !S.is_open) return 0;
    var r5 = toScreen(a, b, c, d);
    try { p5.setDisplayRect(r5[0], r5[1], r5[2], r5[3]); } catch (e) { return 0; }
    return 1;
  }

  if (op === "estado") {
    // EIGHT DOUBLES, in this order, and the same in C (see EST_*). A single type: no
    // offset to get right, no alignment to assume.
    // dstSize comes in BYTES, as in "faixas": one contract for the buffer.
    if (!dst || dstSize < 64) return 0;
    var p6 = pl();
    var dur = 0;
    if (p6 && S.is_open && S.ready) {
      try { dur = (+p6.getDuration() || 0) / 1000.0; } catch (e) {}
      // oncurrentplaytime covers the normal case; getCurrentTime covers the instant
      // right after a seek, when the event has not come yet.
      try { var t = +p6.getCurrentTime(); if (t >= 0) S.posMs = t; } catch (e) {}
    }
    var o = dst >> 3;
    HEAPF64[o + 0] = S.posMs / 1000.0;
    HEAPF64[o + 1] = dur;
    HEAPF64[o + 2] = S.is_playing ? 1 : 0;
    HEAPF64[o + 3] = S.ready ? 1 : 0;
    HEAPF64[o + 4] = S.is_open ? 1 : 0;
    HEAPF64[o + 5] = S.larg;
    HEAPF64[o + 6] = S.alt;
    HEAPF64[o + 7] = S.error ? 1 : 0;
    return 1;
  }

  // WHAT THE DECODER IS ACTUALLY RECEIVING: getCurrentStreamInfo.
  //
  // Discovered along with setVideoRoi, by listing webapis.avplay on the TV. This
  // file said that "AVPlay does not publish hdrType" and that getTotalTrackInfo
  // brings "codec and language, nothing about HDR" — both claims come from the
  // documentation, not the object.
  //
  // getCurrentStreamInfo describes the track IN USE, which is the difference that matters
  // for the badge: the addon's claim lies (LG already proved this with a file
  // advertised as DV that arrived as HDR10), and this is what arrived.
  //
  // Returns the raw JSON. C interprets it, once per title. While the
  // exact format has not been seen on a TV, this serves as DIAGNOSTICS: the line
  // goes to the log and the next step is written with the data in hand, not with a guess.
  if (op === "infofluxo") {
    var p9 = pl();
    if (!p9 || !S.ready || !dst || dstSize < 8) return 0;
    var info;
    try { info = p9.getCurrentStreamInfo(); } catch (e) { return 0; }
    if (!info) return 0;
    var txt;
    try { txt = JSON.stringify(info); } catch (e) { txt = "" + info; }
    stringToUTF8(txt, dst, dstSize);
    return 1;
  }

  // THE ERROR TEXT, and not just the state's "there was an error". C only saw the 1 of
  // EST_ERROR and wrote "avplay: onerror": a field log showed eight sources
  // in a row failing like that, with no hint as to why (network, codec, DRM, format)
  // — and the reason was here, in S.erro, all along. Read once per error.
  if (op === "erro") {
    if (!S.error || !dst || dstSize < 2) return 0;
    stringToUTF8("" + S.error, dst, dstSize);
    return 1;
  }

  if (op === "faixas") {
    var p7 = pl();
    if (!p7 || !S.ready || !dst || dstSize < 4) return 0;
    // Reuses the list that prepare already asked for (see the note up top, S.trilhas):
    // only falls back to getTotalTrackInfo() again if the cache does not exist (prepare
    // fell into the catch, or something cleared S.trilhas before this call arrived).
    var list = S.tracks;
    if (!list) {
      var tTracksFallback = avNow();
      try {
        list = p7.getTotalTrackInfo();
        S.tracks = list;
      }
      catch (e) { return 0; }
      finally { avMeasure("faixas.getTotalTrackInfo", tTracksFallback); }
    }
    if (!list || !list.length) {
      if (window.__nvDiag)
        window.__nvDiag("[video] getTotalTrackInfo raw n=0 when reading tracks", 1);
      return 0;
    }
    // One line per track: "<A|T>\t<indice>\t<idioma>\t<rotulo>\n". Text and not
    // a struct because the number of tracks and the size of the labels vary, and
    // crossing that as a vector of structs would force both sides to agree on the layout
    // for nothing — it is twelve tracks at most, once per title.
    var out = "", n = 0;
    // An ASCII letter, and a character that may be part of a field NAME. These are
    // two different questions: "_" is not a letter but is still part of a name, and that is
    // why "lang" must not match inside "track_lang".
    function ehLetter(c) { return (c >= "a" && c <= "z") || (c >= "A" && c <= "Z"); }
    function ehName(c) { return ehLetter(c) || (c >= "0" && c <= "9") || c === "_"; }
    for (var i = 0; i < list.length; i++) {
      var t = ("" + list[i].type).toUpperCase();
      if (t !== "AUDIO" && t !== "TEXT") continue;
      var x = list[i].extra_info;
      var raw = typeof x === "string" ? x : "";
      if (typeof x === "string") { try { x = JSON.parse(x); } catch (e) { x = null; } }
      // EXTRA_INFO IS NOT ALWAYS JSON. The owner reported on 17/09 that on the
      // QN85Q70AAGXZD the audio tracks come out as "Audio 1", "Audio 2" — that
      // is, language AND label empty. If the firmware delivers a string that is not
      // JSON, the catch above turned everything into an empty object and the content
      // was discarded without a trace.
      //
      // Two ways out, in this order: keep preferring the object when it
      // exists, and fall back to a text search in the raw string when it does not. The
      // search covers the names the firmware itself uses in the two forms already
      // seen in the field (JSON and "key=value").
      if (!x) x = {};
      var lang = x.language || x.lang || x.track_lang || x.Language || "";
      // NO REGEX HERE, on purpose: the body of an EM_JS is a C PREPROCESSOR
      // MACRO ARGUMENT, and it separates arguments by commas looking only at
      // PARENTHESES. A quantifier like {2,3} has a comma outside parentheses
      // and splits the macro in half — the error comes out as "unterminated function-like
      // macro invocation" pointing at the EM_JS line, dozens of lines
      // above the culprit. It already cost a build.
      //
      // THE PREVIOUS VERSION OF THIS SEARCH READ THE NEXT FIELD AS THE LANGUAGE. It
      // looked for "lang" anywhere and took the first 3 letters that
      // showed up after it. Against the TEXT that is MEASURED just above
      // ({"track_num":"0","track_lang":"","subtitle_type":"-1"}) it found
      // "lang" inside track_lang, crossed the empty value and returned
      // "sub", from subtitle_type. Every subtitle became language "sub": the screen
      // showed "SUB" and, worse, applyLangsOfMkv skips a track that already has a
      // language, so the REAL language coming from the MKV probe was never applied —
      // defeating the very fix this search exists to support. On top of that,
      // "language=eng", the form it claimed to cover, returned empty:
      // on finding "uag" the loop ended before the value.
      //
      // Now the key must match on a BOUNDARY and must be followed by a
      // separator (":" or "="). An empty value ends the search for that key instead of
      // continuing to harvest letters from the next field.
      if (!lang && raw) {
        // split(" ") instead of a literal with a comma: the body of an EM_JS is a
        // C preprocessor macro argument. See the note right above.
        var keys = "track_lang language lang".split(" ");
        var bc = raw.toLowerCase();
        for (var ni = 0; ni < keys.length; ni++) {
          if (lang) break;
          var k = keys[ni];
          var of = 0;
          for (;;) {
            var bx = bc.indexOf(k, of);
            if (bx < 0) break;
            of = bx + k.length;
            var before = bx > 0 ? bc.charAt(bx - 1) : " ";
            var dps = of < bc.length ? bc.charAt(of) : " ";
            if (ehName(before) || ehName(dps)) continue;
            var q = of;
            while (q < raw.length && (raw.charAt(q) === '"' || raw.charAt(q) === " ")) q++;
            if (q >= raw.length) break;
            if (raw.charAt(q) !== ":" && raw.charAt(q) !== "=") continue;
            q++;
            while (q < raw.length && (raw.charAt(q) === " " || raw.charAt(q) === '"')) q++;
            var ac = "";
            while (q < raw.length && ac.length < 3 && ehLetter(raw.charAt(q))) {
              ac += raw.charAt(q);
              q++;
            }
            if (ac.length >= 2) lang = ac;
            // Found the key: its value is the answer, even if empty. Continuing
            // to look for letters further on is the very defect being fixed.
            break;
          }
        }
      }
      if (lang === "und" || lang === "(null)" || lang === "null") lang = "";
      // DIAGNOSTICS, once per session and only when there was no language: without the
      // RAW extra_info there is no way to know whether the firmware does not send the language or
      // sends it under another name. Guessing a key name without seeing the data is what
      // kept this defect alive.
      if (!lang && !S.warnedTrack) {
        S.warnedTrack = 1;
        try {
          console.log("[video] faixa sem idioma, extra_info cru = " +
                      (raw || JSON.stringify(list[i].extra_info)));
        } catch (e) {}
      }
      // Raw label from the firmware, when there is one. The readable language name is
      // built on the C side, which already has the table (langs.c) — duplicating it here
      // would create a second language list to diverge from the first.
      var rot = x.track_name || x.name || "";
      // WARNING: the backslashes go DOUBLED. The body of an EM_JS
      // crosses the C compiler as a string literal, so "\n" would become a
      // real LINE BREAK inside the JS literal — which is a syntax error,
      // and the build dies in acorn with "Unterminated regular expression", tens
      // of thousands of columns away from the culprit. It has already happened.
      var ordinalMkv = parseInt(x.track_num, 10);
      if (isInN(ordinalMkv) || ordinalMkv < 0) ordinalMkv = -1;
      out += (t === "AUDIO" ? "A" : "T") + "\\t" + (list[i].index | 0) +
             "\\t" + lang + "\\t" + ("" + rot).replace(/[\\t\\n]/g, " ") +
             "\\t" + ordinalMkv + "\\n";
      n++;
    }
    stringToUTF8(out, dst, dstSize);
    return n;
  }

  if (op === "faixa") {
    var p8 = pl();
    if (!p8 || !S.is_open) return 0;
    if (s === "TEXT") { S.subTxt = ""; S.subUntil = 0; }
    try { p8.setSelectTrack(s, a | 0); } catch (e) { return 0; }
    return 1;
  }

  if (op === "leg_mudo") {
    // AVPlay has no "turn off the text track": it has setSilentSubtitle, which
    // tells the player to stop DRAWING the subtitle. It is the closest thing that exists.
    var p9 = pl();
    if (!p9 || !S.is_open) return 0;
    if (a) { S.subTxt = ""; S.subUntil = 0; }
    try { p9.setSilentSubtitle(a ? true : false); } catch (e) { return 0; }
    return 1;
  }

  // THE EMBEDDED SUBTITLE TEXT IN EFFECT, for the player to draw (#122).
  // Returns the number of events received (+1), and the text in dst when valid.
  if (op === "leg_texto") {
    if (!dst || dstSize < 2) return 0;
    var worth = S.is_open && S.subTxt && (!S.subUntil || S.posMs < S.subUntil);
    stringToUTF8(worth ? S.subTxt : "", dst, dstSize);
    return (S.subN | 0) + 1;
  }

  if (op === "leg_arquivo") {
    var pa = pl();
    if (!pa || !S.is_open) return 0;
    try { pa.setExternalSubtitlePath(s); } catch (e) { return 0; }
    return 1;
  }

  if (op === "encerrar") {
    var pb = pl();
    ++S.gen;
    try { if (pb && S.is_open) { pb.stop(); pb.close(); } } catch (e) {}
    S.is_open = 0; S.is_playing = 0; S.ready = 0; S.tracks = null;
    return 1;
  }

  return 0;
});

// Indices of the vector returned by "estado". They must match the order written
// in the JS above, and are the ONLY thing agreed upon between the two sides.
enum { EST_POS, EST_DUR, EST_PLAYING, EST_READY, EST_IS_OPEN,
       EST_LARG, EST_ALT, EST_ERROR, EST_N };

// The request that crosses to the main thread. It lives on the caller's STACK: with
// -pthread memory is shared and avCall() is synchronous, so the frame
// is still alive when the main thread reads it.
typedef struct {
  const char *cmd;
  const char *txt;
  double a, b, c, d;
  char  *dst;
  int    dstSize;
  double res;
} Request;

static int runNoMain(int p) {
  Request *q = (Request *)(uintptr_t)p;
  q->res = nv_av(q->cmd, q->txt, q->a, q->b, q->c, q->d, q->dst, q->dstSize);
  return 0;
}

// Proxy queue created ONCE: per call it would leak one queue per video
// operation, and two threads arriving together at the first one would create two.
static em_proxying_queue *queueMain;
static pthread_once_t queueOneTurn = PTHREAD_ONCE_INIT;
static void createQueue(void) { queueMain = em_proxying_queue_create(); }

// emscripten_proxy_sync wants void(void*); runNoMain is int(int) because
// it was born for the EM_FUNC_SIG_II signature of the old API. The result is not
// lost: it comes out in p.res, inside the Pedido itself.
static void runNoMainV(void *arg) { (void)runNoMain((int)(uintptr_t)arg); }


static void loginError(const char *where);

static double avCall(const char *cmd, const char *txt,
                       double a, double b, double c, double d,
                       char *dst, int dstSize) {
  Request p;
  p.cmd = cmd; p.txt = txt;
  p.a = a; p.b = b; p.c = c; p.d = d;
  p.dst = dst; p.dstSize = dstSize; p.res = 0;
  if (emscripten_is_main_browser_thread()) {
    runNoMain((int)(uintptr_t)&p);
  } else {
    // emscripten_sync_run_in_main_runtime_thread WAS REMOVED from the runtime. It
    // is still DECLARED in emscripten/threading_legacy.h, so the compiler
    // accepts it and only wasm-ld complains, with "undefined symbol:
    // emscripten_sync_run_in_main_runtime_thread_" repeated per call — and
    // nothing in the message points to the legacy header. The replacement is
    // emscripten_proxy_sync, from emscripten/proxying.h, which swaps the EM_FUNC_SIG
    // signature for a void(void*) function and an explicit queue.
    pthread_once(&queueOneTurn, createQueue);
    emscripten_proxy_sync(queueMain,
                          emscripten_main_runtime_thread_id(),
                          runNoMainV, &p);
  }
  return p.res;
}

#define AV0(cmd)              avCall((cmd), NULL, 0, 0, 0, 0, NULL, 0)
#define AVS(cmd, s)           avCall((cmd), (s), 0, 0, 0, 0, NULL, 0)
#define AVN(cmd, n)           avCall((cmd), NULL, (n), 0, 0, 0, NULL, 0)

// ============================================================================
// STATE, mirroring what video.h exposes
// ============================================================================
//
// The same fields that webOS's toEvent fills in (video.c:519). C is never
// called from inside a JS callback: video_pump() pulls the state ONCE PER
// FRAME, on the main thread, and all getters come to read C memory. Two
// reasons: a getter like video_pos() is called several times per frame and a
// thread crossing per call would be expensive; and re-entering C from a
// browser callback is one of the known ways to hang everything with no message.
static int    on;        // video_start deu certo
static int    hasAvplay;     // o firmware oferece webapis.avplay
static int    active;         // there is an open session — and that is what opens the hole
static int    is_playing, ready;
static double posSec, durSec;
static int    vidW, vidH;
static int    thereWasError;

static char   urlCurrent[1024];
static int    sourceMp4;
static int    dvRequest;      // addon's claim; unused in AVPlay (see hdr)

// Addon URLs may contain credentials, tokens or signatures in the query.
// The diagnostics must correlate two operations without dumping the source into the
// log, so it uses only an FNV-1a identifier that is stable and, for this volume
// of events, not reversible in practice.
static unsigned video_id_source(const char *url) {
  unsigned h = 2166136261u;
  const unsigned char *p = (const unsigned char *)url;
  if (!p) return 0;
  while (*p) { h ^= *p++; h *= 16777619u; }
  return h;
}

static VideoTrack trackAudio[NV_TRACK_MAX], trackSub[NV_TRACK_MAX];
static int nAudio, nSub, audioCurrent, subCurrent = -1;
static int tracksRead;

// Rectangle requested by the interface, in 1920x1080. Stored so the
// same call is not repeated every frame — the same care as the LG path.
static int janX, janY, janW = 1920, janH = 1080;

// ADVANCE WITH REST, identical to webOS's and for the same reason measured
// there: holding the arrow key produced four seeks in 0.8 s, and the first three are
// discarded as soon as the fourth arrives. The DISPLAYED position changes at once; the
// command to the player is what waits.
#define SEEK_REST_MS 350
static double seekTarget;
static Uint32 seekEm;

// MKV probe: same as LG's (reads chapters by Range to find out where the
// credits start), with a DIFFERENT trigger. On LG it waits for 20 s of buffer ahead, which
// uMS's bufferRange reports; AVPlay reports no buffer instant at all,
// only a percentage. Here the trigger is "the position has really advanced 5 s", which is the
// same indirect signal — if time runs, the source is delivering.
static double creditsNamed, creditsLast;
static pthread_t threadMkv;
static int       threadMkvLive, mkvPending;

static VideoSubtitleStyle style = { 100, 0, 0, 5, 2, 0, 0, 0 };
static int hasStyle;

// ============================================================================

int video_start(void) {
  if (on) return 1;
  hasAvplay = (int)AV0("disp");
  on = 1;
  if (!hasAvplay) {
    // It is NOT fatal and must not look fatal: it is exactly what happens in desktop
    // Chrome, where the rest of the app has to remain usable. The
    // warning exists so that "the video does not play" on the TV does not become a ghost hunt.
    printf("[video] webapis.avplay missing: no video plane in this environment\n");
    fflush(stdout);
    milestone("avplay ausente");
    return 0;
  }
  printf("[video] avplay present\n"); fflush(stdout);
  return 1;
}

int video_start_auto(void) { return video_start(); }
int video_log_denied(void) { return 0; }

// AVPlay starts by itself once it is prepared: a held source is paused right there.
static int holdAsked;
void video_hold(int hold) {
  if (holdAsked && !hold && active && ready) video_pause(0);
  holdAsked = hold;
}
// video.h. AVPlay never says that it lost the source, so the player only asks for a reload
// when the app comes back from the background.
static int keepPaused;
void video_recover_by_app(int yes) { (void)yes; }
int  video_lost(void) { return 0; }
int  video_reload(int paused) {
  static char again[sizeof urlCurrent];
  if (!urlCurrent[0]) return 0;
  snprintf(again, sizeof again, "%s", urlCurrent);
  video_stop();
  if (!video_play(again)) return 0;
  keepPaused = paused;
  return 1;
}

int video_play(const char *url) {
  keepPaused = 0;
  if (!url || !*url) return 0;
  if (!on) video_start();
  if (!hasAvplay) return 0;

  // New title: the previous one's marker does not apply. Without this a movie with no
  // chapters would inherit the credits of the previous movie.
  creditsNamed = creditsLast = 0.0;
  snprintf(urlCurrent, sizeof urlCurrent, "%s", url);
  nAudio = nSub = 0; audioCurrent = 0; subCurrent = -1; tracksRead = 0;
  posSec = durSec = 0; vidW = vidH = 0; thereWasError = 0;
  seekEm = 0;
  // The MKV probe only makes sense for MKV. On an MP4 it is a download guaranteed to be
  // lost over the SAME connection that is streaming — the LG log said
  // "nenhuma faixa lida" every time.
  mkvPending = !sourceMp4;

  printf("[video] source id=%08x\n", video_id_source(url)); fflush(stdout);
  if (AVS("abrir", url) < 1) {
    milestone("avplay: open/prepareAsync falhou");
    loginError("abrir");
    active = 0;
    return 0;
  }
  // ativo=1 ALREADY, before prepare finishes: it is what opens the hole in player.c, and
  // opening the hole early costs nothing (behind it there is only the video plane),
  // whereas waiting for the event would leave the interface drawn on top of the video
  // if the event never comes. Same decision as the LG path (video_active there uses
  // the mediaId, not loadCompleted).
  active = 1;
  milestone("avplay open");
  // The current rectangle goes along: whoever asked for the window before there was a session
  // (main.c does exactly that) would be ignored otherwise.
  avCall("rect", NULL, janX, janY, janW, janH, NULL, 0);
  return 1;
}

// Definida bem abaixo (API publica): chooseAudioPreferred a usa.
void video_choose_audio(int i);

// APPLIES THE AUDIO PREFERENCE. This half had not been ported either: LG's
// video.c picks the track that matches lang_audio() and this file never
// picked anything, so on Tizen the audio language setting had no
// effect at all.
//
// RUNS AFTER THE LANGUAGE ARRIVES, and that is why it is called from two places: from
// readTracks (in case the player already knew the language) and from the end of
// applyLangsOfMkv (the real case on this TV, where the language only exists after
// the probe). Calling only the first would never get it right here.
//
// WITH NO PREFERENCE, OR NO MATCHING TRACK, DO NOT TOUCH ANYTHING: the pipeline's choice is
// better than one switched by a guess, and whoever wants another opens the track sheet.
// Same rule as video.c, word for word.
static void chooseAudioPreferred(void) {
  const char *pref = lang_audio();
  int i;
  if (!pref[0] || nAudio < 2) return;
  if (audioCurrent >= 0 && audioCurrent < nAudio &&
      trackAudio[audioCurrent].lang[0] &&
      lang_match(trackAudio[audioCurrent].lang, pref)) return;   // is already good
  for (i = 0; i < nAudio; i++) {
    if (!trackAudio[i].lang[0] || !lang_match(trackAudio[i].lang, pref)) continue;
    printf("[video] preferred audio: %s (track %d of %d)\n",
           lang_name(trackAudio[i].lang), i + 1, nAudio);
    fflush(stdout);
    video_choose_audio(i);
    return;
  }
  printf("[video] no audio track in '%s' among the %d: keeping the file's\n",
         pref, nAudio);
  fflush(stdout);
}

// THE TRACKS' LANGUAGE COMES FROM THE CONTAINER, because AVPlay does not deliver it.
//
// MEASURED on 17/09 on the QN85Q70AAGXZD, on two different movies, reading
// getTotalTrackInfo live through the inspector:
//   AUDIO #1 {"language":"","channels":"6","fourCC":"audio/x-eac3"}
//   TEXT  #3 {"track_num":"0","track_lang":"","subtitle_type":"-1"}
// `language` and `track_lang` ALWAYS come empty. That is why the screen showed
// "Audio 1", "Audio 2", "Legenda 1"... — it was not a parse error on this side, it is the
// firmware that does not read the MKV's tag.
//
// The MKV probe already ran here and already read the tracks into `fx`, but the port
// used ONLY THE CHAPTERS (credits) and discarded the vector. The half that
// was missing is this one.
//
// MATCHING BY ORDINAL WITHIN THE TYPE, and not by TrackNumber. On LG
// sourceInfo delivers Matroska's TrackNumber and video.c matches by it, with a
// note saying that matching by order would swap the languages around. Here there is no
// such key: getTotalTrackInfo gives the `index` of its own list (1,2 for audio;
// 3,4,5,6 for subtitles) and a `track_num` that is 0,1,2,3 — an ordinal among the
// subtitles, not the container's TrackNumber.
//
// THE GUARD THAT MAKES THIS ACCEPTABLE: it only applies when the COUNT of tracks
// of that type matches between the container and AVPlay. If the two lists have
// different sizes, one of them filtered something and the ordinal no longer lines up —
// in that case nothing is written. A wrong language is worse than no language: the
// person picks "Portugues" and hears English, and has no way of knowing that it was the
// app that lied.
static void applyLangsOfMkv(const MkvTrack *fx, int n) {
  int j, kA = 0, kL = 0, nA = 0, nL = 0, matched = 0;
  const int KIND_AUDIO = 2, KIND_SUB = 17;   // TrackType do Matroska

  for (j = 0; j < n; j++) {
    if (fx[j].kind == KIND_AUDIO) nA++;
    else if (fx[j].kind == KIND_SUB) nL++;
  }
  if (nA != nAudio && nL != nSub) {
    printf("[mkv] count doesn't match (container %d audio / %d subtitle; player "
           "%d / %d): language NOT applied\n", nA, nL, nAudio, nSub);
    fflush(stdout);
    return;
  }

  for (j = 0; j < n; j++) {
    VideoTrack *f = NULL;
    if (fx[j].kind == KIND_AUDIO && nA == nAudio && kA < nAudio)
      f = &trackAudio[kA++];
    else if (fx[j].kind == KIND_SUB && nL == nSub && kL < nSub)
      f = &trackSub[kL++];
    if (!f) continue;
    if (f->lang[0]) continue;                 // the player already knew: do not touch
    if (!fx[j].lang[0] || !strcmp(fx[j].lang, "und")) continue;
    snprintf(f->lang, sizeof f->lang, "%s", fx[j].lang);
    matched++;
    // The label LAST, after the language, and all at once — the same rule as
    // readTracks: it is what the screen draws and this file has no mutex.
    if (fx[j].name_str[0])
      snprintf(f->label2, sizeof f->label2, "%s  \xc2\xb7  %s",
               i18n(lang_name(f->lang)), fx[j].name_str);
    else
      snprintf(f->label2, sizeof f->label2, "%s", i18n(lang_name(f->lang)));
  }
  printf("[mkv] %d track(s) got a language from the container\n", matched);
  fflush(stdout);
  if (matched) chooseAudioPreferred();
}

// DUMPS getCurrentStreamInfo TO THE LOG, once per title.
//
// It interprets nothing, on purpose. The owner reported on 17/09 that on Samsung HDR
// does not show up and that the audio tracks come out as "Audio 1"/"Audio 2"; both
// things depend on fields whose NAME this side has never seen. Writing the
// parse now would be guessing for the third time in the same file — the first
// two (there is no source crop; there is no HDR information) came from the
// documentation and both were wrong.
//
// With the line in the log, the next step is written from the data.
static void readInfoFlow(void) {
  char buf[2048];
  if (avCall("infofluxo", NULL, 0, 0, 0, 0, buf, (int)sizeof buf) < 1) return;
  buf[sizeof buf - 1] = 0;
  printf("[video] getCurrentStreamInfo = %s\n", buf);
  fflush(stdout);
}

// The reason AVPlay gave (S.erro in the JS: the onerror object, or the
// "open:/prepare:/play:" that the catch blocks record). 200 bytes cover AVPlay's
// message without dumping a stack into the log.
static void loginError(const char *where) {
  char buf[200];
  buf[0] = 0;
  if (avCall("erro", NULL, 0, 0, 0, 0, buf, (int)sizeof buf) < 1 || !buf[0]) return;
  buf[sizeof buf - 1] = 0;
  printf("[video] avplay error (%s): %s\n", where, buf);
  fflush(stdout);
}

// Reads the audio and subtitle tracks from the JS and builds the labels. Called once per
// session, when prepare finishes — before that getTotalTrackInfo returns
// empty.
static void readTracks(void) {
  char buf[4096];
  char *line, *end_pos;
  int n;
  buf[0] = 0;
  n = (int)avCall("faixas", NULL, 0, 0, 0, 0, buf, (int)sizeof buf);
  if (n < 1) return;
  tracksRead = 1;
  nAudio = nSub = 0;
  for (line = buf; *line; line = end_pos) {
    char kind;
    int idx = 0, ordinalMkv = -1;
    char lang[8] = "", rot[48] = "";
    VideoTrack *f;
    end_pos = strchr(line, '\n');
    if (end_pos) *end_pos++ = 0; else end_pos = line + strlen(line);
    if (!*line) continue;
    kind = line[0];
    { // "<tipo>\t<indice>\t<idioma>\t<rotulo>"
      char *p1 = strchr(line, '\t');
      char *p2 = p1 ? strchr(p1 + 1, '\t') : NULL;
      char *p3 = p2 ? strchr(p2 + 1, '\t') : NULL;
      char *p4 = p3 ? strchr(p3 + 1, '\t') : NULL;
      if (!p1 || !p2 || !p3 || !p4) continue;
      *p1 = *p2 = *p3 = *p4 = 0;
      idx = atoi(p1 + 1);
      snprintf(lang, sizeof lang, "%s", p2 + 1);
      snprintf(rot, sizeof rot, "%s", p3 + 1);
      ordinalMkv = atoi(p4 + 1);
    }
    if (kind == 'A') {
      if (nAudio >= NV_TRACK_MAX) continue;
      f = &trackAudio[nAudio++];
    } else {
      if (nSub >= NV_TRACK_MAX) continue;
      f = &trackSub[nSub++];
    }
    memset(f, 0, sizeof *f);
    f->number = idx;
    f->ordinalMkv = kind == 'T' ? ordinalMkv : -1;
    snprintf(f->lang, sizeof f->lang, "%s", lang);
    // The label is written LAST, after the language, and all at once: it is the
    // field the screen draws, and this file — like the LG one — has no mutex
    // at all. The possible damage is a label read half-written in ONE frame.
    //
    // i18n() BEFORE building, and not after: "Português  ·  AAC 5.1" (language +
    // rot) never matches any key in the table (i18n-scan.py, port
    // 2), so it stayed in Portuguese even with the app in English. Same bug as
    // video.c (LG) — this file is the Tizen mirror, see #42.
    if (lang[0] && rot[0])
      snprintf(f->label2, sizeof f->label2, "%s  \xc2\xb7  %s", i18n(lang_name(lang)), rot);
    else if (lang[0])
      snprintf(f->label2, sizeof f->label2, "%s", i18n(lang_name(lang)));
    else if (rot[0])
      snprintf(f->label2, sizeof f->label2, "%s", rot);
    else
      snprintf(f->label2, sizeof f->label2, "%s %d",
               i18n(kind == 'A' ? "Audio" : "Subtitle"),
               kind == 'A' ? nAudio : nSub);
  }
  printf("[video] tracks: %d audio, %d subtitle\n", nAudio, nSub);
  fflush(stdout);
  chooseAudioPreferred();
}

// Reads the Matroska header over the network to find out where the credits start.
// The mkv.c module uses src/net.c, which on the Tizen target is already XHR — nothing here is
// specific to webOS.
static void *readMkv(void *arg) {
  MkvTrack fx[MKV_MAX_TRACKS];
  MkvCap   caps[MKV_MAX_CAPS];
  char url[1024];
  int n, nCaps = 0;
  (void)arg;
  snprintf(url, sizeof url, "%s", urlCurrent);
  n = mkv_tracks_e_caps(url, fx, MKV_MAX_TRACKS, caps, MKV_MAX_CAPS, &nCaps);
  if (nCaps > 0) {
    creditsNamed = mkv_credits_named(caps, nCaps);
    creditsLast  = nCaps > 1 ? caps[nCaps - 1].start : 0.0;
    printf("[mkv] %d chapters; named credits at %.0fs, last at %.0fs\n",
           nCaps, creditsNamed, creditsLast);
    fflush(stdout);
  }
  if (n < 1) milestone("mkv: nenhuma faixa lida (nao e MKV, ou Range falhou)");
  else applyLangsOfMkv(fx, n);
  threadMkvLive = 0;
  return NULL;
}

void video_pump(void) {
  double est[EST_N];
  int wasReady = ready;

  // Pending advance that has already rested. It goes BEFORE the state read so that the
  // position read is already the post-seek one when the two fall in the same
  // frame.
  if (seekEm && SDL_GetTicks() >= seekEm) {
    seekEm = 0;
    AVN("buscar", seekTarget * 1000.0);
    { char m[48]; snprintf(m, sizeof m, "seek para %ds", (int)seekTarget); milestone(m); }
  }

  if (!hasAvplay || !active) return;

  memset(est, 0, sizeof est);
  if (avCall("estado", NULL, 0, 0, 0, 0, (char *)est, (int)sizeof est) < 1) return;
  posSec   = est[EST_POS];
  durSec   = est[EST_DUR];
  is_playing  = est[EST_PLAYING] != 0;
  ready   = est[EST_READY]  != 0;
  if (est[EST_LARG] > 0) vidW = (int)est[EST_LARG];
  if (est[EST_ALT]  > 0) vidH = (int)est[EST_ALT];
  if (est[EST_ERROR] != 0 && !thereWasError) {
    thereWasError = 1;
    milestone("avplay: onerror");
    loginError("onerror");
  }

  if (ready && !wasReady) {
    milestone("avplay prepared");
    if (holdAsked || keepPaused) video_pause(1);
    keepPaused = 0;
    readTracks();
    readInfoFlow();
  }
  if (ready && !tracksRead) readTracks();

  // MKV PROBE. A different trigger from LG's, explained in the block on
  // `mkvPending`: without bufferRange, the signal that there is spare bandwidth is the
  // time having already advanced.
  if (mkvPending && !threadMkvLive && urlCurrent[0] && posSec >= 5.0)
    video_probe_mkv_now();
}

// See video.h and the same pair in video.c.
int video_mkv_probed(void) {
  if (!urlCurrent[0] || sourceMp4) return 2;
  return (mkvPending || threadMkvLive) ? 0 : 1;
}

void video_probe_mkv_now(void) {
  if (!mkvPending || threadMkvLive || !urlCurrent[0]) return;
  mkvPending = 0;
  threadMkvLive = 1;
  if (pthread_create(&threadMkv, NULL, readMkv, NULL) != 0) threadMkvLive = 0;
  else pthread_detach(threadMkv);
}

void video_stop(void) {
  seekEm = 0; mkvPending = 0;
  if (hasAvplay) AV0("parar");
  active = is_playing = ready = 0;
  posSec = durSec = 0;
  nAudio = nSub = 0; audioCurrent = 0; subCurrent = -1; tracksRead = 0;
  urlCurrent[0] = 0;
}

// A muted trailer in the background does not go through AVPlay on this target (trailer.c uses
// the YouTube embed); the volume is up to the TV.
void video_volume(int pct) { (void)pct; }
void video_crop_reapply(void) {}

void video_pause(int paused) {
  if (!hasAvplay || !active) return;
  AVN("pausar", paused ? 1 : 0);
  is_playing = !paused;
}

// Speed control is not wired to AVPlay yet; Tizen stays at 1x.
void video_speed(double rate) { (void)rate; }
double video_speed_current(void) { return 1.0; }

void video_fetch(double seconds) {
  if (!hasAvplay || !active) return;
  if (seconds < 0) seconds = 0;
  posSec   = seconds;         // the bar responds at once
  seekTarget = seconds;
  seekEm   = SDL_GetTicks() + SEEK_REST_MS;
}

// The plane's rectangle, in 1920x1080. The screen limit is the same as the LG path's
// and out of an equivalent precaution: a hardware plane does not crop the overflow,
// and there is no reason to find out on the Samsung TV whether the behavior is "crops" or
// "blanks".
// Applies the rectangle AS IT CAME, without clamping. It is the single point that talks to
// AVPlay and that remembers what is already in effect — the memory matters because whoever
// asks for the window before there is a session (main.c does this) needs it to be
// resent on open.
static int applyRect(int x, int y, int w, int h) {
  if (w < 1 || h < 1) return 0;
  if (x == janX && y == janY && w == janW && h == janH) return 1;
  if (!hasAvplay || !active) { janX = x; janY = y; janW = w; janH = h; return 1; }
  printf("[video] plane %d,%d %dx%d\n", x, y, w, h); fflush(stdout);
  // THE RETURN MATTERS, and it was being thrown away. The JS "rect" op returns 0 when
  // setDisplayRect throws an exception, and this side had already written janX/janY/
  // janW/janH BEFORE calling. Result: the plane stayed where it was, C
  // came to believe it was in the new place, and the next call with the
  // same rectangle left via the equality `return` without trying again. The
  // failure was silent both ways — no log, no retry.
  if (avCall("rect", NULL, x, y, w, h, NULL, 0) < 1) {
    printf("[video] setDisplayRect REFUSED %d,%d %dx%d (the screen is 1920x1080)\n",
           x, y, w, h);
    fflush(stdout);
    return 0;
  }
  janX = x; janY = y; janW = w; janH = h;
  return 1;
}

void video_window(int x, int y, int w, int h) {
  // CLAMPS THE SCREEN, and only this path clamps. See video_window_source: the emulated
  // crop NEEDS a rectangle that goes off-screen, and passing through here
  // was what nullified the whole zoom.
  if (w < 1 || h < 1) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > 1920) w = 1920 - x;
  if (y + h > 1080) h = 1080 - y;
  applyRect(x, y, w, h);
}

// SOURCE CROP: setVideoRoi (see the "roi" op in the JS).
//
// On webOS the real zoom is the sourceInput/displayOutput pair of tv.display
// (via AcbAPI_setCustomDisplayWindow): asking for a SMALLER piece of the decoded
// frame for the same destination is what takes the black bar embedded in the file
// out of view. AVPlay only has setDisplayRect, which is the DESTINATION, and
// setDisplayMethod, which chooses between fit and fill — neither reads
// coordinates of the decoded frame.
//
// So here the source crop is DISCARDED and only the destination counts. The practical
// effect: the zoom modes keep changing the size of the video area on
// screen (what player.c already computes), but a 2.39:1 file delivered inside a
// 16:9 frame keeps its embedded black bar. I preferred to lose the zoom rather than pretend
// it exists — inflating the destination beyond the screen would be the other path, and it is
// precisely what BLANKS the plane on LG.
// CROP EMULATED BY THE DESTINATION RECTANGLE.
//
// webOS crops by the SOURCE: ACB accepts (sx,sy,sw,sh) of the decoded frame
// plus a destination, and the player's aspect modes come out of that. AVPlay HAS NO
// source rectangle — only setDisplayRect. The first version of this discarded the
// source and applied only the destination, and the result was that EVERY aspect mode
// drew the same rectangle: on the TV the crop button changed nothing, in
// any mode. That is how the defect showed up.
//
// The computation that replaces it: drawing the crop (sx,sy,sw,sh) inside (dx,dy,dw,dh)
// is the SAME as drawing the WHOLE frame in a larger rectangle, shifted
// so that the desired piece falls over the destination.
//
//   escala = dw/sw            (how much the source is enlarged)
//   W = qw * escala           (the whole frame at that scale)
//   X = dx - sx * escala      (moves the origin back so the crop lands at dx)
//
// What is left over off-screen is what the crop would have discarded.
//
// IT WAS THIS CODE THAT CLAMPED, NOT THE FIRMWARE. The previous comment here
// said "not verified whether the firmware accepts a rectangle that goes off-screen; if it
// clamps, the zoom stays without effect" — and the suspicion pointed outward. The
// cause was two calls above: this computation produced the rectangle larger than
// the screen, on purpose, and handed it to video_window, which CLAMPS (x<0 becomes 0 and
// shrinks the width along with it). The crop was undone along the way, always, and the
// aspect button changed nothing — which is the report "on Tizen the image
// zoom in the player does not work".
//
// Now it goes through applyRect, which does not clamp. It remains NOT VERIFIED whether
// Samsung's firmware honors an off-screen rectangle or clamps it itself;
// the difference is that now, if it does not work, the cause is on its
// side — and the log below shows exactly the rectangle requested.
void video_window_source(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh) {
  double qw = video_width(), qh = video_height();
  double ex, ey;
  int X, Y, W, H;

  // Without the frame dimensions, or without a real crop, the raw destination will do.
  if (qw < 2.0 || qh < 2.0 || sw <= 0 || sh <= 0) { video_window(dx, dy, dw, dh); return; }
  // A crop that covers the whole frame IS the no-zoom case: the same thing.
  if (sx <= 0 && sy <= 0 && sw >= (int)qw && sh >= (int)qh) { video_window(dx, dy, dw, dh); return; }

  ex = (double)dw / (double)sw;
  ey = (double)dh / (double)sh;
  W  = (int)(qw * ex + 0.5);
  H  = (int)(qh * ey + 0.5);
  X  = (int)(dx - sx * ex + 0.5);
  Y  = (int)(dy - sy * ey + 0.5);

  printf("[video] crop %d,%d %dx%d of %.0fx%.0f -> plane %d,%d %dx%d\n",
         sx, sy, sw, sh, qw, qh, X, Y, W, H);
  fflush(stdout);

  // THE RIGHT PATH FIRST: setVideoRoi crops the SOURCE, which is exactly
  // what sx/sy/sw/sh describe. With it the destination remains the CLAMPED
  // rectangle, always valid, and there is no bet at all on what the plane does
  // with off-screen coordinates.
  //
  // Samsung documents the ROI together with PLAYER_DISPLAY_MODE_FULL_SCREEN, which is
  // the mode this file already selects on open (see the note up top).
  if (avCall("roi", NULL, sx, sy, sw, sh, NULL, 0) >= 1) {
    printf("[video] roi %d,%d %dx%d of %.0fx%.0f (crop at the source)\n",
           sx, sy, sw, sh, qw, qh);
    fflush(stdout);
    video_window(dx, dy, dw, dh);
    return;
  }

  // IF THE PLANE DOES NOT ACCEPT IT, FALL BACK TO A VALID RECTANGLE.
  //
  // The crop here is emulated: AVPlay does not crop the SOURCE, so the only way out
  // is to enlarge the DESTINATION beyond the screen and hope the excess is
  // discarded. That is a BET on the plane's behavior, and on webOS the
  // same bet proved wrong (see player.c: an invalid rectangle does not become a
  // crop, the plane blanks). This file had never run on a Samsung TV when
  // it was written.
  //
  // The owner reported on 17/09 that the crop button "does not work" on this TV.
  // Without this branch, a refused setDisplayRect left the video stuck at the
  // previous rectangle forever — which is exactly "the button does nothing".
  //
  // Now: try the crop; if the plane refuses, fall back to the CLAMPED destination, which is
  // always valid. The zoom does not happen — AVPlay has no way to — but the image
  // stays on screen and the log says which of the two happened.
  if (!applyRect(X, Y, W, H)) {
    printf("[video] crop not supported on this TV: using the whole dest\n");
    fflush(stdout);
    video_window(dx, dy, dw, dh);
  }
}

const char *video_url_current(void) { return urlCurrent; }
double video_pos(void)        { return posSec; }
int    video_seeking(void)    { return seekEm != 0; }
double video_duration(void)    { return durSec; }
// AVPlay only reports a buffering PERCENTAGE (onbufferingprogress), never an
// instant. 0 is what video.h defines as "unknown"; the caller already handles it.
double video_buffer_end(void) { return 0; }
int    video_moves(void) { return video_pos() > .05; }
void   video_set_private(int yes) { (void)yes; }
void   video_set_hls(int yes) { (void)yes; }
int    video_sized(void) { return video_ready(); }
// AVPlay does not expose the bufferingStart/End pair; with no signal, it never claims a stall.
unsigned video_buffering_ms(void) { return 0; }
int    video_playing(void)    { return is_playing; }
int    video_ready(void)     { return ready; }
int    video_active(void)      { return active; }
// 1 after an AVPlay onerror on the current source. It is the same contract as
// video.c (webOS): app.c uses this in the channel watchdog to skip the dead
// source without waiting for the deadline. Without this definition the Tizen target did not even link.
int    video_failed(void)     { return thereWasError; }
// AVPlay does not separate "audio not supported" from a general error; no signal of its own.
int    video_audio_not_supported(void) { return 0; }
int    video_silent(void) { return 0; }
int    video_left_truehd(void) { return 0; }
// This target's trailer does not go through AVPlay (see trailer.c); there is no end
// to count here.
int    video_finished(void)   { return 0; }

double video_credits_named(void) { return creditsNamed; }
double video_credits(void) {
  double dur;
  if (creditsNamed > 1.0) return creditsNamed;
  dur = video_duration();
  if (creditsLast > 1.0 && dur > 1.0 && creditsLast > dur * 0.75)
    return creditsLast;
  return 0.0;
}

int  video_n_audio(void)   { return nAudio; }
int  video_n_subtitle(void) { return nSub; }
const VideoTrack *video_audio(int i)   { return (i >= 0 && i < nAudio) ? &trackAudio[i] : NULL; }
const VideoTrack *video_subtitle(int i) { return (i >= 0 && i < nSub) ? &trackSub[i] : NULL; }
int video_subtitle_ordinal_mkv(int i) { return i >= 0 && i < nSub ? trackSub[i].ordinalMkv : -1; }
int  video_audio_current(void)   { return audioCurrent; }
int  video_subtitle_current(void) { return subCurrent; }

// NO EQUIVALENT, and that is why they return "I don't know" instead of a guess.
//
// On webOS these three come out of uMS's videoInfo/sourceInfo, which describes the
// layer that ARRIVED at the decoder. AVPlay does not publish hdrType nor the
// "immersive"/ATMOS mark of an audio track — getTotalTrackInfo brings codec and language,
// nothing about HDR or audio objects.
//
// With "unknown" and 0, player.c (lines 1480-1482) draws no badge at all:
// neither "Dolby Vision", nor "HDR10", nor "Dolby Atmos". That is the correct result. The
// LG path already learned this the expensive way — a file advertised as DV
// came back HDR10 in videoInfo, and the badge taken from the SOURCE'S CLAIM lied. Reading
// the addon's claim here (dvRequest is stored right below) would repeat
// exactly that mistake, now without even having the pipeline to refute it.
int  video_has_atmos(void)        { return 0; }
int  video_has_dolby_vision(void) { return 0; }
const char *video_hdr(void)       { return "desconhecido"; }

int  video_width(void)          { return vidW; }
int  video_height(void)           { return vidH; }
double video_fps_current(void)     { return 0; }

// NO EQUIVALENT ON THIS TARGET, and that is why it answers 0 instead of pretending.
//
// On webOS the app NEGOTIATES hdrType with ACB and can renegotiate without HDR; here
// the one that decides the HDR pipeline is the firmware's AVPlay, from the
// stream itself — there is no field this side could contradict. The interface reads
// video_can_force_sdr precisely so as not to offer an inert button.
// See the note in video.h: the three APIs were tested on this TV and none
// crops plain video source.
int  video_crop_source(void) { return 0; }

int  video_can_force_sdr(void) { return 0; }
void video_force_sdr(void) { }

// Stored and NOT USED in AVPlay: there is no way to request a Dolby Vision layer
// from the player. It stays on record so it does not look like an oversight, and for the day
// Samsung exposes something equivalent.
// ADDON HEADERS ON THE TIZEN TARGET: NOT IMPLEMENTED YET, ON PURPOSE.
// See the long note at the end of this file.
void video_set_headers(const char *cabs) { (void)cabs; }
const char *video_headers_current(void) { return ""; }

void video_set_dv(int dv) { dvRequest = dv ? 1 : 0; (void)dvRequest; }
void video_set_film(int may) { (void)may; }
int  video_can_land(void) { return 0; }
int  video_own(void) { return 0; }
int  video_own_films(void) { return 0; }
int  video_own_truehd(void) { return 0; }
const char *video_own_left(void) { return ""; }
int  video_audio_leaves(int i) { (void)i; return 0; }
void video_set_mp4(int ehMp4) { sourceMp4 = ehMp4; }

void video_choose_audio(int i) {
  const VideoTrack *f = video_audio(i);
  if (!hasAvplay || !active || !f) return;
  // setSelectTrack wants the type in UPPERCASE and the ABSOLUTE index returned by
  // getTotalTrackInfo — not the position in our filtered list. Hence f->numero.
  avCall("faixa", "AUDIO", f->number, 0, 0, 0, NULL, 0);
  audioCurrent = i;
}

void video_choose_subtitle(int i) {
  if (!hasAvplay || !active) return;
  if (i < 0) {
    AVN("leg_mudo", 1);
    subCurrent = -1;
    return;
  }
  { const VideoTrack *f = video_subtitle(i);
    if (!f) return;
    AVN("leg_mudo", 0);
    avCall("faixa", "TEXT", f->number, 0, 0, 0, NULL, 0);
    subCurrent = i; }
}

int video_subtitle_native(char *dst, int size) {
  static int warned;
  int n;
  if (!dst || size < 2) return 0;
  dst[0] = 0;
  if (!hasAvplay || !active || subCurrent < 0) return 0;
  n = (int)avCall("leg_texto", NULL, 0, 0, 0, 0, dst, size) - 1;
  // One line per process when the first text arrives: it is the proof, in the
  // logs, that the firmware delivers the embedded subtitle via callback.
  if (n > 0 && !warned) {
    warned = 1;
    printf("[video] embedded subtitle: onsubtitlechange delivering text (%d event(s))\n", n);
    fflush(stdout);
  }
  return dst[0] != 0;
}

// NO USEFUL EQUIVALENT: setExternalSubtitlePath only accepts a LOCAL PATH.
//
// LG's uMS downloads the URL by itself — the app only points setSubtitleSource. AVPlay
// does not: setExternalSubtitlePath wants a file on the widget's file system,
// and the OpenSubtitles subtitle arrives over the network (src/subtitle.c). Writing
// to Emscripten's MEMFS does not solve it, because that file system is an
// invention of WASM that the firmware cannot see; it would write to a path that
// AVPlay cannot open, and the symptom would be the usual silence.
//
// So this function FAILS on purpose, with a log. Plan B already exists and is already
// in use: the app knows how to draw subtitles in GL on its own (src/subtitle.c does
// the download and the drawing, and VideoSubtitleStyle.familia was created precisely
// for this overlay). The caller loses nothing except the synchronization done
// by the pipeline.
//
// A local path would only come to exist if the .wgt wrote the .srt via
// tizen.filesystem to an app folder and passed that path here — and that is a
// request to the JS/config.xml side, not to this file, and it has not been made.
void video_subtitle_external(const char *url) {
  if (!url || !*url) return;
  printf("[video] external subtitle doesn't go through AVPlay (only accepts a local path); "
         "the GL overlay is still the path; source id=%08x\n",
         video_id_source(url));
  fflush(stdout);
  milestone("avplay: legenda externa recusada (URL de rede)");
}

// STORED, not applied to the player.
//
// uMS's five style methods (setSubtitleFontSize, charColor, bgOpacity,
// position, charEdgeType) have no counterpart in AVPlay: its subtitle API is
// a file path and the onsubtitlechange event. This copy has no consumer yet:
// player.c uses its own subStyle for the EXTERNAL overlay.
// Embedded subtitles follow the native rendering requested by leg_mudo=0.
void video_subtitle_style(const VideoSubtitleStyle *e) {
  if (!e) return;
  style = *e;
  hasStyle = 1;
  (void)style; (void)hasStyle;
}

void video_end(void) {
  if (!on) return;
  video_stop();
  if (hasAvplay) AV0("encerrar");
  on = 0;
}

#endif  /* __EMSCRIPTEN__ */
