#include "login.h"
#include "session.h"
#include "cloud.h"
#include "qr.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "extras.h"
#include "tex_cache.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The server delivers a 32-character hexadecimal code, not the short
// code of the reference layout. The QR remains the main path;
// the URL without a query and the code stay below as a manual alternative.
#define LG_PANEL_X       980.0f
#define LG_PANEL_Y       105.0f
#define LG_PANEL_W       840.0f
#define LG_PANEL_H       870.0f
#define LG_QR_SIDE        368.0f
#define LG_QR_FRAME     400.0f
#define LG_BRAND_X        168.0f
#define LG_BRAND_Y        314.0f
#define LG_BRAND_W        570.0f
#define LG_BRAND_H        (LG_BRAND_W * 344.0f / 1085.0f)
#define LG_PILL_W         360.0f
#define LG_PILL_H          72.0f
// Quiet zone: 4 light modules around it, required by the standard. They go INSIDE
// the texture so that no layout adjustment can eat the margin by
// accident — without it, no reader finds the symbol.
#define LG_QR_MARGIN       4

static float animButton;
static float pulse;

static GLuint texQr;
static char   qrOf[512];   // content already drawn, so it is not redone per frame

// Uploads the symbol as a texture instead of drawing a rectangle per module: version
// 4 has 33x33 = 1089 modules, and a thousand draw calls per frame
// cost more than the whole screen.
static void generateTexQr(const char *text) {
  Qr q;
  int n, side, x, y;
  unsigned char *px;
  if (!text || !text[0]) return;
  if (!strcmp(qrOf, text) && texQr) return;
  if (!qr_generate(&q, text)) { printf("[login] URL doesn't fit in a QR: %s\n", text); return; }

  side = q.side + 2 * LG_QR_MARGIN;
  px = (unsigned char *)malloc((size_t)side * side * 3);
  if (!px) return;
  memset(px, 255, (size_t)side * side * 3);   // fundo claro, inclusive a margem
  for (y = 0; y < q.side; y++)
    for (x = 0; x < q.side; x++)
      if (qr_module(&q, x, y)) {
        size_t i = ((size_t)(y + LG_QR_MARGIN) * side + (x + LG_QR_MARGIN)) * 3;
        px[i] = px[i + 1] = px[i + 2] = 0;
      }

  if (!texQr) glGenTextures(1, &texQr);
  glBindTexture(GL_TEXTURE_2D, texQr);
  // NEAREST, not LINEAR: a module blurred into its neighbor is the fastest way
  // to make the symbol unreadable to a phone camera.
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, side, side, 0, GL_RGB, GL_UNSIGNED_BYTE, px);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  free(px);
  n = snprintf(qrOf, sizeof qrOf, "%s", text);
  (void)n;
}

void login_start(void) {
  animButton = 0.0f;
  pulse = 0.0f;
  // Request the code NOW, without waiting for OK: the person who just installed the app
  // has nothing to decide on this screen, and a "log in" button before the code
  // only adds a tap and a few seconds of waiting after it.
  if (!session_logged_in()) session_login_begin();
}

void login_event(const SDL_Event *e) {
  if (e->type != SDL_KEYDOWN) return;
  { SDL_Keycode k = e->key.keysym.sym;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      // OK only makes sense when there is something to redo. With the code on screen it
      // does nothing on purpose: restarting the flow here would swap the code the
      // person just typed on the phone.
      if (session_state() == SES_ERROR || session_state() == SES_LOGGED_OUT)
        session_login_begin();
    } }
}

void login_update(float dt, Uint32 now) {
  session_step((unsigned)now);
  animButton = anim_spring(animButton, 1.0f, dt, NV_SPRING_FOCUS);
  pulse += dt;
}

static void linePanel(TxtStyle est, const char *s, int r, int g, int b,
                        float y, float alpha) {
  TxtLine l = txt_line_cut(est, s, r, g, b, 255, LG_PANEL_W - 88.0f);
  txt_draw_alpha(l, LG_PANEL_X + (LG_PANEL_W - l.w) * 0.5f, y, alpha);
}

