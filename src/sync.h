// Account synchronization: this is what makes the native app behave like the
// official one on someone else's TV.
//
// WHAT IT REPLACES: today the addons and the Trakt token are text files
// inside the package (art/addons.txt, art/trakt.txt), which makes the .ipk
// undistributable — it hands over the credentials of whoever built it. After this
// module, both come from the account of whoever logged in.
//
// WHERE IT WRITES AND WHERE IT DOES NOT — the most important distinction in the file:
//
//   PULLS AND PUSHES (the app has the real information):
//     addons, credentials (Trakt, TMDB, mdblist), playback progress and —
//     since #85 — the PROFILE'S SETTINGS, stitched into the blob the account
//     already had (see sync_proteger_ajustes_locais and ajustes_mesclar_blob).
//
// MEASURED on the owner's account: sync_pull_provider_credentials returns animeskip,
// debrid:premiumize, debrid:realdebrid, debrid:torbox, introdb, mdblist and tmdb
// — and NO "trakt". The trakt reader stays here because the RPC is the same and the
// row shows up on its own as soon as the web app writes it; until then this app's
// Trakt link keeps coming from art/trakt.txt, which CANNOT go in the package.
//   ONLY PULLS (the app reads, but has no local editing to push):
//     profiles, watched, library, collections, home catalogs.
//
// "ONLY PULLS" DOES NOT MEAN "ONLY COUNTS". That is what used to happen with the library and
// with watched: both RPCs were called, the rows counted for the summary and
// the body freed. The report from @Haylefal (webOS 4) — "Library is empty and not
// carrying over from other instances", with the "Local" badge in the corner — was this.
// Today both go through contalib.c and reach the catalog. The "saved" list
// left this enumeration because it was never a separate surface: it is the same
// library (see the note in contalib.h).
//
// This is NOT laziness, it is safety rule number 2 of section 1.6 of the plan.
// Pushing a surface the app does not edit would mean sending an EMPTY list to the
// server, and an empty list erases what exists on the person's other
// devices. Pushing only what the app really owns is the only safe
// way to take part in a bidirectional sync without having all the screens.
//
// All network calls happen on their own thread. The UI only queries state.
#ifndef NV_SYNC_H
#define NV_SYNC_H

typedef enum {
  SYNC_PARADO = 0,
  SYNC_RODANDO,
  SYNC_PRONTO,
  SYNC_FALHOU
} SyncEstado;

// Fires a complete cycle (pulls and, where it makes sense, pushes). Returns immediately.
// Idempotent while a cycle is in progress.
void sync_iniciar(void);

SyncEstado  sync_estado(void);
const char *sync_resumo(void);   // one line for the settings screen

// Marks a surface as dirty: the next cycle pushes. Call when the
// user touches something local.
void sync_sujar_progresso(void);
void sync_sujar_addons(void);

// Last instant a cycle ended well (SDL_GetTicks); 0 if never.
unsigned sync_ultimo_ok(void);

// Interval between automatic cycles. Until now sync only ran at startup,
// after login and on profile switch — so stopping an episode on the phone
// did not show up on the TV without closing and reopening the app, which is the opposite of what the account
// promises.
//
// 5 minutes, and not 30 seconds: the cycle is ~8 requests (profiles, locks,
// addons, credentials, progress and the read-only ones). The TV stays ON for hours on the
// same screen, so a short interval becomes a constant hammering of the backend —
// and there has already been a quota-overrun episode in this project in which the side
// effect (login impossible, anonymous session, sync from the wrong account) looked like an
// app bug. The cycle also only runs while the app is in use, never during the player.
#define SYNC_INTERVALO_MS 300000u

// Call once per frame. Does not block: it only collects the thread's result and
// applies it to the app (addon list, Trakt credential, progress).
void sync_passo(unsigned agoraMs);

// Fires a cycle if SYNC_INTERVALO_MS has passed since the last successful one.
// Does not run with a cycle in progress, with the brake active, nor before the first
// success. 1 when it fired.
int  sync_periodico(unsigned agoraMs);

// Erases from the device everything that belongs to whoever was logged in. Call TOGETHER with
// sessao_sair() — the session alone is not enough.
//
// The defect this fixes: leaving the account erased the token and nothing else. The
// addon list stayed in memory (with the debrid keys embedded in the
// URLs), the Trakt token stayed valid and WRITING what the next
// person watched into the account of whoever left, the active profile stayed stored —
// so the next account's first sync would write progress to the
// previous one's `p_profile_id` — and the previous one's progresso.txt stayed on disk.
//
// On a living-room TV, "log out" is the only barrier between two people. It has to
// really erase.
void sync_esquecer_usuario(void);

// Makes the NEXT cycle reapply the settings coming from the account. Call on login and
// on profile switch.
//
// Why not apply on EVERY cycle: the native app reads the profile's settings but
// does not write them back. Always reapplying would undo, on the next round, everything
// the person changed on their own TV — they would touch an option and see the option
// revert on its own. By applying only on the first round after logging in (or switching
// profile), the account defines the starting point and the local change holds for the
// rest of the session.
void sync_reaplicar_ajustes(void);

// The person changed a setting ON THIS TV. It does two things, both on purpose:
//
//   1. MARKS FOR UPLOAD. The next cycle stitches the local values into the account
//      blob and pushes (sync_push_profile_settings_blob). This is what resolves
//      the divergence from issue #85 at the source: a change made on the TV now exists
//      in the account, and the two sides converge instead of the blob being web -> TV only.
//      What goes up and what stays is in ajustes_mesclar_blob.
//   2. HOLDS THE account BLOB until then. The next startup cannot reapply the
//      blob on top — without this the restart undid width, rounding,
//      depth and highlight color. The protection was NOT removed when
//      the push arrived, and the reason is concrete: the push may not happen (no
//      network, 5xx, or the server without the function — measured that several RPCs of this
//      plan do not exist on this server), and in those cases it is the only defense.
//      Removing it would require proving that the push always arrives before the next
//      startup, and that cannot be proven on a TV that can be unplugged.
//
// Cleared in sync_reaplicar_ajustes (login / profile switch / "Refresh"),
// which also discards the upward pending — it belongs to the previous profile.
void sync_proteger_ajustes_locais(void);

// Sends a service credential to the ACCOUNT, so the person's other devices
// inherit the link. `credJson` is the ready object (the server stores
// whatever comes). BLOCKS — call from a thread, or accept the cost of a trip.
//
// It exists because of Trakt: the owner's account did not have the `trakt` row, so
// linking on the TV did not help the phone. Linking here now WRITES to the
// account, which is what the web app does.
// 1 when the account accepted; 0 with no response or 5xx (worth retrying later); -1 on
// 4xx (the server refused on purpose — repeating does not change it). MEASURED: for
// "trakt" this server answers 400 22023 "Unsupported provider credential",
// and the web app itself documents the same refusal (traktCredentialSyncService.js).
int  sync_empurrar_credencial(const char *provider, const char *credJson);

void sync_encerrar(void);

#endif
