// LOCAL torrent resolution via debrid (Real-Debrid, TorBox, Premiumize),
// directDebridResolver.js of the web app.
//
// Addons like Torrentio/Comet without a debrid key in the URL return streams
// with only `infoHash`, no `url`. The web app takes the debrid key from the
// ACCOUNT (sync_pull_provider_credentials, provider "debrid:realdebrid") and
// turns the hash into a direct link at play time. Without this the native
// app discarded all those streams and the list came back empty — "addon
// streams don't work".
//
// THREE SERVICES: Real-Debrid, TorBox and Premiumize. Up to 1.3.12 only the
// first had a resolver, and anyone with another one saw "servico sem
// resolvedor aqui" in the log and then lost ALL the torrent's sources ("145
// torrents sem debrid descartados") — 13 of the 26 people whose report came
// from that version.
//
// AUTOMATIC rule: only resolve what is ALREADY CACHED on the service.
// Telling the service to start downloading and then waiting is not "play
// now", and the TV would sit on a network thread with nothing to show. The
// MANUAL choice of a non-cached torrent is the exception:
// debrid_resolver_escolhido.
#ifndef NV_DEBRID_H
#define NV_DEBRID_H

// Key coming from the account. `servico` is the suffix of
// "debrid:<servico>": realdebrid/real-debrid, torbox and premiumize (with or
// without hyphen). One key per service; calling again for another service
// does NOT erase the previous one.
void debrid_definir_chave(const char *servico, const char *chave);
int  debrid_ativo(void);          // there is a key for a service we know how to resolve
void debrid_esquecer(void);       // logout

// Target episode of the next resolution (0,0 = movie). Used to pick the
// right file inside a full-season torrent.
void debrid_definir_episodio(int temporada, int episodio);

// BLOCKS. Returns 1 and writes into `url` a direct link that plays; 0 if it
// didn't work out. CACHED content only: it is the path of the AUTOMATIC
// choice.
int  debrid_resolver(const char *infoHash, int fileIdx, char *url, unsigned n);

// THE USER PICKED THIS TORRENT IN THE SHEET — and then the "only what is
// cached" rule no longer applies. It is TorBox's "P2P": the non-cached
// torrent that the service downloads via P2P. In official Stremio/Nuvio,
// picking one of these tells the service to download (the addon opens a link
// that does the createtorrent) and plays when it finishes; here, until this
// fix, TorBox answered "not cached" and the source simply didn't play — and
// the manual choice didn't even reach debrid (see stream_resolver_escolhida
// in streams.h).
//
// First it tries as debrid_resolver (cached on ANY service with a key —
// cached on Premiumize doesn't make TorBox download). Failing that, it asks
// TorBox to DOWNLOAD (createtorrent WITHOUT add_only_if_cached) and watches
// the progress for a few seconds; Real-Debrid already starts downloading in
// addMagnet.
//   1               -> `url` ready, plays
//   DEBRID_BAIXANDO -> the service is downloading: `servico` receives the name
//                      ("TorBox") and `*pct` the 0-100 progress (-1 if
//                      unknown). The torrent stays in the account; picking
//                      it again later plays it.
//   0               -> didn't work (no key, account refused, no video)
#define DEBRID_BAIXANDO 2
int  debrid_resolver_escolhido(const char *infoHash, int fileIdx, char *url,
                               unsigned n, char *servico, unsigned ns, int *pct);

// How many torrents the current search found NOT CACHED (the automatic path
// doesn't play them). Reset in debrid_nova_busca. Lets the "no source works"
// card say there is a torrent to download and that the sheet sends the
// download.
int  debrid_fora_de_cache(void);

// A SOURCE SEARCH HAS STARTED (addons_buscar). Forgets the ACCOUNT refusals
// of the previous search: the next search tries every service with a key
// again.
//
// Why it exists (record 1541, webOS 1.4.0): TorBox returned HTTP 403 on
// createtorrent for 8 consecutive torrents of the SAME search. An account
// error (plan, limit, key) doesn't change from one torrent to the next —
// each extra attempt was a trip of up to 15 s and the same line in the log.
// See debrid.c.
void debrid_nova_busca(void);

// The service that refused because of the ACCOUNT in this search, as short
// text ("TorBox 403"). Returns 1 and writes to `dst` when there was one; 0 if
// not. Lets whoever shows "no source works" state the cause instead of the
// generic phrase.
int  debrid_recusa(char *dst, unsigned n);

// ACCOUNT WITHOUT A PLAN (TorBox PLAN_RESTRICTED_FEATURE, Premiumize "Account
// not premium."): the service is out for the SESSION, not just the search.
// See debrid.c.
//   debrid_eh_sem_plano    — does the response (status + body) say so?
//   debrid_sem_plano       — mask of the services with a key in that state
//   debrid_sem_plano_novo  — the same mask, but only for those not yet
//                            warned about; marks them as warned (one warning
//                            per session)
//   debrid_sem_plano_frase — the short phrase in Portuguese (i18n key) for
//                            the mask, or NULL if it is 0
int  debrid_eh_sem_plano(int st, const char *corpo);
int  debrid_sem_plano(void);
int  debrid_sem_plano_novo(void);
const char *debrid_sem_plano_frase(int mascara);

#endif
