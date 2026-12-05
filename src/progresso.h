// Playback progress: the local record, with identity and time.
//
// Until now progress lived in progresso.txt as "imdb pos dur [temp ep]",
// written by catalogo.c. Three things were missing, and each one cost data
// (PLANO-PROGRESSO.md, Part 1):
//
//   1. THE KEY. The web and tvOS identify the row on the server by
//      `progress_key` = "tt123_s4e9"; this app sent "tt123:4:9". The server
//      upserts by that key, so the same scene became TWO rows.
//   2. THE TIME. Without `last_watched` there is no way to know whether what
//      came from the server is newer than what is on disk. The sync cycle pulls
//      before pushing (correct) and applied the OLD remote over the freshly
//      watched local — the position went back until the next cycle.
//   3. THE PENDING. A row that THIS device wrote and hasn't pushed yet beats
//      anything the server returns. It is tvOS's rule (`isPendingPush`), and it
//      is what closes item 2 without a synchronized clock.
//
// The file is still ONE (progresso.txt in dados_dir()), now with a profile
// column: pulling profile 2 can't write over what profile 1 saved, and logout
// erases everything at once without needing to enumerate profiles.
//
// The old format is read and migrated on the first write. The old lines enter
// as PENDING: they were never pushed with the right key, and pushing again is
// what fixes the parallel rows on the server.
//
// This module knows neither catalog nor network. catalogo.c only receives the
// result to update itens[]; syncprog.c only reads pending and applies remotes.
// Safe across threads: every public call takes a mutex.
#ifndef NV_PROGRESSO_H
#define NV_PROGRESSO_H

#define PROG_MAX 480   // all rows, all profiles

typedef struct {
  int  perfil;
  char chave[48];       // progress_key, same as the web: "tt123_s4e9" or "tt123"
  char contentId[24];   // titulo puro, sem ":temp:ep"
  char tipo[8];         // "movie" | "series"
  int  temporada, episodio;   // 0 quando filme
  double posSeg, durSeg;
  long long lastWatchedMs;    // 0 = desconhecido (linha migrada)
  int  pendente;              // 1 = written here, not yet pushed
} ProgRegistro;

// Key in the web's format (toProgressKey): "%s_s%de%d" when season >= 0 and
// episode > 0; otherwise just the contentId. `contentId` may come with
// ":temp:ep" at the end (Trakt's composite id) — and it is cut.
void prog_chave(char *dst, unsigned n, const char *contentId, int temporada, int episodio);

// Cuts a composite id ("tt123:4:9") at the first ':'. If `temporada`/`episodio`
// are not NULL and the id carries both numbers, fills them in.
void prog_content_id(char *dst, unsigned n, const char *imdb, int *temporada, int *episodio);

// Records of the ACTIVE PROFILE, from newest to oldest. Returns how many.
int  prog_ler(ProgRegistro *saida, int max);

// Copies to `saida` the active profile's record with this key. 1 if there was
// one. A copy, not a pointer: two threads read here, and a pointer into the
// internal cache would only be valid until the other's next write.
int  prog_por_chave(const char *chave, ProgRegistro *saida);

// LOCAL write (player on close, eye button, post-play). `imdb` may be
// composite; explicit season/episode win over those that come in the id.
// Marks pending and lastWatched = now. Refuses durSeg <= 1 (player noise).
// Returns 1 when it saved.
int  prog_gravar_local(const char *imdb, int temporada, int episodio,
                       double posSeg, double durSeg);

// Applying a REMOTE row (pull). Rule: pending local wins; otherwise the newer
// wins; a tie keeps the local. `r->perfil` is ignored — the active profile
// applies. Returns 1 when it applied (the caller then updates the catalog).
int  prog_aplicar_remoto(const ProgRegistro *r);

// Pending of the active profile, for the push. Returns how many.
int  prog_pendentes(ProgRegistro *saida, int max);

// After a successful push: the keys stop being pending. Only them — the
// player may have saved another row during the trip.
void prog_marcar_empurrados(const char *const *chaves, int n);

void prog_remover(const char *chave);

// "REMOVED FROM CONTINUE WATCHING AT <instant>". prog_remover only DELETES the
// local row, and Trakt/Simkl/the account only forget the item when their
// DELETE arrives: a redo of the row that reads the remote before that (an
// in-flight desc_refazer_continuar thread, or the next cycle with the server
// lagging) brought the card back. This record, stamped with prog_agora_ms(), is
// the "newest local record wins" for removal: a remote item with an OLDER
// instant than it stays out; a NEWER one (watched again on another device)
// comes back. `imdb` may be composite; the WORK counts (id before the ':').
void prog_marcar_removido(const char *imdb);

// 1 when the removal of `imdb` (work, active profile) beats an item whose
// known instant is `instanteMs` (0 = unknown, and loses). A LOCAL record of
// the same work saved after the removal (watched again here) also overrides
// the removal. 0 when it was never removed.
int  prog_removido_vence(const char *imdb, long long instanteMs);

// Erases the whole file, all profiles. Call on logout, together with
// sync_esquecer_usuario.
void prog_esquecer_tudo(void);

// Discards the cache; the next read rereads the disk. Call when dados_dir() or
// the active profile change.
void prog_invalidar(void);

// Clock, in ms since the epoch. Replaceable for testing.
long long prog_agora_ms(void);
void prog_definir_relogio(long long (*relogio)(void));

#endif
