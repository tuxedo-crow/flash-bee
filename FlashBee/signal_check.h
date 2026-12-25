// Signal check: how noisy is this spot? No Arduino dependency: tests/signal_check_test.cpp compiles this file.
// The automatic noise floor goes down one step a minute, too slow to compare two spots. While the SIGNAL page is open
// this finds the lowest quiet floor directly: a noisy level answers with INT_NH within about 0.2 s and is left at once,
// a level without INT_NH for SIG_QUIET_MS is quiet. The first scan climbs from the lowest level; each later one starts
// one level below the last result, so the sensor is above the noise (and can hear lightning) most of the time.
#pragma once
#include <stdint.h>

#define SIG_QUIET_MS  1000UL     // no INT_NH for this long = quiet at this level
#define SIG_SETTLE_MS 30UL       // INT_NH this soon after a level change may belong to the old level
#define SIG_KEEP      3          // the reading is the noisiest of the last 3 scans: noise often comes in bursts
#define SIG_MIN       1          // = NF_MIN
#define SIG_MAX       7          // = NF_MAX
#define SIG_OVER      8          // noisy even at SIG_MAX
#define SIG_GOOD_MAX  2          // = NF_DEFAULT: the sensor gives up no sensitivity here
#define SIG_FAIR_MAX  4          // above this the floor is near its limit once the screen is off (about one level more)

enum SignalRating : uint8_t { SIGNAL_NONE, SIGNAL_GOOD, SIGNAL_FAIR, SIGNAL_POOR };

inline SignalRating signalRate(uint8_t level) {
  return !level ? SIGNAL_NONE : level <= SIG_GOOD_MAX ? SIGNAL_GOOD : level <= SIG_FAIR_MAX ? SIGNAL_FAIR : SIGNAL_POOR;
}

struct SignalCheck {
  uint8_t level = SIG_MIN;       // the floor the chip must have now
  uint8_t last[SIG_KEEP] = {0, 0, 0};
  uint8_t n = 0;                 // results so far, up to SIG_KEEP
  bool climbed = false;          // the level below was noisy in this scan
  uint32_t sinceMs = 0;

  void begin(uint32_t now) { level = SIG_MIN; n = 0; climbed = false; sinceMs = now; }
  void hold(uint32_t now) { sinceMs = now; }                       // a failed read must not count as quiet
  bool ready() const { return n == SIG_KEEP; }
  uint8_t reading() const {                                        // 0 = still checking
    if (!ready()) return 0;
    uint8_t m = 0;
    for (uint8_t v : last) if (v > m) m = v;
    return m;
  }
  // Both return true when a scan has finished.
  bool noise(uint32_t now) {
    if (now - sinceMs < SIG_SETTLE_MS) return false;
    if (level >= SIG_MAX) return finish(SIG_OVER, now);
    level++;
    climbed = true;
    sinceMs = now;
    return false;
  }
  bool tick(uint32_t now) {
    if (now - sinceMs < SIG_QUIET_MS) return false;
    if (climbed || level <= SIG_MIN) return finish(level, now);
    level--;
    sinceMs = now;
    return false;
  }

 private:
  bool finish(uint8_t result, uint32_t now) {
    for (int i = SIG_KEEP - 1; i > 0; i--) last[i] = last[i - 1];
    last[0] = result;
    if (n < SIG_KEEP) n++;
    level = result > SIG_MIN ? result - 1 : SIG_MIN;
    climbed = false;
    sinceMs = now;
    return true;
  }
};
