// What somebody was given to watch channels with, pasted as it came: a link to a list, an
// address with a username and a password (in any order, with or without words in front of
// them), or an address with the number of a set-top box. Nobody has to know which it is.
#ifndef NV_LIVE_PASTE_H
#define NV_LIVE_PASTE_H

enum { LS_NONE = 0, LS_LINK, LS_LOGIN, LS_PORTAL };
typedef struct {
  int  kind;
  char url[768];        // LS_LINK: the whole link. Else "http://host:port"
  char user[128];
  char password[128];
  char mac[24];
} LivePaste;
int live_paste_read(const char *text, LivePaste *out);   // LS_*; LS_NONE = nothing of use in it
#endif
