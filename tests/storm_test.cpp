// Exercise the same code that receives real and demo strikes. No Arduino dependencies.
#include <cassert>
#include <cstdio>
#include <deque>
#include <random>
#include "storm.h"

static void alerts() {
  Stats s = {};
  assert(alertCompute(s, 0) == ALERT_IDLE);
  addStrike(s, 0, DIST_OOR, 0);
  assert(alertCompute(s, 0) == ALERT_ACTIVITY);
  for (int i = 1; i <= 4; ++i) addStrike(s, i, 17, i * 1000);
  assert(alertCompute(s, 4000) == ALERT_ACTIVITY);
  addStrike(s, 0x1FFFFF, DIST_UNKNOWN, 5000);
  assert(!s.clearRunning && alertCompute(s, 5000) == ALERT_SHELTER);
  auto h = histCompute(s, 5000);
  assert(h.anyN == 6 && h.nearN == 5 && h.rangeN == 4 && !h.capped);
  assert(srE(s.hist[5]) == 0x1FFFFF && srD(s.hist[5]) == DIST_UNKNOWN);

  // Even a full ring of out-of-range reports must not dismiss SHELTER.
  for (int i = 0; i < HIST_MAX; ++i) addStrike(s, 11, DIST_OOR, 6000 + i * 1000);
  h = histCompute(s, 270000);
  assert(h.capped && h.anyN == HIST_MAX && h.nearN == 5 && h.rangeN == 4);
  assert(h.trend == TREND_NONE);  // timestamps retained for alerts do not supply distance samples
  assert(histCompute(s, 901001).rangeN == 3);
  assert(s.binCnt[0] == HIST_MAX + 6 && s.strikeCount == HIST_MAX + 6);
  assert(alertCompute(s, 270000) == ALERT_SHELTER);
  assert(alertCompute(s, 901000) == ALERT_SHELTER);
  assert(alertCompute(s, 901001) == ALERT_ACTIVITY);
  addStrike(s, 22, 24, 901002);
  assert(alertCompute(s, 901002) == ALERT_SHELTER);
  assert(histCompute(s, 901002).rangeN == 4);  // the newest is also in the chart
  ageCap(s, 902001);
  assert(alertCompute(s, 902001) == ALERT_ACTIVITY);
  ageCap(s, 1801003);
  assert(alertCompute(s, 1801003) == ALERT_IDLE);
  ageCap(s, 5000000);
  binsAdvance(s, 5000000);
  assert(!s.nearCount && !s.histCount);
  for (auto count : s.binCnt) assert(count == 0);
}

// Which 5-min bin holds a strike, and when it is cleared. A chart of 60 min needs 12 whole bins and the current one.
static void bins() {
  for (uint32_t start : {0u, UINT32_MAX - 300000u}) {
    auto at = [](const Stats& s, int back) { return s.binCnt[(s.binHead + BIN_COUNT - back) % BIN_COUNT]; };
    Stats s = {};
    addStrike(s, 1, 20, start);
    addStrike(s, 1, 20, start + BIN_MS - 1);
    assert(at(s, 0) == 2);
    addStrike(s, 1, 20, start + BIN_MS);
    assert(at(s, 0) == 1 && at(s, 1) == 2);
    binsAdvance(s, start + BIN_MS * (BIN_COUNT - 1) + BIN_MS - 1);      // the last moment of the oldest bin
    assert(at(s, BIN_COUNT - 1) == 2 && at(s, BIN_COUNT - 2) == 1);
    binsAdvance(s, start + BIN_MS * BIN_COUNT);
    assert(at(s, BIN_COUNT - 1) == 1 && at(s, 0) == 0);                 // the first bin is gone, its slot is empty
    int sum = 0;
    for (auto c : s.binCnt) sum += c;
    assert(sum == 1 && BIN_MS * (BIN_COUNT - 1) >= CHART_MS);
    uint32_t late = start + 3 * CHART_MS;                               // the first strike after hours of quiet
    addStrike(s, 1, 20, late);
    binsAdvance(s, late + 1000);
    assert(at(s, 0) == 1);
  }
}

static void overflowCounts() {
  // Reproduce the C3 bench sequence, including reports that share a timestamp.
  Stats s = {};
  uint32_t start = UINT32_MAX - 20;
  for (int i = 0; i < 5; ++i) addStrike(s, 1, 20, start);
  for (int i = 1; i <= HIST_MAX; ++i) {
    addStrike(s, 2, DIST_OOR, start + i);
    auto h = histCompute(s, start + i);
    assert(h.rangeN == 5 && h.nearN == 5);
  }
  for (int i = 1; i <= 5; ++i) {
    addStrike(s, 3, DIST_UNKNOWN, start + HIST_MAX + i);
    auto h = histCompute(s, start + HIST_MAX + i);
    assert(h.rangeN == 5 - i && h.nearN == 5);
  }
  assert(histCompute(s, start + ALERT_WINDOW_MS + HIST_MAX + 2).nearN == 4);
}

