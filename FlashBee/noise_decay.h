// Noise-floor decay timing. No Arduino dependency: tests/noise_decay_test.cpp compiles this file.
// The floor may go one step below its default when it is quiet. Where the background is always just above that step, the
// chip answers with INT_NH within seconds, the floor goes back up, and with a fixed 60 s timer that repeats for ever.
// So a step below the default that does not last doubles the wait before the next try, up to NF_PROBE_MAX.
// Steps at or above the default always use NF_DECAY_INTERVAL. How long a noise fault lasts is in noise_gate.h.
#pragma once
#include <stdint.h>

#define NF_DECAY_INTERVAL 60000UL        // quiet time before lowering the noise floor
#define NF_PROBE_MAX      960000UL       // longest wait before trying a step below the default again (16 min)

struct NoiseDecay {
  uint32_t probeWait = NF_DECAY_INTERVAL;
  uint32_t loweredMs = 0;
  bool probing = false;                  // the floor is below the default, and that step has not lasted yet

  void reset() { probeWait = NF_DECAY_INTERVAL; probing = false; }
  // Quiet time needed before the next step down from `floor`.
  uint32_t wait(uint8_t floor, uint8_t dflt) const { return floor <= dflt ? probeWait : NF_DECAY_INTERVAL; }
  void lowered(uint8_t newFloor, uint8_t dflt, uint32_t now) {
    probing = newFloor < dflt;
    loweredMs = now;
  }
  void raised() {
    if (probing) probeWait = probeWait >= NF_PROBE_MAX / 2 ? NF_PROBE_MAX : probeWait * 2;
    probing = false;
  }
  // Every sensor tick: a step that lasted the normal interval was right, so later tries are quick again.
  void tick(uint32_t now) {
    if (probing && now - loweredMs >= NF_DECAY_INTERVAL) reset();
  }
};
