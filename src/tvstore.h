// The TV's own database, for the few bytes that must stay when the TV deletes this app
// (backup.c). An app in Developer Mode may write nowhere else outside its folder; the
// database takes the word of a service, not of a program, so this asks the app's own one
// (plugin-service/src/setup-store.js), which it wakes when it sleeps.
//
// All of these wait for an answer, up to half a minute: from a thread.
#ifndef NV_TVSTORE_H
#define NV_TVSTORE_H
#include <stddef.h>

// 1 when the database has it: the service reads it back before it says so.
int tvstore_save(const char *name, const void *bytes, size_t n);
// The service's answer, freed by the caller; NULL when there was none. tvstore_copy gives
// what it holds, one at a time: 0 after the last. `bytes` is freed by the caller too.
char *tvstore_load(const char *name);      // NULL = whatever names there are
int tvstore_copy(const char **at, char name[17], unsigned char **bytes, size_t *n);
int tvstore_forget(const char *name);      // 1 when none of it is left

// Why the last one of these didn't work, in the TV's own words; "" when it did.
void tvstore_why(char *dst, size_t size);

#endif
