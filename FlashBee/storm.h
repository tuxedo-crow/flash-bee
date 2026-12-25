// Flash Bee storm history, countdown and alert rules. Shared with the host tests.
#pragma once
#include <stdint.h>
#include <string.h>

// -- Storm tracking ------------------------------------------------------
#define STALE_MS          900000UL       // AS3935 purges its distance statistics after 15 min
#define HIST_MAX          256            // all strikes (in-range and out-of-range), newest last
#define TREND_MIN_STRIKES 3
#define TREND_MIN_SPAN_MS 120000UL       // window must span at least 2 min
#define TREND_DELTA_KM    3
#define TREND_WINDOW_MS 600000UL  // trend uses in-range strikes from the last 10 min
#define DIST_OOR          0x3F           // AS3935 "out of range" distance code
#define DIST_UNKNOWN      0x00           // code 0 is not in the datasheet: a strike with no usable distance

// Storm chart: 60 min of dots, strike counts in 5-min bins (bins are exact even if hist overflows)
#define CHART_MS          3600000UL
#define BIN_MS            300000UL
#define BIN_COUNT         13             // 12 whole bins and the current one: together they always reach back 60 min

// 30-30 rule all-clear: any strike at <= 10 mi (16 km) restarts a 30-min countdown
#define CLEAR_KM          16
#define CLEAR_MS          1800000UL
#define CLEAR_SHOW_MS     60000UL        // "ALL CLEAR" stays up this long after the countdown ends

// Records: a storm is a run of strikes with gaps under 30 min
#define STORM_GAP_MS      1800000UL

// -- Two-stage alert (computed from the shown Stats) ----------------------------
#define ALERT_WINDOW_MS    STALE_MS      // strike window: the last 15 min
#define ALERT_SHELTER_N    5             // this many strikes (out-of-range ones excluded) in the window = SHELTER
#define ALERT_BLINK_MS     500UL         // SHELTER colour flips every 500 ms = 1 Hz

#define MAX_TICKS 20
// One strike: t = millis(); ed packs the energy (bits 20:0, 0..2097151) and the distance code (bits 26:21, 0..0x3F).
struct StrikeRec { uint32_t t; uint32_t ed; };
static_assert(sizeof(StrikeRec) == 8, "StrikeRec must stay 8 bytes (two Stats x 256 entries)");
static inline uint32_t srE(const StrikeRec& r) { return r.ed & 0x1FFFFF; }
static inline uint8_t srD(const StrikeRec& r) { return (uint8_t)((r.ed >> 21) & 0x3F); }
static inline uint32_t srPack(uint32_t e, uint8_t d) { return (e & 0x1FFFFF) | ((uint32_t)(d & 0x3F) << 21); }

// One instance for real data, one for the demo.
struct Stats {
  int strikeCount;
  uint32_t maxEnergy;
  uint32_t lastEnergy;
  uint8_t lastDist;
  uint32_t lastStrikeMs;
  uint32_t tickEnergy[MAX_TICKS];      // ticker ring
  int tickHead;
  int tickCount;
  StrikeRec hist[HIST_MAX];            // every strike; d == DIST_OOR for out-of-range
  int histHead;
  int histCount;
  // Last five qualifying reports, newest first. Out-of-range traffic can overwrite the entire chart.
  uint32_t nearMs[ALERT_SHELTER_N];
  bool nearKnown[ALERT_SHELTER_N];     // unknown distances count for SHELTER only
  uint8_t nearCount;
  uint16_t binCnt[BIN_COUNT];          // strikes per 5-min bin (ring), binHead = current bin
  int binHead;
  uint32_t binStartMs;                 // start of the current bin
  bool binInit;
  bool clearRunning;                   // 30-min all-clear countdown
  uint32_t clearFromMs;                // last close strike
  bool clearDoneShow;                  // "ALL CLEAR" banner
  uint32_t clearDoneMs;
  uint32_t demoNextStrike;             // demo random-walk state
  int demoKm;                          // random-walk position
  int demoDir;                         // -1 approaching, +1 moving away
};
enum AlertStage : uint8_t { ALERT_IDLE, ALERT_ACTIVITY, ALERT_SHELTER };

