#include <cassert>
#include <cstdio>
#include "signal_check.h"

// The chip reports noise every 150 ms while the floor is below `need` (measured: about 6 to 10 a second).
static uint32_t now, quietMs, deafMs;
static void run(SignalCheck& s, uint32_t ms, uint8_t need) {
  for (uint32_t i = 0; i < ms; i += 10, now += 10) {
    if (s.level < need) deafMs += 10; else quietMs += 10;
    if (s.level < need && now % 150 < 10) s.noise(now);
    s.tick(now);
    assert(s.level >= SIG_MIN && s.level <= SIG_MAX);
  }
}

int main() {
  for (uint8_t need = SIG_MIN; need <= SIG_OVER; need++) {
    SignalCheck s;
    now = UINT32_MAX - 2000;                       // across the millis rollover
    s.begin(now);
    assert(s.reading() == 0);
    run(s, 6000, need);
    assert(s.ready() && s.reading() == need);
    deafMs = quietMs = 0;
    run(s, 20000, need);
    assert(s.reading() == need);
    if (need <= SIG_MAX) assert(deafMs * 5 < quietMs);   // above the noise at least 5/6 of the time
  }
  SignalCheck s;                                   // moved from a bad spot to a good one, and back
  now = 5000; s.begin(now);
  run(s, 6000, 7); assert(s.reading() == 7);
  run(s, 11000, 1); assert(s.reading() == 1);
  run(s, 6000, 6); assert(s.reading() == 6);

  SignalCheck w;                                   // one noisy scan, then quiet ones: the worst of the last three counts
  now = 5000; w.begin(now);
  auto scan = [&](uint8_t need) {
    for (bool done = false; !done; now += 10) done = (w.level < need && now % 150 < 10 && w.noise(now)) || w.tick(now);
  };
  scan(5); assert(w.reading() == 0);
  scan(1); assert(w.reading() == 0);               // two scans are not enough
  scan(1); assert(w.reading() == 5);
  scan(1); assert(w.reading() == 1);

  s.begin(now);                                    // failed reads never look like a quiet spot
  for (int i = 0; i < 1000; i++, now += 10) { s.hold(now); s.tick(now); }
  assert(!s.ready());
  s.begin(now);                                    // an interrupt left over from the old level is ignored
  assert(!s.noise(now + SIG_SETTLE_MS - 1) && s.level == SIG_MIN);
  assert(signalRate(0) == SIGNAL_NONE && signalRate(2) == SIGNAL_GOOD && signalRate(3) == SIGNAL_FAIR &&
         signalRate(4) == SIGNAL_FAIR && signalRate(5) == SIGNAL_POOR && signalRate(SIG_OVER) == SIGNAL_POOR);
  puts("ok: signal check finds the quiet level, follows a move, ignores failed reads");
}
