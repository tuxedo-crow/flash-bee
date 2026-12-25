#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <random>
#include <vector>
#include "confirm_gate.h"
#include "display_timing.h"

// Follows sensorStrike() / onRealStrike() / onUnconfirmedStrike() and the per-pass ageing in loop().
struct Sim {
  Stats s = {};
  ConfirmGate g = {};
  uint32_t now, lastActMs, scrMs = 300000;                  // lastActMs: last touch or strike
  bool screen = true;
  int promoted = 0;
  explicit Sim(uint32_t t0) : now(t0), lastActMs(t0) {}
  void pass() {
    ageCap(s, now);
    gateAge(g, now);
    clearTick(s, now);
    if (screen && screenTimedOut(scrMs, now - lastActMs, held())) screen = false;   // screenTick()
  }
  bool held() const { return screenHeld(stage() == ALERT_SHELTER, g.n); }
  void wait(uint32_t ms) {
    while (ms) {
      uint32_t step = ms < 1000 ? ms : 1000;
      now += step;
      ms -= step;
      pass();
    }
  }
  void off() { screen = false; }
  bool strike(uint8_t d) {
    bool confirmed = gateConfirms(g, s, now);
    if (confirmed) promoted = gatePromote(s, g, now);
    lastActMs = now;                                        // every used strike wakes the screen
    screen = true;
    addStrike(s, 1, d, now, confirmed);
    if (!confirmed) gateHold(g, 1, d, now);
    return confirmed;
  }
  AlertStage stage() const { return alertCompute(s, now); }
};

// A full list drops the second oldest: strikes at 0 to 6 s leave 0, 3, 4, 5 and 6 s, in order.
static void keepsWhich(uint32_t t0) {
  Sim m(t0);
  for (uint32_t i = 0; i <= 6; ++i) { m.now = t0 + i * 1000; assert(!m.strike(24)); }
  const uint32_t want[PEND_MAX] = {0, 3, 4, 5, 6};
  assert(m.g.n == PEND_MAX);
  for (int i = 0; i < PEND_MAX; ++i) assert(m.g.pend[i].t == t0 + want[i] * 1000);
}

// One strike starts nothing, screen on or off.
static void single(uint32_t t0) {
  for (bool screenOff : {false, true}) {
    Sim m(t0);
    m.wait(10000);
    if (screenOff) m.off();
    assert(!m.strike(1));
    assert(m.stage() == ALERT_ACTIVITY && !m.s.clearRunning && m.s.nearCount == 0 && m.g.n == 1);
    assert(m.s.strikeCount == 1 && m.s.lastDist == 1 && histCompute(m.s, m.now).anyN == 1);   // still shown
    m.wait(ALERT_WINDOW_MS);
    assert(m.stage() == ALERT_ACTIVITY && m.g.n == 1);
    m.wait(1);
    assert(m.stage() == ALERT_IDLE && m.g.n == 0 && !m.g.closeSeen);
  }
}

static void gap(uint32_t t0) {
  Sim m(t0);
  assert(!m.strike(1));
  m.wait(CONFIRM_GAP_MS - 1);
  assert(!m.strike(1) && m.stage() == ALERT_ACTIVITY && !m.s.clearRunning && m.g.n == 2);
  m.wait(1);                                               // counted from the oldest, not from the newest
  assert(m.strike(1) && m.promoted == 2 && m.stage() == ALERT_SHELTER);
  Sim n(t0);
  assert(!n.strike(1));
  n.wait(CONFIRM_GAP_MS);
  assert(n.strike(1) && n.promoted == 1 && n.stage() == ALERT_SHELTER);
  assert(CONFIRM_GAP_MS == 10000);
}

