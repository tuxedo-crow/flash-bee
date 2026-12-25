// Timing shared by the renderer, battery sampler and host tests.
#pragma once
#include <stdint.h>

#define RING_PERIOD_MS 2800U
#define FLASH_QUIET_MS 500U   // let the supply settle after a flash before sampling the cell

// Two contracting rings half a period apart. One frame time drives both drawing and SPI bounds.
inline uint32_t ringPhase(uint32_t now, unsigned i) {
  return (now % RING_PERIOD_MS + i * (RING_PERIOD_MS / 2)) % RING_PERIOD_MS;
}

inline int ringRadius(uint32_t phase) {
  return 90 - (int)(phase * 82 / RING_PERIOD_MS);
}

// -- Ring-only panel updates ----------------------------------------------------
// Between full pushes only the two rings move. Each one is 2 px wide (radii r and r - 1), so the pixels that change lie in
// the annulus that covers its old and new position. It is sent in bands of RING_BAND rows: one window across, or a left
// and a right window where the hole is wide enough to be worth a second window.
#define RING_BAND      4
#define RING_MIN_HOLE  12     // narrower holes are sent too: a panel window costs about as much as a few pixels
#define RING_CLEAR_R   91     // Main's moving area: everything the rings and the r = 90 guide ring can touch

inline int isqrtFloor(int v) {
  if (v <= 0) return 0;
  int r = 0;
  for (int bit = 128; bit; bit >>= 1) if ((r + bit) * (r + bit) <= v) r += bit;   // up to 255
  return r;
}

struct RingAnnulus { int in, out; };
// Radii that changed when a ring moved from `prev` to `cur`, with margin for the circle rasteriser.
inline RingAnnulus ringAnnulus(int prev, int cur) {
  int lo = prev < cur ? prev : cur, hi = prev < cur ? cur : prev;
  return { lo > 3 ? lo - 3 : 0, hi + 2 };
}

// Rows dy0..dy1 (relative to the centre) of an annulus: every pixel with in <= distance <= out has
// hole <= |dx| <= half. half < 0: the band misses the annulus. hole == 0: send one window -half..half.
struct RingSpan { int half, hole; };
inline RingSpan ringSpan(RingAnnulus a, int dy0, int dy1) {
  int m0 = dy0 < 0 ? -dy0 : dy0, m1 = dy1 < 0 ? -dy1 : dy1;
  int nearY = (dy0 <= 0 && dy1 >= 0) ? 0 : (m0 < m1 ? m0 : m1);
  int farY = m0 > m1 ? m0 : m1;
  if (nearY > a.out) return { -1, 0 };
  RingSpan s = { isqrtFloor(a.out * a.out - nearY * nearY), farY >= a.in ? 0 : isqrtFloor(a.in * a.in - farY * farY) };
  if (2 * s.hole - 1 < RING_MIN_HOLE) s.hole = 0;
  return s;
}

// SHELTER keeps the screen on for 30 min or more, and so do unconfirmed strikes (confirm_gate.h) until they are confirmed
// or leave the 15 min window: the waiting strike stays in view whatever the screen-off time. screenHeld() feeds both below.
inline bool screenHeld(bool shelter, bool pending) { return shelter || pending; }
// scrMs 0 = NEVER. The other holds (ALL CLEAR banner, finger down, flash-to-bang) are screenTick()'s own.
inline bool screenTimedOut(uint32_t scrMs, uint32_t idleMs, bool held) { return scrMs && !held && idleMs >= scrMs; }

// While held: after this long without a touch or a strike the backlight drops to LOW;
// the next touch or strike brings the chosen brightness back. A screen-off time of NEVER means "stay bright" too.
#define SHELTER_DIM_MS 180000UL
inline bool shelterDim(bool held, bool scrNever, uint32_t idleMs) { return held && !scrNever && idleMs >= SHELTER_DIM_MS; }

// Two pulses, one panel write per step. Strike processing continues while the panel holds each colour.
// Leave a quiet interval between sequences even under a continuous burst, so battTick can always sample.
struct StrikeFlash {
  enum Step : uint8_t { IDLE, FIRST, GAP, SECOND, BLACK, RESTORE };
  Step step = IDLE;
  uint32_t dueMs = 0;
  uint32_t endedMs = 0;

  bool active() const { return step != IDLE; }
  bool due(uint32_t now) const { return (int32_t)(now - dueMs) >= 0; }
  bool quiet(uint32_t now) const {
    // The first fill happens in drawUI, after this pass's battery check.
    return (step == IDLE || step == FIRST) && now - endedMs >= FLASH_QUIET_MS;
  }
  void request(uint32_t now) {
    if (!active() && quiet(now)) {
      step = FIRST;
      dueMs = now;
    }
  }
  bool bright() const { return step == FIRST || step == SECOND; }
  void advance(uint32_t now) {
    if (step == RESTORE) {
      endedMs = now;
      step = IDLE;
    } else {
      dueMs = now + (bright() ? 35 : 20);
      step = Step(step + 1);
    }
  }
};
