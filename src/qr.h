// QR Code generator, only what the login screen needs.
//
// WHY IT EXISTS — and it wasn't the plan. The plan said "show the code in big
// letters, QR later". MEASURED against the real server, the response of
// start_tv_login_session is:
//   {"code":"fa0010cad8b5d2f512e58646ab82ca6b",
//    "web_url":"https://nuvio.tv/tv-login?code=fa0010cad8b5d2f512e58646ab82ca6b"}
// Thirty-two hexadecimal digits. Nobody reads that off the TV and types it on
// the phone without mistakes. The QR stopped being decoration and became the
// only way for the person to log in — that is why it went into Phase A.
//
// DELIBERATELY NARROW SCOPE: BYTE mode, correction L, versions 1 to 6 (up to
// 41x41 modules, 134 bytes of data). From version 7 on the symbol requires a
// version information block with its own BCH, and nothing here needs that: the
// login URL is ~55 characters and fits in version 4. Less code, less room for
// mistakes.
//
// CHECKED against the `segno` implementation (Python), module by module, on
// several inputs — including the real login URL. See tools/qr_conferir.py.
#ifndef NV_QR_H
#define NV_QR_H

#define QR_MAX_LADO 41   // versao 6: 17 + 4*6

typedef struct {
  int lado;                                  // 0 when it didn't fit
  unsigned char m[QR_MAX_LADO * QR_MAX_LADO];// 1 = modulo escuro
} Qr;

// Encodes `texto`. Returns 1 on success; 0 when the text doesn't fit in
// version 6 (more than 134 bytes) or is empty.
int qr_gerar(Qr *q, const char *texto);

static inline int qr_modulo(const Qr *q, int x, int y) {
  if (!q || x < 0 || y < 0 || x >= q->lado || y >= q->lado) return 0;
  return q->m[y * q->lado + x];
}

#endif