enum Trend { TREND_NONE, TREND_APPROACH, TREND_AWAY, TREND_STEADY };

// Counts and trend for display and logging. Alert decisions never need to scan the chart.
struct HistSummary {
  int anyN;        // strikes of any kind in the last ALERT_WINDOW_MS (unknown distance counts)
  int nearN;       // the same without the out-of-range ones
  int rangeN;      // in-range strikes with a known distance in the last STALE_MS
  bool capped;     // the history is full and its oldest entry is still inside the window: counts may be short
  Trend trend;     // least-squares trend over the last TREND_WINDOW_MS
};
#define HIST_CACHE_MS 250UL             // a cached HistSummary is recomputed after this long
struct HistCache { HistSummary h; uint32_t at; int head, count, strikes; bool valid; };

// Advance the 5-min bin ring to the bin that contains `now` (wrap-safe: differences only).
inline void binsAdvance(Stats &S, uint32_t now) {
  if (!S.binInit) {
    memset(S.binCnt, 0, sizeof(S.binCnt));
    S.binHead = 0;
    S.binStartMs = now;
    S.binInit = true;
    return;
  }
  if (now - S.binStartMs >= BIN_MS * BIN_COUNT) {     // long gap: everything is old
    memset(S.binCnt, 0, sizeof(S.binCnt));
    S.binStartMs = now;
    return;
  }
  while (now - S.binStartMs >= BIN_MS) {
    S.binHead = (S.binHead + 1) % BIN_COUNT;
    S.binCnt[S.binHead] = 0;
    S.binStartMs += BIN_MS;
  }
}

// millis() wraps after 49.7 days, which would make old strikes look recent. Every pass: drop history older
// than the longest window (CHART_MS) and cap the age of the last strike at 2^30 ms (12 days), far over STALE_MS.
inline void ageCap(Stats &S, uint32_t now) {
  while (S.nearCount && now - S.nearMs[S.nearCount - 1] > ALERT_WINDOW_MS) S.nearCount--;
  while (S.histCount > 0) {
    int idx = (S.histHead - S.histCount + HIST_MAX) % HIST_MAX;      // oldest
    if (now - S.hist[idx].t <= CHART_MS) break;
    S.histCount--;
  }
  if (now - S.lastStrikeMs > 0x40000000UL) S.lastStrikeMs = now - 0x40000000UL;
}

inline bool isCloseStrike(uint8_t d) {
  return d != DIST_UNKNOWN && d <= CLEAR_KM;
}

// Start the 30-30 countdown from a close strike at time t. It never moves back to an older one.
inline void startCountdown(Stats &S, uint32_t t) {
  if (S.clearRunning && (int32_t)(t - S.clearFromMs) < 0) return;
  S.clearRunning = true;
  S.clearFromMs = t;
  S.clearDoneShow = false;
}

// One more strike at time t towards the five of SHELTER. Call in time order.
inline void nearStrike(Stats &S, bool known, uint32_t t) {
  if (S.nearCount < ALERT_SHELTER_N) S.nearCount++;
  for (int i = S.nearCount - 1; i > 0; --i) {
    S.nearMs[i] = S.nearMs[i - 1];
    S.nearKnown[i] = S.nearKnown[i - 1];
  }
  S.nearMs[0] = t;
  S.nearKnown[0] = known;
}

// The alert side of one strike at time t: the five-strike list and the countdown. Call in time order.
inline void alertStrike(Stats &S, uint8_t d, uint32_t t) {
  if (d == DIST_OOR) return;  // unknown counts towards the five, but cannot start the distance countdown
  nearStrike(S, d != DIST_UNKNOWN, t);
  if (isCloseStrike(d)) startCountdown(S, t);
}