static void second(uint32_t t0) {
  for (uint8_t d : {(uint8_t)1, (uint8_t)24, (uint8_t)DIST_OOR, (uint8_t)DIST_UNKNOWN}) {
    Sim m(t0);
    m.wait(10000);
    m.off();
    m.strike(5);
    uint32_t first = m.now;
    m.wait(60000);
    assert(m.strike(d) && m.promoted == 1 && m.g.n == 0);
    assert(m.stage() == ALERT_SHELTER && m.s.clearRunning);
    assert(m.s.clearFromMs == (d == 1 ? m.now : first));         // from the close one's own time
  }
  // two far ones: believed, counted, but no countdown and no SHELTER
  Sim m(t0);
  m.strike(24);
  uint32_t first = m.now;
  m.wait(60000);
  assert(m.strike(27));
  assert(m.stage() == ALERT_ACTIVITY && !m.s.clearRunning && m.s.nearCount == 2 && m.s.nearMs[1] == first);
}

// A fast storm: nothing for the first 10 s, then SHELTER at the first strike after that.
static void rapid(uint32_t t0) {
  for (uint8_t d : {(uint8_t)1, (uint8_t)24}) {
    Sim m(t0);
    for (int i = 0; i < 10; ++i) {
      assert(!m.strike(d) && m.stage() == ALERT_ACTIVITY && !m.s.clearRunning && m.s.nearCount == 0);
      m.wait(1000);
    }
    assert(m.g.n == PEND_MAX && histCompute(m.s, m.now).nearN == 10);   // display count only: it starts nothing
    assert(m.strike(d) && m.promoted == PEND_MAX && m.stage() == ALERT_SHELTER);
    assert(m.s.clearRunning == (d == 1));
  }
}

// Promoted strikes leave the window by their own times.
static void ownTimes(uint32_t t0) {
  Sim f(t0);
  for (int i = 0; i < 4; ++i) { assert(!f.strike(24)); f.wait(1000); }
  f.wait(CONFIRM_GAP_MS - 4000);
  assert(f.strike(24) && f.promoted == 4 && f.stage() == ALERT_SHELTER && !f.s.clearRunning);   // five
  f.wait(ALERT_WINDOW_MS - CONFIRM_GAP_MS);                 // the oldest has just 15 min
  assert(f.stage() == ALERT_SHELTER);
  f.wait(1);
  assert(f.stage() == ALERT_ACTIVITY);
}

static void expired(uint32_t t0) {
  Sim m(t0);
  m.off();
  m.strike(1);
  m.wait(ALERT_WINDOW_MS + 1);
  assert(!m.strike(24) && m.g.n == 1 && !m.s.clearRunning);
  // still there at exactly 15 min
  Sim e(t0);
  e.strike(24);
  e.wait(ALERT_WINDOW_MS);
  assert(e.strike(24) && e.promoted == 1);
  // without a pass in between: an old one does not confirm
  Sim n(t0);
  n.strike(1);
  n.now += ALERT_WINDOW_MS + 1;
  assert(!gateConfirms(n.g, n.s, n.now));
  assert(!n.strike(24) && !n.s.clearRunning);
  // ... and a younger one behind it still does, without the old one
  Sim y(t0);
  y.strike(1);
  y.wait(5000);
  y.strike(24);
  y.now = t0 + ALERT_WINDOW_MS + 1;
  assert(y.strike(24) && y.promoted == 1 && !y.s.clearRunning);
}

static void believed(uint32_t t0) {
  Sim m(t0);
  assert(!m.strike(24));
  m.wait(CONFIRM_GAP_MS);
  assert(m.strike(24));                                    // far: no countdown, but believed
  m.off();
  m.wait(ALERT_WINDOW_MS);
  assert(m.strike(24) && m.g.n == 0);
  m.wait(ALERT_WINDOW_MS);                                 // counted from the newest confirmed strike, not from the first
  assert(m.strike(24) && m.g.n == 0);
  m.wait(ALERT_WINDOW_MS + 1);                             // 15 min with nothing confirmed
  assert(!m.strike(1) && m.stage() == ALERT_ACTIVITY);
  // ... also well inside the 15 min, not only at their end: the first close strike of a believed storm is SHELTER at once
  Sim f(t0);
  f.strike(24);
  f.wait(CONFIRM_GAP_MS);
  assert(f.strike(24) && !f.s.clearRunning);
  f.wait(300000);
  assert(f.strike(5) && f.stage() == ALERT_SHELTER);
  // the countdown alone keeps the storm believed after the 15 min
  Sim c(t0);
  c.strike(10);
  c.wait(CONFIRM_GAP_MS);
  assert(c.strike(10));
  c.wait(ALERT_WINDOW_MS + 60000);
  assert(c.s.clearRunning && c.strike(1) && c.s.clearFromMs == c.now && c.stage() == ALERT_SHELTER);
  c.wait(CLEAR_MS);
  assert(c.stage() == ALERT_IDLE && !c.strike(1));
}

