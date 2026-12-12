// Critically damped spring animation, per property.
//
// Why a spring and not a fixed-duration easing: on the D-pad the target changes mid-
// movement (the user holds the key), and a tween with a duration has to be
// restarted at every change — which produces the typical "hiccup". The spring just chases
// the new target from the current position, with no discontinuity.
#ifndef NV_ANIM_H
#define NV_ANIM_H
#include <math.h>

// REDUCED ANIMATIONS POLICY, in one place.
//
// Half the screens (search, library, detail, menu, player, guide, notices...)
// called anim_spring without ever asking about the setting — turning on "Reduzidas" changed
// nothing on them, and the accessibility setting only held for the home. Here the
// primitive itself obeys: with the flag on, spring and ramp go STRAIGHT to the
// target. Whoever already tested the setting at the call keeps working the same.
//
// What turns it on is the router (app_update), once per frame, from
// settings_animations_reduced(). And it is `weak` so the header keeps working without a .c:
// the tests link subsets of src/ and the symbol cannot be missing in any of them.
__attribute__((weak)) int anim_policy_reduced = 0;

// Framerate independent: uses exp(-k*dt), not a fixed step per frame.
static inline float anim_spring(float current, float target, float dt, float stiffness) {
  if (anim_policy_reduced) return target;
  return current + (target - current) * (1.0f - expf(-stiffness * dt));
}
static inline float anim_clamp(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}
static inline float anim_mix(float a, float b, float t) { return a + (b - a) * t; }

// SECOND-ORDER, CRITICALLY DAMPED SPRING (position + velocity).
//
// WHY IT EXISTS, alongside the one above. MEASURED on the reference (device
// video, timestamped frames, RIGHT key on the "Continuar
// assistindo" row): the focus ring jumps to the new card in ONE frame and it is the
// ROW that slides one card step underneath it. The slide reaches
// half the way in ~180 ms, 83% in ~215 ms, and then decays like an
// exponential of k ~= 12.5 /s until settling at around 450 ms.
//
// That is: it starts SLOWLY, accelerates, and ends with an exponential tail. The
// first-order `anim_spring` does the opposite — it starts at MAXIMUM speed
// and only decelerates. Tuned to hit the middle (k=4.8) it would still be at
// 89% at 470 ms, where the reference is already at 99%; tuned to hit the
// tail (k=12.5) it crosses the half at 55 ms instead of 180. No single k
// will do, because the shape is another.
//
// The critically damped one has exactly that shape: p(t) = 1-(1+wt)e^-wt.
// Initial velocity zero (soft start), tail e^-wt (the measured k) and ZERO
// overshoot — not "passes the point and comes back", which is the defect the raw spring
// has on a big block. And, like the first-order one, it CHASES the target: if the
// key stays pressed and the target changes mid-flight, there is nothing to restart.
//
// `v` is the velocity, kept by the caller along with the position. `w` is the
// frequency in rad/s and is worth the k of the measured tail.
static inline float anim_spring2(float *v, float current, float target, float dt, float w) {
  // A lost frame (hidden tab, long decode) must not become a
  // giant step. The closed form avoids the semi-implicit Euler's overshoot and
  // stays retargetable when the D-pad changes the target during the movement.
  if (anim_policy_reduced) { *v = 0.0f; return target; }
  if (dt <= 0.0f || w <= 0.0f) return current;
  if (dt > 0.05f) dt = 0.05f;
  if ((target - current) * (*v) < 0.0f) *v = 0.0f;
  float x = current - target;
  float e = expf(-w * dt);
  float c = (*v + w * x) * dt;
  float new_one = target + (x + c) * e;
  float nv = (*v - w * c) * e;
  if ((target > current && new_one > target) || (target < current && new_one < target)) {
    new_one = target;
    nv = 0.0f;
  }
  *v = nv;
  return new_one;
}

// Reduced motion is a policy, not a detail of each screen.
static inline float anim_reduced(float current, float target, int reduced) {
  return reduced ? target : current;
}
static inline float anim_spring2_reduced(float *v, float current, float target,
                                        float dt, float w, int reduced) {
  if (reduced) { *v = 0.0f; return target; }
  return anim_spring2(v, current, target, dt, w);
}

// Symmetric acceleration and deceleration, for animation with its own clock.
static inline float anim_smooth(float t) {
  t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
  return t * t * (3.0f - 2.0f * t);
}

// Progress 0..1 with its OWN CLOCK: advances `dt` seconds towards `alvo`
// spending `ms` over the whole path. Used where the time has to match a
// measurement (the menu's veil), and not just "settle quickly".
static inline float anim_ramp(float p, float target, float dt, float ms) {
  if (anim_policy_reduced) return target;
  float step = dt * (1000.0f / ms);
  if (target > p) { p += step; if (p > target) p = target; }
  else          { p -= step; if (p < target) p = target; }
  return p;
}

#endif
