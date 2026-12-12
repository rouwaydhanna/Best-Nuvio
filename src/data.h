// Where the app writes what BELONGS TO THE USER — session, active profile, sync cache.
//
// Until now settings.c and catalog.c wrote inside dirArt, the PACKAGE's folder. In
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
#ifndef NV_DATA_H
#define NV_DATA_H

// Picks the folder. `dirArt` comes in as a LAST resort (it is today's behavior,
// and it is better than not writing anything). Call once, at startup.
void data_start(const char *dirArt);

// Chosen folder, without a trailing slash. Never NULL after data_start; may
// be "" if no candidate accepted writing — in that case writing is a no-op and the
// log has already said why.
const char *data_dir(void);

// Builds `data_dir()/nome` in `dst`. Returns dst, or NULL if there is no folder.
char *data_path(char *dst, unsigned size, const char *name_str);

// Writes `conteudo` to `nome` atomically (temp file + rename). 1 on
// success. Atomic because losing the session over a half-written file is
// exactly the kind of defect that only shows up on someone else's device.
int data_write(const char *name_str, const char *content);
// Same write, but the flush to IndexedDB may wait: it is the 15 s clock instead of the
// 700 ms one. Only for RE-OBTAINABLE content — cursor position,
// image cache. User data stays in data_write.
int data_write_light(const char *name_str, const char *content);

// Reads all of `nome` into a new NUL-terminated buffer (freed by the caller).
char *data_read(const char *name_str);

int data_erase(const char *name_str);

// Flushes to persistent storage what was written since the last
// flush. On webOS and Mac it does nothing: there fopen already wrote to disk. On the
// Tizen target the file is in IndexedDB and only goes there here.
//
// Call from the MAIN LOOP, once per frame, not from a worker thread. The
// function decides by itself WHETHER it is time to flush: on almost every frame it costs
// a read of two integers and returns. See the policy in data.c.
void data_sync(void);

// Startup after two openings without a first frame: conservative mode, without
// erasing IndexedDB. On-demand art fetching remains available.
int data_mode_recovery(void);
int data_sync_pending(void);
int data_sync_em_indent(void);

// Says that someone wrote to the file system OUTSIDE data_write.
// `leve` = 1 for re-obtainable content (the image cache in tex_cache.c), which
// does not deserve to pay a flush by itself: losing the last downloaded poster costs
// a download, losing the session costs a QR login.
void data_mark_dirty(int light);

// FILE SYSTEM LOCK, for whoever writes from outside this module.
//
// It only does something on the Tizen target, and there it is not optional: WASM's
// "file system" is a JavaScript structure shared between the workers and is NOT safe
// across threads. See the long note in data.c — the symptom of ignoring this was the entire
// app FREEZING, with no error. Wrap only the WRITES and the removals;
// reads concurrent with the flush are safe and locking the image decode
// (30 ms) would serialize the decode threads for nothing.
void data_fs_lock(void);
void data_fs_free(void);

// Flush telemetry, for main.c's frame line: how many flushes
// since the last report and the SYNCHRONOUS cost of the worst one in ms. Without this there is
// no way to tell "the spike is gone" from "the spike moved elsewhere".
extern int    data_desc_n;
extern double data_desc_ms;
extern int    data_sync_successes;
extern int    data_sync_failures;
void data_desc_reset(void);

// STABLE identifier of this installation, generated on the first run and
// saved. The web's sync sends this in `p_origin_client_id` so the server does not
// give back to the device the write it just made itself — without a stable id,
// every startup looks like a new device and the echo comes back.
const char *data_client_id(void);

// A new UUID v4 on every call. MEASURED against the server: the RPC
// start_tv_login_session refuses with "Invalid device nonce" any nonce that
// is not a UUID — an identifier of our own, even unique, does not pass.
void data_uuid(char *dst, unsigned size);

// EXIT ON TIZEN (issue #120). On webOS and Mac none of this has any effect.
//
// data_farewell_read: how the PREVIOUS session ended, through localStorage
// (synchronous, survives the process's death): 1 = clean exit by the app,
// 2 = the page was hidden (the TV closed the app in the background),
// 0 = no goodbye. Erases on read and arms this session's visibility
// listener. data_farewell_end: records this session's clean exit.
int  data_farewell_read(void);
void data_farewell_end(void);
// Flushes IDBFS and only closes the app (tizen...exit) in the IndexedDB callback,
// with a 3 s cap. Call at the end of main, in place of the direct exit.
void data_unload_e_quit(void);

#endif

// Indicates a configured backend: IDBFS mounted on Tizen; on native targets,
// a directory that passed a real write probe. IDBFS flush results are
// separate telemetry (data_sync_successes/falhas).
int data_persistent(void);