// A short timeout and strikes minutes apart: the screen is held on while one waits.
static void shortTimeout(uint32_t t0) {
  Sim m(t0);
  m.scrMs = 30000;
  m.wait(60000);
  assert(!m.screen);
  assert(!m.strike(5) && m.stage() == ALERT_ACTIVITY);
  uint32_t first = m.now;
  m.wait(120000);
  assert(m.screen);
  assert(m.strike(5) && m.promoted == 1 && m.stage() == ALERT_SHELTER && m.s.nearMs[1] == first);
  // a single one: on for the 15 min window, dimmed after 3, then off; never SHELTER
  Sim n(t0);
  n.scrMs = 30000;
  n.wait(60000);
  n.strike(5);
  n.wait(SHELTER_DIM_MS);
  assert(n.screen && shelterDim(n.held(), false, n.now - n.lastActMs));
  n.wait(ALERT_WINDOW_MS - SHELTER_DIM_MS);
  assert(n.screen && n.g.n == 1 && n.stage() == ALERT_ACTIVITY);
  n.wait(1000);
  assert(!n.screen && n.g.n == 0 && n.stage() == ALERT_IDLE && !n.s.clearRunning);
  // NEVER stays on by itself
  assert(!screenTimedOut(0, UINT32_MAX, false));
}

// One recorded run of false strikes, all with the screen off under the old firmware (5 min timeout). Times in s.
// quietWhenOn: a strike that would now find the screen held on does not happen (the sensor is quiet then).
static int night(uint32_t t0, bool quietWhenOn) {
  struct { uint32_t s; uint8_t km; } strikes[] = {
    {6503, 1}, {8382, 1}, {10491, 1}, {12441, 1}, {14477, 1}, {16412, 1}, {18367, 17}, {18866, 1},
    {20903, 1}, {22806, 20}, {23108, 1}, {25081, 1}, {27023, 1}, {29312, 1}, {31299, 1} };
  Sim m(t0);
  uint32_t at = 0;
  int shelters = 0;
  for (const auto &k : strikes) {
    for (; at < k.s; ++at) m.wait(1000);
    if (quietWhenOn && m.screen) continue;
    if (m.strike(k.km)) {                                   // confirmed: only the two that follow within 15 min
      assert((k.s == 18866 || k.s == 23108) && m.promoted == 1 && m.stage() == ALERT_SHELTER);
      shelters++;
    } else assert(m.stage() == ALERT_ACTIVITY);
  }
  return shelters;
}

static void lastNight(uint32_t t0) {
  assert(night(t0, true) == 0);
  // the same times with the screen held on: 18367/18866 (499 s apart) and 22806/23108 (302 s) would be SHELTER
  assert(night(t0, false) == 2);
}

static void ringFull(uint32_t t0) {
  Sim m(t0);
  m.strike(24);
  m.wait(1000);
  m.strike(5);                                             // the only close one, the first to be dropped
  uint32_t close = m.now;
  for (int i = 0; i < PEND_MAX; ++i) { m.wait(1000); assert(!m.strike(24)); }
  assert(m.g.n == PEND_MAX && m.g.pend[0].t == t0 && m.g.pend[PEND_MAX - 1].t == m.now);   // the oldest stays
  for (int i = 1; i < PEND_MAX; ++i) assert(m.g.pend[i].t - t0 > m.g.pend[i - 1].t - t0);
  m.now = t0 + CONFIRM_GAP_MS;
  assert(m.strike(24) && m.promoted == PEND_MAX);
  assert(m.s.clearRunning && m.s.clearFromMs == close && m.stage() == ALERT_SHELTER);
  // that close time expires like any other
  Sim n(t0);
  n.strike(24);
  n.wait(1000);
  n.strike(5);
  for (int i = 0; i < PEND_MAX; ++i) { n.wait(1000); n.strike(24); }
  n.wait(ALERT_WINDOW_MS - PEND_MAX * 1000 + 1);           // the close one has just left
  assert(n.strike(24) && n.promoted > 0 && !n.s.clearRunning);
}