static void countdownAndWrap() {
  Stats s = {}, demo = {};
  uint32_t first = UINT32_MAX - 2000;
  addStrike(s, 1, 14, first);
  addStrike(s, 2, DIST_UNKNOWN, first + 1000);
  addStrike(s, 3, DIST_OOR, first + 1500);
  assert(s.clearFromMs == first && s.clearRunning);
  addStrike(s, 4, 1, 500);
  assert(s.clearFromMs == 500 && !s.clearDoneShow);
  addStrike(demo, 5, 6, 750);
  assert(s.strikeCount == 4 && s.clearFromMs == 500 && demo.clearRunning);
  assert(!clearTick(s, 1800499) && alertCompute(s, 1800499) == ALERT_SHELTER);
  assert(clearTick(s, 1800500) && alertCompute(s, 1800500) == ALERT_IDLE);
  assert(!clearTick(s, 1860499) && s.clearDoneShow);
  assert(!clearTick(s, 1860500) && !s.clearDoneShow);
  ageCap(s, 0x70000000);
  ageCap(s, 0xE0000000);
  ageCap(s, 501);
  assert(alertCompute(s, 501) == ALERT_IDLE);
  demo = {};
  assert(alertCompute(demo, 501) == ALERT_IDLE);
}

static void trends() {
  Stats s = {};
  uint32_t start = UINT32_MAX - 100000;
  addStrike(s, 1, 17, start);
  addStrike(s, 2, DIST_OOR, start + 1);
  addStrike(s, 3, 24, start + 60000);
  addStrike(s, 4, DIST_UNKNOWN, start + 90000);
  assert(histCompute(s, start + 120000).trend == TREND_NONE);
  addStrike(s, 5, 14, start + 120000); // exactly -3 km over two minutes
  assert(histCompute(s, start + 120000).trend == TREND_APPROACH);
  assert(histCompute(s, start + 600000).trend == TREND_APPROACH);
  assert(histCompute(s, start + 600001).trend == TREND_NONE);
  assert(histCompute(s, start + 900001).rangeN == 2);
  s = {};
  addStrike(s, 1, 14, 0);
  addStrike(s, 1, 20, 60000);
  addStrike(s, 1, 17, 119999);
  assert(histCompute(s, 119999).trend == TREND_NONE);
  addStrike(s, 1, 14, 120000);
  assert(histCompute(s, 120000).trend == TREND_STEADY);
  s = {};
  for (int i = 0; i < HIST_MAX; ++i) addStrike(s, 0, i < HIST_MAX/2 ? 17 : 20, i < HIST_MAX/2 ? 0 : 600000);
  assert(histCompute(s, 600000).trend == TREND_AWAY);
}

// Compare the bounded firmware history against an unbounded 15-minute window on a 64-bit clock.
// Alternate dense runs of mostly out-of-range reports with sparse periods that expire the alerts.
static void compareReference() {
  struct Report { uint64_t time; int distance; };
  std::deque<Report> window;
  std::mt19937 rng(189);
  Stats s = {};
  uint64_t now = UINT32_MAX - 33333ULL, clearUntil = 0;
  unsigned fits = 0;
  for (int step = 0; step < 100000; ++step) {
    now += step % 2000 < 1500 ? rng() % 1700 : rng() % 200000;
    uint32_t clock = (uint32_t)now;
    if (rng() % 3) {
      int d = rng() % 10 < 7 && step % 4000 < 2000 ? 63 : rng() % 64;
      addStrike(s, rng() & 0x1FFFFF, d, clock);
      window.push_back({now, d});
      if (d >= 1 && d <= 16) clearUntil = now + 1800000;
    }
    clearTick(s, clock);
    ageCap(s, clock);
    while (!window.empty() && now - window.front().time > 900000) window.pop_front();
    int eligible = 0, counted = 0, known = 0, n = 0;
    long double sx = 0, sy = 0, sxx = 0, sxy = 0, first = 0, last = 0;
    for (size_t i = 0; i < window.size(); ++i) {
      const auto &r = window[i];
      if (r.distance != 63) {
        ++eligible;
        if (window.size() - i <= 256) {
          ++counted;
          if (r.distance != 0) ++known;
        }
      }
      // Fit the trend from the last 256 reports using a separate floating-point calculation.
      if (window.size() - i > 256 || now - r.time > 600000 || r.distance == 0 || r.distance == 63) continue;
      long double x = 600000 - (now - r.time), y = r.distance;
      if (n == 0) first = x;
      last = x;
      ++n;
      sx += x;
      sy += y;
      sxx += x * x;
      sxy += x * y;
    }
    auto alert = now < clearUntil || eligible >= 5 ? ALERT_SHELTER : window.empty() ? ALERT_IDLE : ALERT_ACTIVITY;
    assert(alertCompute(s, clock) == alert);
    auto h = histCompute(s, clock);
    assert(h.anyN == int(window.size() > 256 ? 256 : window.size()));
    // The last five qualifying events survive even if the chart no longer has them.
    for (size_t i = 256; counted < 5 && i < window.size(); ++i) {
      int d = window[window.size() - 1 - i].distance;
      if (d == 63) continue;
      ++counted;
      if (d != 0) ++known;
    }
    assert(h.nearN == counted && h.rangeN == known);
    Trend expected = TREND_NONE;
    if (n >= 3 && last - first >= 120000) {
      ++fits;
      long double delta = (sxy - sx * sy / n) / (sxx - sx * sx / n) * (last - first);
      expected = delta <= -3 + 1e-10 ? TREND_APPROACH : delta >= 3 - 1e-10 ? TREND_AWAY : TREND_STEADY;
    }
    assert(h.trend == expected);
  }
  printf("100000 time steps and %u trend fits matched reference\n", fits);
}

int main() {
  alerts();
  bins();
  overflowCounts();
  countdownAndWrap();
  trends();
  compareReference();
  puts("ok: alerts, bins, history overflow, countdown, rollover, trend");
}
