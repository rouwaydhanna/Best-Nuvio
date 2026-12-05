// Where the app writes what BELONGS TO THE USER — session, active profile, sync cache.
//
// Until now ajustes.c and catalogo.c wrote inside dirArte, the PACKAGE's folder. In
// developer mode this works and that is why it went unnoticed; in a truly
// installed app the package folder is the wrong place, and it is the same
// for everyone who uses the device. With login, writing there would mean one
// person's session inside another's app.
//
// The folder is DISCOVERED, not guessed: there is no reliable public documentation of
// where a webOS NATIVE app may write, and a wrong fixed path
// turns "saved nothing" into a silent defect — the app opens, looks logged in, and
// on the next startup has forgotten everything without any message. The probe tries to
// really write in each candidate and records in the log which one won.
#ifndef NV_DADOS_H
#define NV_DADOS_H

// Picks the folder. `dirArte` comes in as a LAST resort (it is today's behavior,
// and it is better than not writing anything). Call once, at startup.
void dados_iniciar(const char *dirArte);

// Chosen folder, without a trailing slash. Never NULL after dados_iniciar; may
// be "" if no candidate accepted writing — in that case writing is a no-op and the
// log has already said why.
const char *dados_dir(void);

// Builds `dados_dir()/nome` in `dst`. Returns dst, or NULL if there is no folder.
char *dados_caminho(char *dst, unsigned tam, const char *nome);

// Writes `conteudo` to `nome` atomically (temp file + rename). 1 on
// success. Atomic because losing the session over a half-written file is
// exactly the kind of defect that only shows up on someone else's device.
int dados_gravar(const char *nome, const char *conteudo);
// Same write, but the flush to IndexedDB may wait: it is the 15 s clock instead of the
// 700 ms one. Only for RE-OBTAINABLE content — cursor position,
// image cache. User data stays in dados_gravar.
int dados_gravar_leve(const char *nome, const char *conteudo);

// Reads all of `nome` into a new NUL-terminated buffer (freed by the caller).
char *dados_ler(const char *nome);

int dados_apagar(const char *nome);

// Flushes to persistent storage what was written since the last
// flush. On webOS and Mac it does nothing: there fopen already wrote to disk. On the
// Tizen target the file is in IndexedDB and only goes there here.
//
// Call from the MAIN LOOP, once per frame, not from a worker thread. The
// function decides by itself WHETHER it is time to flush: on almost every frame it costs
// a read of two integers and returns. See the policy in dados.c.
void dados_sincronizar(void);

// Startup after two openings without a first frame: conservative mode, without
// erasing IndexedDB. On-demand art fetching remains available.
int dados_modo_recuperacao(void);
int dados_sync_pendente(void);
int dados_sync_em_recuo(void);

// Says that someone wrote to the file system OUTSIDE dados_gravar.
// `leve` = 1 for re-obtainable content (the image cache in tex_cache.c), which
// does not deserve to pay a flush by itself: losing the last downloaded poster costs
// a download, losing the session costs a QR login.
void dados_marcar_sujo(int leve);

// FILE SYSTEM LOCK, for whoever writes from outside this module.
//
// It only does something on the Tizen target, and there it is not optional: WASM's
// "file system" is a JavaScript structure shared between the workers and is NOT safe
// across threads. See the long note in dados.c — the symptom of ignoring this was the entire
// app FREEZING, with no error. Wrap only the WRITES and the removals;
// reads concurrent with the flush are safe and locking the image decode
// (30 ms) would serialize the decode threads for nothing.
void dados_fs_travar(void);
void dados_fs_liberar(void);

// Flush telemetry, for main.c's frame line: how many flushes
// since the last report and the SYNCHRONOUS cost of the worst one in ms. Without this there is
// no way to tell "the spike is gone" from "the spike moved elsewhere".
extern int    dados_desc_n;
extern double dados_desc_ms;
extern int    dados_sync_sucessos;
extern int    dados_sync_falhas;
void dados_desc_zerar(void);

// STABLE identifier of this installation, generated on the first run and
// saved. The web's sync sends this in `p_origin_client_id` so the server does not
// give back to the device the write it just made itself — without a stable id,
// every startup looks like a new device and the echo comes back.
const char *dados_cliente_id(void);

// A new UUID v4 on every call. MEASURED against the server: the RPC
// start_tv_login_session refuses with "Invalid device nonce" any nonce that
// is not a UUID — an identifier of our own, even unique, does not pass.
void dados_uuid(char *dst, unsigned tam);

// EXIT ON TIZEN (issue #120). On webOS and Mac none of this has any effect.
//
// dados_despedida_ler: how the PREVIOUS session ended, through localStorage
// (synchronous, survives the process's death): 1 = clean exit by the app,
// 2 = the page was hidden (the TV closed the app in the background),
// 0 = no goodbye. Erases on read and arms this session's visibility
// listener. dados_despedida_fim: records this session's clean exit.
int  dados_despedida_ler(void);
void dados_despedida_fim(void);
// Flushes IDBFS and only closes the app (tizen...exit) in the IndexedDB callback,
// with a 3 s cap. Call at the end of main, in place of the direct exit.
void dados_descarregar_e_sair(void);

#endif

// Indicates a configured backend: IDBFS mounted on Tizen; on native targets,
// a directory that passed a real write probe. IDBFS flush results are
// separate telemetry (dados_sync_sucessos/falhas).
int dados_persistente(void);