// confirmed = false (confirm_gate.h): shown in the history and as ACTIVITY, but no part of SHELTER.
inline void addStrike(Stats &S, uint32_t e, uint8_t d, uint32_t now, bool confirmed = true) {
  S.strikeCount++;
  S.lastEnergy = e;
  S.lastDist = d;
  S.lastStrikeMs = now;
  if (e > S.maxEnergy) S.maxEnergy = e;
  S.tickEnergy[S.tickHead] = e;
  S.tickHead = (S.tickHead + 1) % MAX_TICKS;
  if (S.tickCount < MAX_TICKS) S.tickCount++;
  S.hist[S.histHead].t = now;        // out-of-range strikes are kept too (chart bins);
  S.hist[S.histHead].ed = srPack(e, d);   // trend and dots skip them
  S.histHead = (S.histHead + 1) % HIST_MAX;
  if (S.histCount < HIST_MAX) S.histCount++;
  binsAdvance(S, now);
  if (S.binCnt[S.binHead] < 0xFFFF) S.binCnt[S.binHead]++;

  if (confirmed) alertStrike(S, d, now);
}

// Returns true once, on expiry of the countdown.
inline bool clearTick(Stats &S, uint32_t now) {
  if (S.clearRunning && now - S.clearFromMs >= CLEAR_MS) {
    S.clearRunning = false;
    S.clearDoneShow = true;
    S.clearDoneMs = now;
    return true;
  }
  if (S.clearDoneShow && now - S.clearDoneMs >= CLEAR_SHOW_MS) S.clearDoneShow = false;
  return false;
}

inline AlertStage alertCompute(const Stats &S, uint32_t now) {
  if (S.clearRunning || (S.nearCount == ALERT_SHELTER_N && now - S.nearMs[ALERT_SHELTER_N - 1] <= ALERT_WINDOW_MS))
    return ALERT_SHELTER;
  return S.strikeCount && now - S.lastStrikeMs <= ALERT_WINDOW_MS ? ALERT_ACTIVITY : ALERT_IDLE;
}

// One pass, newest first. Use milliseconds and compare the fitted displacement by cross multiplication.
// This avoids rounding a change of exactly 3 km below the threshold and needs no floating-point division.
// Largest product is bounded by HIST_MAX^2 * TREND_WINDOW_MS^2 * 63 (six-bit distance).
static_assert(HIST_MAX <= 256 && TREND_WINDOW_MS <= 600000 && TREND_DELTA_KM <= 63, "check trend arithmetic bounds");
static_assert(ALERT_WINDOW_MS == STALE_MS && TREND_WINDOW_MS <= STALE_MS, "history window ordering");
inline HistSummary histCompute(const Stats &S, uint32_t now) {
  HistSummary h = {};
  int64_t sx = 0, sy = 0, sxx = 0, sxy = 0, n = 0;
  uint32_t newest = 0, span = 0;
  for (int i = 0; i < S.histCount; ++i) {
    const StrikeRec &r = S.hist[(S.histHead + HIST_MAX - 1 - i) % HIST_MAX];
    uint32_t age = now - r.t;
    if (age > STALE_MS) break;
    h.anyN++;
    uint8_t d = srD(r);
    if (d == DIST_OOR) continue;
    h.nearN++;
    if (d == DIST_UNKNOWN) continue;
    h.rangeN++;
    if (age > TREND_WINDOW_MS) continue;
    if (!n) newest = r.t;
    span = newest - r.t;
    int64_t x = -(int64_t)span;  // time relative to the newest known-distance sample
    sx += x;
    sy += d;
    sxx += x * x;
    sxy += x * d;
    n++;
  }
  h.capped = h.anyN == HIST_MAX;
  // The chart already includes the newest h.nearN qualifying reports. Count only the older
  // ones still in the alert window. They contribute to the displayed counts, never to the fit.
  if (h.capped) {
    for (int i = h.nearN; i < S.nearCount && now - S.nearMs[i] <= ALERT_WINDOW_MS; ++i) {
      ++h.nearN;
      if (S.nearKnown[i]) ++h.rangeN;
    }
  }
  if (n < TREND_MIN_STRIKES || span < TREND_MIN_SPAN_MS) return h;
  int64_t change = (n * sxy - sx * sy) * span;
  int64_t limit = (n * sxx - sx * sx) * TREND_DELTA_KM;
  h.trend = change <= -limit ? TREND_APPROACH : change >= limit ? TREND_AWAY : TREND_STEADY;
  return h;
}
