// LG's DEVELOPER MODE, which this app needs to stay on the TV.
//
// A TV without root keeps apps like this one only while Developer Mode is on, and that
// runs out 1000 hours after it was last extended. At the next start after that the TV
// deletes them, with everything they had stored. Once a day this module asks LG how much
// time is left, extends it, and gives the notice center something to say only when that
// does not work.
//
// HOW: the TV keeps the session's token in a file every app may read. LG's own Developer
// Mode app sends it to two addresses, one that tells the time left and one that puts it
// back to 1000 hours; so does this. The number LG's app shows is its own countdown and only
// moves when somebody extends it there: what counts is what LG's server says when the TV
// starts, and that is the number here.
//
// THE TOKEN goes to developer.lge.com and nowhere else: never to the log, never to a file.
//
// A TV whose file can't be read gets an estimate, 1000 hours from the first start here or
// from the last time it was extended through LG's app (devmode_extend opens it), and the
// notice says that it is one.
#ifndef NV_DEVMODE_H
#define NV_DEVMODE_H

#define DEVMODE_HOURS 1000

typedef enum {
  DEVMODE_ABSENT = 0,   // not a TV with Developer Mode: nothing to show
  DEVMODE_ASKING,       // before the first answer
  DEVMODE_KNOWN,        // LG said how much is left
  DEVMODE_OVER,         // LG said, twice, that there is no session
  DEVMODE_GUESS         // the token can't be read: only the estimate
} DevmodeState;

void devmode_start(void);        // after data_start
void devmode_step(unsigned now);   // every frame; asks LG once a day, from a thread
void devmode_extend(void);       // the person asked for it, from Settings
void devmode_end(void);

DevmodeState devmode_state(void);
int  devmode_busy(void);
long devmode_left(void);         // seconds, counted down since LG said it; 0 when unknown
int  devmode_extended(void);     // 1 when the last attempt worked, 0 when it did not, -1 none yet
long devmode_extended_when(void);  // the last time it worked from here; 0 = never
int  devmode_said(void);         // what the last OK in Settings came to, for a minute: 1, 0, -1 nothing to say

// What the notice center should show, or 0 for nothing. The id changes as the end gets
// closer (14 days, 7, 3, 1), so that a notice that was read comes back.
int devmode_notice(char *id, unsigned nId, char *title, unsigned nTitle, char *text, unsigned nText);

// For the tests: "999:58:40" in seconds, -1 for anything else.
long devmode_seconds(const char *hms);

#endif
