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

inline int outerRadius(uint32_t now) {
  // The earlier phase always has the larger radius.
  return ringRadius(now % (RING_PERIOD_MS / 2));
}

inline int ringBoxRadius(int previous, int current) {
  return 1 + (previous > current ? previous : current);  // include old pixels to erase and a 1 px margin
}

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
