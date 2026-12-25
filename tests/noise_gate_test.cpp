#include <cassert>
#include <cstdio>
#include "noise_gate.h"

// Follows onNoiseHigh() / sensorDecay(): INT_NH at the maximum floor every `every` ms (0 = none) for `ms`.
struct Sim {
  bool fault = false;
  uint32_t lastMs = 0, now, clears = 0;
  explicit Sim(uint32_t t0) : now(t0) {}
  void run(uint32_t ms, uint32_t every) {
    for (uint32_t t = 0; t < ms; t += 1000) {
      now += 1000;
      if (every && t % every == 0) { lastMs = now; fault = true; }
      if (fault && noiseHoldDone(now, lastMs)) { fault = false; clears++; }
    }
  }
};

int main() {
  assert(!noiseHoldDone(NF_FAULT_HOLD - 1, 0) && noiseHoldDone(NF_FAULT_HOLD, 0));
  assert(!noiseHoldDone(5000, UINT32_MAX - 5000) && noiseHoldDone(NF_FAULT_HOLD, UINT32_MAX - 5000));

  Sim s(UINT32_MAX - 600000);                    // across the millis rollover
  s.run(3600000, 120000);                        // noise every 2 min for an hour
  assert(s.fault && s.clears == 0);
  uint32_t last = s.lastMs;
  s.run(NF_FAULT_HOLD, 0);                       // it stops
  assert(!s.fault && s.clears == 1 && s.now - last >= NF_FAULT_HOLD);

  for (uint8_t f = 0; f <= 4; f++) assert(noiseFilterMin(2, f, false) == 2);
  assert(noiseFilterMin(2, 5, false) == 3 && noiseFilterMin(2, 6, false) == 4 && noiseFilterMin(2, 7, false) == 5);
  for (uint8_t f = 1; f <= 7; f++) assert(noiseFilterMin(2, f, true) == 6);

  assert(strikeHeld(true, false));
  assert(!strikeHeld(true, true) && !strikeHeld(false, false) && !strikeHeld(false, true));
  // The dark screen lights once per spell of NOISE_WAKE_MS, across the millis rollover.
  NoiseWake w = {};
  uint32_t t0 = UINT32_MAX - 1000;
  auto tick = [&](uint32_t at, bool held, bool blocked, bool on, bool onMain) {
    return noiseWakeTick(w, held, blocked, on, onMain, t0 + at);
  };
  assert(!tick(0, true, false, false, true));
  assert(!tick(NOISE_WAKE_MS - 1, true, false, false, true));
  assert(tick(NOISE_WAKE_MS, true, false, false, false));                    // dark, whatever page
  assert(!tick(NOISE_WAKE_MS + 1, true, false, false, true));                // once
  assert(!tick(10 * NOISE_WAKE_MS, true, false, false, true));
  assert(!tick(10 * NOISE_WAKE_MS + 1, false, false, false, true));          // the spell ends
  t0 += 11 * NOISE_WAKE_MS;
  assert(!tick(0, true, false, false, true) && tick(NOISE_WAKE_MS, true, false, false, true));   // a new one

  w = {};                                                                    // blocked: not marked, so it comes later
  tick(0, true, false, false, true);
  assert(!tick(NOISE_WAKE_MS, true, true, false, true) && !w.shown);
  assert(tick(NOISE_WAKE_MS + 5, true, false, false, true));
  w = {};                                                                    // on with Main: seen, no wake later
  tick(0, true, false, false, true);
  assert(!tick(NOISE_WAKE_MS, true, false, true, true) && w.shown);
  assert(!tick(NOISE_WAKE_MS + 60000, true, false, false, true));
  w = {};                                                                    // on with another page: wait
  tick(0, true, false, false, true);
  assert(!tick(NOISE_WAKE_MS, true, false, true, false) && !w.shown);
  assert(tick(NOISE_WAKE_MS + 1, true, false, false, false));
  w = {};                                                                    // a pause starts the 10 minutes again
  tick(0, true, false, false, true);
  tick(NOISE_WAKE_MS - 1, false, false, false, true);
  assert(!tick(NOISE_WAKE_MS, true, false, false, true) && !tick(2 * NOISE_WAKE_MS - 1, true, false, false, true));
  assert(tick(2 * NOISE_WAKE_MS, true, false, false, true));
  printf("ok: noise gate\n");
}
