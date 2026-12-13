#include <cassert>
#include <cstdio>
#include "battcut.h"
#include "display_timing.h"

// A sustained burst cannot defer the three low-cell readings indefinitely. Follow the loop order:
// sensor, battery, then panel. Include 23 ms per panel fill and cross the 32-bit clock rollover.
static void burst() {
  StrikeFlash f;
  uint32_t start = UINT32_MAX - 15000, lastRead = start, nextStrike = 0;
  int pulses = 0, reads = 0;
  uint8_t low = 0;
  for (uint32_t t = 0; t < 33000 && low < BATT_CUT_READS; t += 5) {
    uint32_t now = start + t;
    if (t >= nextStrike) {
      f.request(now);
      nextStrike += 50;
    }
    if (now - lastRead >= BATT_READ_MS && f.quiet(now)) {
      assert(now - lastRead < BATT_READ_MS + 800);
      assert(now - f.endedMs >= FLASH_QUIET_MS);
      lastRead = now;
      ++reads;
      low = battCutRunsNext(low, 1700, 10);
    }
    if (f.active() && f.due(now)) {
      if (f.bright()) pulses++;
      if (f.step != StrikeFlash::RESTORE) t += 23;
      f.advance(start + t);
    }
  }
  assert(reads == 3 && low == BATT_CUT_READS && pulses > 2);
}

static void twoFlashes() {
  StrikeFlash f;
  uint32_t now = UINT32_MAX - 10;
  f.request(now);
  for (int i = 0; i < 4; ++i) {
    assert(f.active() && f.due(now) && f.bright() == (i % 2 == 0));
    f.advance(now);
    now += (i % 2 == 0) ? 35 : 20;
    assert(!f.due(now - 1) && !f.quiet(now));
    f.request(now); // must not restart the sequence
  }
  assert(f.step == StrikeFlash::RESTORE && f.due(now));
  f.advance(now);
  f.request(now + 499);
  assert(!f.active() && !f.quiet(now + 499));
  f.request(now + 500);
  assert(f.active() && f.quiet(now + 500));
}

static void rings() {
  unsigned long long pixels = 0;
  for (uint32_t now = 0; now < RING_PERIOD_MS; ++now) {
    int previous = outerRadius(now + RING_PERIOD_MS - 33);
    int r = ringBoxRadius(previous, outerRadius(now));
    for (int i = 0; i < 2; ++i) {
      assert(r > ringRadius(ringPhase(now + RING_PERIOD_MS - 33, i)));
      assert(r > ringRadius(ringPhase(now, i)));
    }
    assert(r <= 91);
    pixels += (2*r+1) * (2*r+1);
  }
  assert(pixels < 183ULL * 183 * RING_PERIOD_MS);
  printf("ring updates average %.0f pixels (fixed box was 33489)\n", (double)pixels / RING_PERIOD_MS);
}

int main() {
  twoFlashes();
  burst();
  rings();
  puts("ok: pulse timing, battery under load, ring coverage");
}
