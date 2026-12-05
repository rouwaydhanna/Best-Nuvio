// WATCH PARTY, follower side (festa = party).
//
// The TV joins a party that someone started on the phone, web or desktop app
// and FOLLOWS it: it opens the party's title and keeps play/pause, position
// and speed in step with what the server says. It does not host and does not
// push its own playback back.
//
// Why polling and not realtime: the official clients talk over the Supabase
// Phoenix websocket, and this app has no websocket client (see nuvem.h). The
// host's client persists its playback to the server 1.5 s after every change
// (schedulePersist in NuvioWeb partyRepository.js), so reading the snapshot
// with watch_party_heartbeat every few seconds is enough to follow within
// a couple of seconds. The RPCs and wire format are the ones in NuvioWeb
// js/core/party/partyApi.js and partyModels.js.
#ifndef NV_FESTA_H
#define NV_FESTA_H

// Letters a party code is made of (no I, O, 0 or 1).
#define FESTA_ALFABETO "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"

typedef enum {
  FESTA_FORA = 0,     // not in a party
  FESTA_ENTRANDO,     // join RPC in flight
  FESTA_DENTRO,
  FESTA_ERRO          // last attempt failed or the party ended; see festa_erro()
} FestaEstado;

typedef struct {
  char metaId[64];    // "tt1234567" (series id for an episode)
  char metaTipo[16];  // "movie" | "series"
  char titulo[160];
  int  temporada, episodio;   // 0 when the media has none
} FestaMidia;

typedef struct {
  int       valido;
  int       pausado;          // paused OR waiting for members (the host holds)
  long long posMs, at, seq;   // at = server clock, ms since the epoch
  double    rate;
} FestaPlay;

// Snapshot as read from the server, parsed off the UI thread.
typedef struct {
  char       erro[32];       // server error code ("party_not_found"...), "" if none
  char       id[64], codigo[16], membro[64];
  int        membros;
  int        temMidia;
  FestaMidia midia;
  FestaPlay  play;
  long long  servidorMs;     // server_time_ms, 0 when absent
} FestaSnap;

// --- UI thread ---------------------------------------------------------------
void        festa_entrar(const char *codigo);   // any spacing/case; starts a thread
void        festa_sair(void);                   // leaves and stops polling
FestaEstado festa_estado(void);
const char *festa_codigo(void);    // "ABC 123" while inside, else ""
int         festa_membros(void);
const char *festa_erro(void);      // Portuguese i18n key, "" when none
// Current media; `versao` grows every time the party's media changes.
int         festa_midia(FestaMidia *m, unsigned *versao);
int         festa_playback(FestaPlay *p);
long long   festa_agora_servidor(void);   // local clock corrected to the server

// --- Pure rules (tests/festa.sh) --------------------------------------------
// Only the 6 characters of the party alphabet survive ("abc-123" -> "ABC123").
// Returns 1 when the result is a full code.
int       festa_normalizar(const char *in, char *dst, unsigned tam);
long long festa_posicao_esperada(const FestaPlay *p, long long agoraMs, long long durMs);
// 1 when the local position must be corrected with a seek: more than 1.5 s
// off while playing, more than 0.5 s while paused (PartySync in NuvioWeb).
int       festa_precisa_buscar(long long localMs, long long esperadoMs, int pausado);
int       festa_ler_snapshot(const char *json, FestaSnap *s);
const char *festa_erro_texto(const char *codigoServidor);

#endif
