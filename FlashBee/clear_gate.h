// May the green ALL CLEAR show? No Arduino dependency: tests/clear_gate_test.cpp compiles this file.
// The 30-30 countdown only knows the strikes that were used. While the sensor is lost, muted, not calibrated or set up
// again, or a noise fault holds strikes back, a close strike may not restart it. A countdown with such a gap says nothing
// about the storm, also when the sensor is fine again at the end, so it must not end in a green message.
#pragma once
#include "confirm_gate.h"

struct BlindWatch {
  uint32_t lastMs;                     // the last time at which a strike may not have been used
  bool seen;                           // lastMs is recent enough to matter
  bool endGap;                         // the countdown that ended last had a gap in it
};

// Every pass, before gapClearTick(), and at once where a single strike may have been lost. Forgotten when it can no longer
// lie inside a countdown, before millis() can wrap round to it. lastMs can be a little newer than `now`.
inline void blindTick(BlindWatch &b, bool blind, uint32_t now) {
  if (blind) { b.seen = true; b.lastMs = now; }
  else if (b.seen && (int32_t)(now - b.lastMs) > (int32_t)(CLEAR_MS + ALERT_WINDOW_MS)) b.seen = false;
}

// Was there a gap since the countdown of S started? clearFromMs stays as it was after the end. The start can lie up to
// 15 min back (confirm_gate.h promotes an earlier strike), so this compares times and is no flag set by the start.
inline bool clearHadGap(const BlindWatch &b, const Stats &S) {
  return b.seen && (int32_t)(b.lastMs - S.clearFromMs) > 0;
}

// clearTick() for the real strikes. `hidden`: Main cannot show the orange message now. Strikes are not used and it shows why
// (SENSOR LOST, MUTED, TOO NOISY), far strikes keep SHELTER on, a strike waits for a second one, a demo runs, or another
// page is open.
// The minute of the message then starts when that is over, but only for so long after the countdown.
#define GAP_WAIT_MS (12UL * 3600UL * 1000UL)
inline bool gapClearTick(BlindWatch &b, Stats &S, bool hidden, uint32_t now) {
  if (hidden && b.endGap && S.clearDoneShow && now - S.clearFromMs < GAP_WAIT_MS) S.clearDoneMs = now;
  if (!clearTick(S, now)) return false;
  b.endGap = clearHadGap(b, S);
  return true;
}

// The minute after the countdown. Green: no gap in it and none since. Orange: a gap in it. Neither: only a gap after it.
inline bool clearGreen(const BlindWatch &b, const Stats &S) { return S.clearDoneShow && !b.endGap && !clearHadGap(b, S); }
inline bool clearOrange(const BlindWatch &b, const Stats &S) { return S.clearDoneShow && b.endGap; }

// The orange message keeps the screen on. While it waits for strikes to count again, only for the first minute, so that
// SHELTER does not turn into a dark screen without a word.
inline bool clearOrangeHolds(const BlindWatch &b, const Stats &S, bool deaf, uint32_t now) {
  return clearOrange(b, S) && (!deaf || now - S.clearFromMs < CLEAR_MS + CLEAR_SHOW_MS);
}

// A real alert is on: SHELTER or ACTIVITY, a strike that waits for a second one, or the orange message after a countdown.
inline bool realAlertOn(const Stats &S, const ConfirmGate &G, const BlindWatch &B, uint32_t now) {
  return alertCompute(S, now) != ALERT_IDLE || G.n || clearOrange(B, S);
}
