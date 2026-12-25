// A COPY OF WHAT THE PERSON SET UP HERE, kept where deleting the app doesn't reach.
//
// Most of this app's memory comes back by itself after a reinstall: the Nuvio account has
// the add-ons, Trakt has what was watched. What is only on this TV does not: the links to
// Trakt and Simkl, the Seekr key, the settings of this TV, the rows, the pinned lists, the
// favorites. When LG's Developer Mode runs out the TV deletes all of that with the app
// (devmode.h), so a copy lives outside its folders and comes back at the first sign-in.
//
// WHERE: the TV's own storage (/media/internal). A TV that doesn't let the app write there
// can use a USB stick, which is only written to after the person pressed OK in Settings.
//
// WHO CAN READ IT: that storage is shared with the other apps, so the file is sealed
// (seal.h) with the Nuvio account's number, which this app has only while somebody is
// signed in. Nothing leaves the TV. Signing out in Settings deletes the copy too.
//
// WHAT IS IN IT: the files of KEEP in backup.c. A new file that holds a choice of the
// person belongs there; tests/backup.sh asks about every file name in src.
#ifndef NV_BACKUP_H
#define NV_BACKUP_H

typedef enum {
  BACKUP_ABSENT = 0,    // not a TV that deletes its apps, or nobody signed in: nothing to show
  BACKUP_WAITING,       // nothing copied yet
  BACKUP_TV,            // the copy is on the TV
  BACKUP_USB,           // ... on a USB stick
  BACKUP_NOWHERE        // no place accepted it
} BackupState;

// Signed in when the app started: what is in the folder is this account's own.
void backup_start(void);
// Right after somebody signed in, before anything is read for them: how many files came
// back. The caller then reads them again (app.c, setupBack).
int  backup_restore(void);
void backup_step(unsigned now);     // every frame; a change is copied within a minute
void backup_now(void);            // the person asked for it, from Settings
void backup_forget(void);         // signing out; before the session goes

BackupState backup_state(void);
int  backup_busy(void);
long backup_came_back(void);      // when, if this session started from a copy; 0 = it did not

int  backup_keeps(const char *name_str);   // is this file part of it?
void backup_wait(void);           // until the copy under way is done: the exit, and the tests

#endif
