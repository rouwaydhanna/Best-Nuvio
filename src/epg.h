// EPG: schedule grid of the live channels, coming from an external XMLTV.
//
// FrostView (and channel addons in general) do not publish a schedule: the
// catalog brings name, logo and category, and /stream returns only the HLS URL.
// Without a separate source, the TV guide would show channels without saying
// what is on — which was exactly the request.
//
// The source is epgshare01, which republishes free XMLTV grids by region.
// We load BR1+BR2 (Brazil, ~700 KB gzip each) plus PT1/MX1/AR1 (Portugal,
// Mexico, Argentina) to cover channels of non-Brazilian addons the owner may
// install. US/UK are left out: ~6 MB of gzip become ~60 MB of XML, too
// expensive for a rare gain. The download happens ONCE per session on a thread
// of its own, and the XML is saved in the data folder: on the next opening the
// guide already has a grid without touching the network.
//
// The matching between "the channel the addon announces" and "the channel the
// grid knows" is by NORMALIZED NAME (accent out, uppercase out, quality
// suffixes out) with an alias table for the cases that diverge. Besides the
// exact one, there are rules for the regional affiliate ("SBT RJ" matches the
// "sbt" network by the first token; "TV Cidade - RecordTV" by unique
// substring) — measured on the real catalog: ~40% of the 768 channels have a
// grid; the rest is a "24h" loop without a schedule in any source and stays as
// "AO VIVO" (LIVE).
// Channels without a real grid (the single-movie "24h" ones, reality cams,
// event feeds) stay unmatched — the guide shows them as "live", without a
// program line. See GUIA-EPG.md or the comment on epg_match.
#ifndef NV_EPG_H
#define NV_EPG_H

#include <time.h>

// A program of the grid. `titulo` points to module memory: it is valid until
// the next reload (epg_step with a new grid), and never needs free.
typedef struct {
  time_t ini, end_pos;
  const char *title_text;
} EpgProg;

// Load state. PARADO never tried; BAIXANDO has a thread in flight; PRONTO has a
// grid in memory; FALHOU is terminal until the next guia_iniciar.
enum { EPG_STOPPED, EPG_DOWNLOADING, EPG_READY, EPG_FAILED };
int epg_state(void);

// Fires the load thread if it hasn't run yet. Idempotent.
void epg_start(void);

// Publishes the thread's result on the main thread and asks for a reload when
// the grid has aged. Call once per frame while the guide or the channels
// overlay is alive. Each publication SWAPS the whole grid: the epg_match
// indexes and the EpgProg `titulo`s obtained before die — whoever keeps an
// EpgProg between frames must redo the query when epg_step publishes
// (the guide already does this through the state going back to PRONTO).
//
// HOW MUCH THE GRID COVERS (measured on 2026-09-18 on the real epgshare01
// XMLs): from 3.3 to 3.8 days AHEAD of the download and up to 1.8 days back,
// per source. A week does NOT come in the file — it is not a retention issue,
// it is the publisher that stops there. The module retains everything that is
// future and up to 48 h of past; to know how far it goes, epg_window/
// epg_window_total, and the guide should treat what is BEYOND the window as
// "no data", not as "nothing on air".
void epg_step(void);

// Index of the grid channel that corresponds to `nome` (the name the addon
// gives), or -1. It only answers with epg_state()==EPG_READY; before that it
// returns -1 and the caller must try again later.
int  epg_match(const char *name_str);

// Program ON AIR at the instant `agora` (any instant, not just the present:
// to draw tomorrow's column, pass tomorrow) on channel `epg` (index returned
// by epg_match). Returns 1 and fills *p. 0 = no grid, outside the window, or
// a gap between programs — the three are indistinguishable here; use
// epg_window to separate "no data" from "gap".
int  epg_now(int epg, time_t now, EpgProg *p);

// k-th program AFTER the one on air at `agora` (k=0 is the next).
// Same return.
int  epg_next(int epg, time_t now, int k, EpgProg *p);

// --- MULTI-DAY GRID ----------------------------------------------------------
// Window covered by the channel's grid: start of the first retained program and
// end of the last. Returns 0 (and doesn't touch *ini/*fim) if the channel has
// no grid. It is the only way to truthfully say "the schedule ends here".
int  epg_window(int epg, time_t *ini, time_t *end_pos);

// Union of the windows of all channels. 0 = empty grid.
int  epg_window_total(time_t *ini, time_t *end_pos);

// How many programs the grid retains for the channel (to size buffers).
int  epg_total(int epg);

// Programs of the channel that TOUCH the interval [de, ate) — end > de and
// start < ate — in order of start. Writes at most `cap` into `out` (out may be
// NULL with cap 0 to only count) and returns how many EXIST, which may be
// greater than `cap`: the caller knows it cut and may keep calling with
// de = out[cap-1].fim. A program that crosses `de` comes in whole, with the
// real start (earlier than `de`); the guide decides how to draw the outside
// part. No allocation; O(log n + result).
int  epg_track(int epg, time_t of, time_t until, EpgProg *out, int cap);

// --- TEST SURFACE ------------------------------------------------------------
// epg_xml_process feeds the parser with no network or disk: the tests call
// this with a mold XMLTV and check match/now. Outside tests, only the load
// thread uses it.
void epg_test_clear(void);
int  epg_xml_process(char *xml);   // consome/estraga o buffer

#endif
