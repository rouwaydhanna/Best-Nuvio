// Ver ls_log.h.
#include "ls_log.h"
#include <stddef.h>

const char *ls_reg_name_code(int c) {
  switch (c) {
    case LSR_UNKNOWN_ERROR:   return "UNKNOWN_ERROR";
    case LSR_OOM:             return "OOM";
    case LSR_PERMISSION:      return "PERMISSION";
    case LSR_DUPLICATE_NAME:  return "DUPLICATE_NAME";
    case LSR_CONNECT_FAILURE: return "CONNECT_FAILURE";
    case LSR_DEPRECATED:      return "DEPRECATED";
    case LSR_NOT_PRIVILEGED:  return "NOT_PRIVILEGED";
    case LSR_NOT_PROXY_PRIV:  return "NOT_PROXY_PRIVILEGED";
    case LSR_PROTOCOL:        return "PROTOCOL_VERSION";
    case LSR_EAGAIN:          return "EAGAIN";
    default:                  return NULL;
  }
}

int ls_reg_refuses_da_session(int c) {
  return c == LSR_PERMISSION || c == LSR_NOT_PRIVILEGED || c == LSR_PROTOCOL
      || c == LSR_DEPRECATED;
}

static int limit(const LsRegState *e) {
  return ls_reg_refuses_da_session(e->lastCode) ? 2 : 5;
}

int ls_reg_gaveup(const LsRegState *e) {
  return e && e->failures >= limit(e);
}

int ls_reg_can_try(const LsRegState *e, unsigned now, int auto_) {
  if (!e || !auto_) return 1;
  if (ls_reg_gaveup(e)) return 0;
  // Comparison by signed difference: SDL_GetTicks wraps around in 49 days.
  return e->failures == 0 || (int)(now - e->nextMs) >= 0;
}

void ls_reg_failed(LsRegState *e, int code, unsigned now) {
  static const unsigned indent[] = { 3000u, 8000u, 15000u, 30000u, 60000u };
  int i;
  if (!e) return;
  e->failures++;
  e->lastCode = code;
  i = e->failures - 1;
  if (i > 4) i = 4;
  e->nextMs = now + indent[i];
}

void ls_reg_gave_right(LsRegState *e) {
  if (!e) return;
  e->failures = 0; e->lastCode = 0; e->nextMs = 0;
}
