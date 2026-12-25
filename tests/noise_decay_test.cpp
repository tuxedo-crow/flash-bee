#include <cassert>
#include <cstdio>
#include "noise_decay.h"

// Follows onNoiseHigh() / sensorDecay(): the chip reports noise whenever the floor is below `ambient`.
struct Sim {
  NoiseDecay d;
  uint8_t floor = 2;
  uint32_t last, start, now;
  int events = 0;
  explicit Sim(uint32_t t0) : last(t0), start(t0), now(t0) {}
  void run(uint32_t ms, uint8_t ambient) {
    for (uint32_t end = now + ms; now != end; now += 1000) {
      if (floor < ambient) { floor++; d.raised(); last = now; events++; }
      d.tick(now);
      if (now - last > d.wait(floor, 2)) {
        last = now;
        if (floor > 1) { floor--; d.lowered(floor, 2, now); }
      }
    }
  }
};

int main() {
  Sim hunt(UINT32_MAX - 3000000);                 // background just above step 1, across the millis rollover
  hunt.run(4 * 3600000, 2);
  assert(hunt.floor <= 2 && hunt.events >= 14 && hunt.events <= 20);    // a fixed 60 s timer gives about 230
  assert(hunt.d.probeWait == NF_PROBE_MAX);
  int huntEvents = hunt.events;

  hunt.run(NF_PROBE_MAX + 200000, 1);             // the place becomes quiet: the next try lasts, and the wait is short again
  assert(hunt.floor == 1 && hunt.d.probeWait == NF_DECAY_INTERVAL && !hunt.d.probing);

  hunt.run(10000, 7);                             // a noise burst clears at the normal rate, whatever the probe wait is
  assert(hunt.floor == 7);
  hunt.d.probeWait = NF_PROBE_MAX;
  hunt.run(5 * 62000, 1);
  assert(hunt.floor == 2);

  Sim quiet(0);
  quiet.run(120000, 1);
  assert(quiet.floor == 1 && quiet.events == 0);
  printf("ok: noise-floor decay (%d noise interrupts in 4 h at a borderline floor)\n", huntEvents);
}
