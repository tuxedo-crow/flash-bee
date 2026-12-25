#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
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

// The pixels Seeed_GFX drawCircle() sets (TFT_eSPI.cpp), as offsets from the centre.
template <typename F> static void circle(int r, F set) {
  auto h = [&](int x, int y, int n) { while (n-- > 0) set(x++, y); };
  auto v = [&](int x, int y, int n) { while (n-- > 0) set(x, y++); };
  int f = 1 - r, dy = -2 * r, dx = 1, xs = -1, xe = 0;
  bool first = true;
  do {
    while (f < 0) { ++xe; f += (dx += 2); }
    f += (dy += 2);
    if (xe - xs > 1) {
      if (first) {
        int n = 2 * (xe - xs) - 1;
        h(-xe, r, n); h(-xe, -r, n); v(r, -xe, n); v(-r, -xe, n);
        first = false;
      } else {
        int n = xe - xs++;
        h(-xe, r, n); h(-xe, -r, n); h(xs, -r, n); h(xs, r, n);
        v(r, xs, n); v(r, -xe, n); v(-r, -xe, n); v(-r, xs, n);
      }
    } else {
      ++xs;
      set(-xe, r); set(-xe, -r); set(xs, -r); set(xs, r);
      set(r, xs); set(r, -xe); set(-r, -xe); set(-r, xs);
    }
    xs = xe;
  } while (xe < --r);
}

// The windows pushRings() sends for one ring.
template <typename F> static void windows(int prev, int cur, F send) {
  RingAnnulus a = ringAnnulus(prev, cur);
  for (int dy = -a.out; dy <= a.out; dy += RING_BAND) {
    int dy1 = dy + RING_BAND - 1 < a.out ? dy + RING_BAND - 1 : a.out;
    RingSpan s = ringSpan(a, dy, dy1);
    if (s.half < 0) continue;
    if (s.hole == 0) send(-s.half, s.half, dy, dy1);
    else { send(-s.half, -s.hole, dy, dy1); send(s.hole, s.half, dy, dy1); }
  }
}

static void rings() {
  for (int v = 0; v <= 255 * 255; ++v) { int r = isqrtFloor(v); assert(r * r <= v && (r + 1) * (r + 1) > v); }

  // Every pixel of the old and the new ring is sent, for any step a late frame can make. Nothing leaves the panel.
  static bool sent[240][240];
  for (int prev = 8; prev <= 90; ++prev) {
    for (int cur = prev; cur >= 8 && cur >= prev - 12; --cur) {
      memset(sent, 0, sizeof(sent));
      windows(prev, cur, [](int x0, int x1, int y0, int y1) {
        assert(x0 <= x1 && y0 <= y1 && x0 >= -120 && x1 < 118 && y0 >= -120 && y1 <= 92);
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) sent[y + 120][x + 120] = true;
      });
      for (int r : { prev, prev - 1, cur, cur - 1 })
        circle(r, [](int x, int y) { assert(sent[y + 120][x + 120]); });
    }
  }
  // Clearing the disc removes every ring pixel and the guide ring, and does not reach the gauge ticks (radius 104).
  for (int r = 7; r <= 90; ++r) circle(r, [](int x, int y) { assert(x * x + y * y <= RING_CLEAR_R * RING_CLEAR_R); });
  static_assert(RING_CLEAR_R < 103, "the disc must stay inside the gauge");

  unsigned long long pixels = 0, wins = 0;
  for (uint32_t now = 33; now < RING_PERIOD_MS + 33; ++now) {
    int p[2], c[2];
    for (int i = 0; i < 2; ++i) { p[i] = ringRadius(ringPhase(now - 33, i)); c[i] = ringRadius(ringPhase(now, i)); }
    if (c[0] > p[0] || c[1] > p[1]) { pixels += 183 * 183; ++wins; continue; }
    for (int i = 0; i < 2; ++i)
      windows(p[i], c[i], [&](int x0, int x1, int y0, int y1) { pixels += (x1 - x0 + 1) * (y1 - y0 + 1); ++wins; });
  }
  printf("ring updates average %.0f pixels in %.0f windows (square box: 21557 in 1)\n",
         (double)pixels / RING_PERIOD_MS, (double)wins / RING_PERIOD_MS);
  assert(pixels / RING_PERIOD_MS < 9000);
}

static void dimming() {
  assert(!shelterDim(true, false, SHELTER_DIM_MS - 1) && shelterDim(true, false, SHELTER_DIM_MS));
  assert(!shelterDim(false, false, UINT32_MAX) && !shelterDim(true, true, UINT32_MAX));
}

int main() {
  dimming();
  twoFlashes();
  burst();
  rings();
  puts("ok: pulse timing, battery under load, ring coverage");
}