void login_draw(Uint32 now) {
  SesState st = session_state();
  GfxRect panel = { LG_PANEL_X, LG_PANEL_Y, LG_PANEL_W, LG_PANEL_H };
  const char *brand = extras_path_brand_name("best_nuvio");
  GLuint logo = tex_get_larg(brand, LG_BRAND_W);
  (void)now;

  { GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0.0f, 0.032f, 0.035f, 0.041f, 1.0f); }
  // The mark is the same as the profile picker's. The file has the symbol and NUVIO;
  // BEST takes the space above the wordmark, without creating another art in the package.
  if (logo) gfx_rect((GfxRect){ LG_BRAND_X, LG_BRAND_Y, LG_BRAND_W, LG_BRAND_H },
                     logo, GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, 1);
  txt_tracking(TXT_CAPTION, "BEST", 252, 249, 246,
               LG_BRAND_X + LG_BRAND_W * 0.355f, LG_BRAND_Y + 10.0f,
               1.0f, 22.0f);
  { TxtLine t = txt_line_cut(TXT_TITLE2, "Sign in with QR code",
                                 250, 250, 252, 255, 730.0f);
    txt_draw(t, LG_BRAND_X, 580.0f); }
  { TxtLine t = txt_line_cut(TXT_BODY,
                                 "Use your phone to sign in to Best Nuvio.",
                                 170, 173, 182, 255, 710.0f);
    txt_draw(t, LG_BRAND_X, 670.0f); }

  gfx_color(panel, 0.027f, 0.060f, 0.063f, 0.070f, 1.0f);
  gfx_ring(panel, 0.027f, 1.0f, 0.18f, 0.19f, 0.21f, 0.7f);
  linePanel(TXT_HEADLINE, "Connect your account", 248, 248, 250, 158.0f, 1.0f);

  if (!cloud_ready()) {
    // This case is a BUILD one, not the user's: the package shipped without the
    // server configuration. Saying "error logging in" would send the person to try
    // again forever against something that will never work.
    linePanel(TXT_HEADLINE, "This package was built without a server.",
                236, 108, 108, 430.0f, 1.0f);
    linePanel(TXT_BODY,
                "Whoever built the .ipk must supply the project URL and key.",
                176, 178, 186, 496.0f, 1.0f);
    return;
  }

  switch (st) {
    case SES_REQUESTING:
      linePanel(TXT_BODY, "Preparing the code…", 210, 212, 220, 430.0f, 1.0f);
      break;

    case SES_WAITING: {
      const char *url = session_url_login();
      const char *base = cloud_base_login();
      const char *code = session_code();
      linePanel(TXT_CAPTION, "Scan the QR code and approve on your phone.",
                  174, 177, 185, 218.0f, 1.0f);

      generateTexQr(url);
      if (texQr) {
        GfxRect frame = { LG_PANEL_X + (LG_PANEL_W - LG_QR_FRAME) * 0.5f,
                            280.0f, LG_QR_FRAME, LG_QR_FRAME };
        GfxRect r = { frame.x + 16.0f, frame.y + 16.0f,
                      LG_QR_SIDE, LG_QR_SIDE };
        gfx_color(frame, 0.06f, 1.0f, 1.0f, 1.0f, 1.0f);
        gfx_tex_aspect_current = 0.0f;   // 1:1, sem recorte
        gfx_rect(r, texQr, GFX_SNAP, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0, 1.0f);
      } else {
        linePanel(TXT_BODY, "could not draw the code",
                    236, 108, 108, 450.0f, 1.0f);
      }
      // The long code is what the server really accepts. The displayed URL
      // does not contain the QR's query, to stay legible on the TV.
      linePanel(TXT_CAPTION2, "Or open on your phone:",
                  153, 156, 165, 700.0f, 1.0f);
      if (base[0]) linePanel(TXT_BODY, base, 226, 228, 233, 730.0f, 1.0f);
      linePanel(TXT_CAPTION2, "Access code", 153, 156, 165, 777.0f, 1.0f);
      if (code[0]) linePanel(TXT_BODY, code, 244, 245, 249, 807.0f, 1.0f);

      // Sign of life. Without it the screen stays still for minutes and looks frozen
      // — and the person restarts the app in the middle of the login. Slow breathing (2s
      // cycle), not blinking: blinking on waiting text reads as an alert.
      { float a = 0.5f + 0.5f * sinf(pulse * 3.14159f);
        GfxRect wait_ms = { LG_PANEL_X + 36.0f, 872.0f,
                           LG_PANEL_W - 72.0f, 62.0f };
        gfx_color(wait_ms, 0.5f, 0.13f, 0.14f, 0.16f, 1.0f);
        linePanel(TXT_CAPTION, "Waiting for authorization…",
                    196, 199, 208, 890.0f, 0.72f + 0.25f * a); }
      break;
    }

    case SES_SWAPPING:
      linePanel(TXT_BODY, "Authorized. Signing in…", 210, 212, 220, 430.0f, 1.0f);
      break;

    case SES_LOGGED:
      linePanel(TXT_BODY, "Done.", 210, 212, 220, 430.0f, 1.0f);
      break;

    case SES_ERROR:
    case SES_LOGGED_OUT:
    default: {
      const char *msg = session_error();
      linePanel(TXT_BODY, msg[0] ? msg : "Could not reach the server.",
                  236, 108, 108, 424.0f, 1.0f);
      { GfxRect pill = { LG_PANEL_X + (LG_PANEL_W - LG_PILL_W) * 0.5f,
                         555.0f, LG_PILL_W, LG_PILL_H };
        TxtLine t;
        gfx_color(pill, NV_RADIUS_PILL, 1.0f, 1.0f, 1.0f, 0.92f * animButton);
        t = txt_line(TXT_BODY, "Try again", 24, 24, 26, 255);
        txt_draw_alpha(t, pill.x + (LG_PILL_W - t.w) * 0.5f,
                           pill.y + (LG_PILL_H - t.h) * 0.5f, animButton); }
      break;
    }
  }
}

int login_done(void) { return session_logged_in(); }
