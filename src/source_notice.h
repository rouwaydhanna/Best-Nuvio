// WHAT AN ADD-ON PLAYS WHEN IT HASN'T GOT THE FILE: a clip of half a minute with a line of
// text on it. "Failed opening torrent due to low seeds", "Torrent is being downloaded to
// debrid". It is a good video that plays without an error, so nothing in the player fails:
// the only things that give it away are where the link leads, and that a file said to be
// 6.7 GB lasts 30 seconds.
//
// Roro, 2026-12-25: "when going back to first episode and selecting the source that was
// recommended, I got this screen despite the source having lots of seeders?"
#ifndef NV_SOURCE_NOTICE_H
#define NV_SOURCE_NOTICE_H

// Kept in fake-sources.txt: add new ones at the end.
enum {
  NOTICE_NONE,      // not a notice, or not known to be one
  NOTICE_FAILED,    // the add-on couldn't get it from the debrid service, or asked too early
  NOTICE_LOADING,   // it is still fetching it
  NOTICE_GONE,      // it won't have it: taken down, or packed in a way it can't play
  NOTICE_ACCOUNT,   // the account was refused or is at its limit: nothing to do with the file
  NOTICE_OTHER      // a notice, and what it says is not known
};
// Torrentio's nine last 30 seconds and the longest seen anywhere 120. Above this it is a video.
#define NOTICE_MAX_SEC 125.0

// Which one an address is. Goes by the file's name, never by the server alone.
int  source_notice(const char *address);
// A video this short can't be a file of this size.
int  source_notice_by_size(double sec, long sizeMB);
// What happened and what to do, in English (keys of i18n), for the card in the player.
void source_notice_words(int kind, const char **what, const char **hint);
// ...and the line beside the eyes when the app went on to the next source by itself.
const char *source_notice_skipped(int kind);

// Asks, on a thread of its own, where `link` leads. -1 while it is on its way, then
// NOTICE_*. Cheap to call in every frame; one link at a time. No answer = NOTICE_NONE.
int  source_notice_look(const char *link);
// Somebody else has just asked: no need to do it again.
void source_notice_learn(const char *link, int kind);
#endif
