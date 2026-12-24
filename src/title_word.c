#include "title_word.h"
#include "anim.h"
#include "film_light.h"
#include "text.h"
#include <SDL2/SDL.h>
#include <string.h>

#define ROUND  28.0f       // the corners of the player's words
#define PAD    24.0f
#define PLAY_X 92.0f       // where the words of the first one begin, after its ring
#define SIGN   26.0f
#define WORDS  16

typedef struct { char s[128]; int sign; float ink; } Said;
static struct { Said line[2]; Uint32 seen; } said[WORDS];

static float valueW(const char *s, int sign) {
  return (s[0] ? film_line(TXT_DK_SUB, s, 0).w : 0) + (sign ? SIGN + 10.0f : 0.0f);
}
float title_word_w(const TitleWord *w, int plays) {
  float one = (float)film_line(plays ? TXT_DK_TIME : TXT_DK_CARD, w->word, 0).w, two = valueW(w->value, w->sign);
  return (one > two ? one : two) + (plays ? PLAY_X + PAD + 6.0f : 2.0f * PAD);
}

// What a line says now, and how much of it is to be seen: the old text leaves first.
static void say(Said *l, const char *s, int sign, float ms, int still) {
  int same = l->sign == sign && !strcmp(l->s, s);
  if (still || (!same && (l->ink -= ms / 90.0f) <= 0.0f)) {
    SDL_strlcpy(l->s, s, sizeof l->s);
    l->sign = sign; l->ink = still ? 1.0f : 0.0f;
  } else if (same) l->ink = anim_clamp(l->ink + ms / 130.0f, 0.0f, 1.0f);
}

void title_word_draw(int id, const TitleWord *w, GfxRect r, float focus, float watched, float a, int still) {
  Uint32 now = SDL_GetTicks();
  Said *l;
  int plays = watched >= 0.0f;
  float ms, ink[3], x = r.x + (plays ? PLAY_X : PAD), f = anim_clamp(focus, 0.0f, 1.0f), alone;
  if (id < 0 || id >= WORDS) return;
  l = said[id].line;
  ms = (float)(now - said[id].seen);
  if (!said[id].seen || ms > 400.0f || anim_policy_reduced) still = 1;
  if (ms > 33.0f) ms = 33.0f;
  said[id].seen = now ? now : 1u;
  say(&l[0], w->word, 0, ms, still);
  say(&l[1], w->value, w->sign, ms, still);
  if (a <= 0.003f) return;

  if (plays) {     // the only one with a ground of its own at rest
    const float *deep = film_light(FILM_DEEP);
    float cx = r.x + 47.0f, cy = r.y + r.h * 0.5f, g = 26.0f;
    gfx_color(r, ROUND / r.h, deep[0], deep[1], deep[2], 0.55f * (1.0f - f) * a);
    gfx_color(r, ROUND / r.h, 1, 1, 1, 0.15f * (1.0f - f) * a);
    film_fill(r, ROUND, f, a);
    gfx_color((GfxRect){ cx - 33.0f, cy - 33.0f, 66.0f, 66.0f }, 0.5f, 0, 0, 0, f * a);
    if (watched > 0.0f) gfx_film_ring(cx, cy, 27.0f, watched, a);
    else gfx_film_eye(cx, cy, 28.0f, 0.0f, 1.0f, a);
    gfx_icon((GfxRect){ cx - g * 0.5f + 1.0f, cy - g * 0.5f, g, g }, "plr_play_fill", 1, 1, 1, a);
  } else film_fill(r, ROUND, f, a);

  // Without anything under it the word stands in the middle.
  alone = l[1].s[0] ? 0.0f : 16.0f;
  film_between(ink, FILM_WHITE, FILM_INK, f);
  film_ink_on(film_line(plays ? TXT_DK_TIME : TXT_DK_CARD, l[0].s, 0), x, r.y + 46.0f + alone, 42, ink, a * l[0].ink);
  if (l[1].sign) {
    float d = SIGN, y = r.y + 62.0f - d * 0.5f, k = a * l[1].ink;
    if (l[1].sign == WORD_READY) {
      gfx_color((GfxRect){ x, y, d, d }, 0.5f, 0.18f * (1 - .35f * f), 0.72f * (1 - .35f * f), 0.42f * (1 - .35f * f), k);
      gfx_icon((GfxRect){ x + 5.0f, y + 5.0f, d - 10.0f, d - 10.0f }, "check", 1, 1, 1, k);
    } else {
      film_between(ink, FILM_SOFT, FILM_INK, f);
      gfx_ring((GfxRect){ x + 2.0f, y + 2.0f, d - 4.0f, d - 4.0f }, 0.5f, 3.0f, ink[0], ink[1], ink[2], k);
    }
    x += d + 10.0f;
  }
  film_between(ink, film_light(FILM_LIT), FILM_INK, f);
  if (l[1].s[0]) film_ink_on(film_line(TXT_DK_SUB, l[1].s, 0), x, r.y + 79.0f, 34, ink, a * l[1].ink);
}