// Out-of-range strikes push others out of the full list, but the five of SHELTER still count every one that counts.
static void fiveCount(uint32_t t0) {
  Sim m(t0);
  for (int i = 0; i < 4; ++i) { assert(!m.strike(24)); m.wait(1000); }
  for (int i = 0; i < 2; ++i) { assert(!m.strike(DIST_OOR)); m.wait(1000); }
  m.wait(5000);
  assert(m.strike(24) && m.stage() == ALERT_SHELTER && !m.s.clearRunning);
}

// Random storms against a plain list of every strike: once one is believed, SHELTER is on exactly while a countdown runs
// or five strikes that count fall within 15 min.
static void randomStorms() {
  std::mt19937 rng(7);
  int believed = 0, five = 0;
  for (int run = 0; run < 400; ++run) {
    Sim m(rng());
    std::vector<uint32_t> near;
    for (int i = 0; i < 60; ++i) {
      m.wait(rng() % 4 ? rng() % 3000 : rng() % 200000);
      uint8_t d = rng() % 3 ? 24 : rng() % 2 ? DIST_OOR : rng() % 8 ? DIST_UNKNOWN : 5;
      if (d != DIST_OOR) near.push_back(m.now);
      if (!m.strike(d)) continue;
      believed++;
      int n = 0;
      for (uint32_t t : near) n += m.now - t <= ALERT_WINDOW_MS;
      assert((m.stage() == ALERT_SHELTER) == (m.s.clearRunning || n >= ALERT_SHELTER_N));
      if (!m.s.clearRunning && n >= ALERT_SHELTER_N) five++;
    }
  }
  assert(believed > 1000 && five > 100);
}

static void resetAndWrap() {
  Sim m(0);
  m.strike(24);
  m.wait(CONFIRM_GAP_MS);
  assert(m.strike(24));                                    // believed
  gateReset(m.g);
  m.s = {};
  assert(!m.strike(1) && m.g.n == 1);
  m.wait(CONFIRM_GAP_MS);
  gateReset(m.g);                                          // a waiting one is forgotten too
  assert(m.g.n == 0 && !m.g.nearN && !m.g.closeSeen && !m.g.confSeen);
  m.s = {};
  assert(!m.strike(24) && !m.s.clearRunning);
  // old entries do not come back after the wrap
  Sim o(0);
  o.strike(1);
  o.wait(ALERT_WINDOW_MS + 1);
  o.now = CONFIRM_GAP_MS + 100;
  o.pass();
  assert(o.g.n == 0 && !o.g.closeSeen && !o.g.confSeen && !o.strike(1));
  Sim c(0);
  c.strike(24);
  c.wait(CONFIRM_GAP_MS);
  assert(c.strike(24));
  c.wait(ALERT_WINDOW_MS + 1);
  c.now = 100;
  c.pass();
  assert(!c.g.confSeen && !gateConfirms(c.g, c.s, c.now));
}

int main() {
  // boot, and across the millis() rollover
  for (uint32_t t0 : {0U, UINT32_MAX - 20000U, UINT32_MAX - 1000000U}) {
    single(t0);
    gap(t0);
    second(t0);
    rapid(t0);
    ownTimes(t0);
    expired(t0);
    believed(t0);
    shortTimeout(t0);
    lastNight(t0);
    ringFull(t0);
    keepsWhich(t0);
    fiveCount(t0);
  }
  resetAndWrap();
  randomStorms();
  puts("ok: confirm gate");
}
