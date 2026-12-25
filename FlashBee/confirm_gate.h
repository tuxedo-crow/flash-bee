// One sensor strike is not enough. No Arduino dependency: tests/confirm_gate_test.cpp compiles this file.
// The sensor picks up false strikes. A strike with no storm believed yet shows as ACTIVITY only: no countdown, no
// five-strike count, no record, no MQTT strike. It waits, and a strike CONFIRM_GAP_MS or more after the oldest waiting
// one (inside ALERT_WINDOW_MS) believes them all, with their own times. The screen state does not matter.
#pragma once
#include "storm.h"

#define CONFIRM_GAP_MS    10000UL      // strikes closer than this can be one disturbance (a plug, the board picked up)
#define PEND_MAX          ALERT_SHELTER_N

struct ConfirmGate {
  StrikeRec pend[PEND_MAX];            // unconfirmed strikes, oldest first; full = the second oldest is dropped
  uint32_t nearMs[ALERT_SHELTER_N];    // newest first: the last five that count for SHELTER (not out of range), also
  bool nearKnown[ALERT_SHELTER_N];     // when pend[] dropped them. The same list as in Stats
  uint8_t nearN;
  uint32_t closeMs;                    // newest close unconfirmed strike, kept even when pend[] dropped it
  uint32_t confMs;                     // newest confirmed strike
  uint8_t n;                           // entries in pend[]
  bool closeSeen, confSeen;            // closeMs / confMs hold a time inside the window
};

// Every pass, next to ageCap(): drop what has left the window, before millis() can wrap round to it.
inline void gateAge(ConfirmGate &g, uint32_t now) {
  uint8_t old = 0;
  while (old < g.n && now - g.pend[old].t > ALERT_WINDOW_MS) old++;
  if (old) {
    g.n -= old;
    memmove(g.pend, g.pend + old, g.n * sizeof(g.pend[0]));
  }
  while (g.nearN && now - g.nearMs[g.nearN - 1] > ALERT_WINDOW_MS) g.nearN--;
  if (g.closeSeen && now - g.closeMs > ALERT_WINDOW_MS) g.closeSeen = false;
  if (g.confSeen && now - g.confMs > ALERT_WINDOW_MS) g.confSeen = false;
}

// Is a sensor strike that arrives now confirmed?
// A storm already believed (countdown running, or a confirmed strike in the window) needs no second look.
inline bool gateConfirms(const ConfirmGate &g, const Stats &S, uint32_t now) {
  if (S.clearRunning || (g.confSeen && now - g.confMs <= ALERT_WINDOW_MS)) return true;
  for (uint8_t i = 0; i < g.n; i++) {          // oldest first; gateAge() may not have run since one left the window
    uint32_t age = now - g.pend[i].t;
    if (age <= ALERT_WINDOW_MS) return age >= CONFIRM_GAP_MS;
  }
  return false;
}

inline void gateHold(ConfirmGate &g, uint32_t e, uint8_t d, uint32_t now) {
  gateAge(g, now);
  if (g.n == PEND_MAX) {                       // the oldest stays: CONFIRM_GAP_MS is counted from it
    g.n--;
    memmove(g.pend + 1, g.pend + 2, (g.n - 1) * sizeof(g.pend[0]));
  }
  g.pend[g.n].t = now;
  g.pend[g.n].ed = srPack(e, d);
  g.n++;
  if (d != DIST_OOR) {
    if (g.nearN < ALERT_SHELTER_N) g.nearN++;
    memmove(g.nearMs + 1, g.nearMs, (g.nearN - 1) * sizeof(g.nearMs[0]));
    memmove(g.nearKnown + 1, g.nearKnown, (g.nearN - 1) * sizeof(g.nearKnown[0]));
    g.nearMs[0] = now;
    g.nearKnown[0] = d != DIST_UNKNOWN;
  }
  if (isCloseStrike(d)) { g.closeSeen = true; g.closeMs = now; }
}

// A confirmed strike is about to be added: count the unconfirmed ones first. Returns how many; they stay readable
// in pend[0..count-1] (oldest first) until the next gateHold(), for the records and MQTT.
inline uint8_t gatePromote(Stats &S, ConfirmGate &g, uint32_t now) {
  gateAge(g, now);
  uint8_t n = g.n;
  for (uint8_t i = g.nearN; i-- > 0;) nearStrike(S, g.nearKnown[i], g.nearMs[i]);
  if (g.closeSeen) startCountdown(S, g.closeMs);
  g.n = g.nearN = 0;
  g.closeSeen = false;
  g.confSeen = true;
  g.confMs = now;
  return n;
}

// Records reset: forget the pending strikes and the believed storm.
inline void gateReset(ConfirmGate &g) {
  g.n = g.nearN = 0;
  g.closeSeen = g.confSeen = false;
}
