// What noise does to strikes and filters. No Arduino dependency: tests/noise_gate_test.cpp compiles this file.
// A noise fault (INT_NH with the noise floor already at its maximum) holds strikes back from alerts and records, and
// WD/SR rise with the noise floor, because masked disturbers never raise them.
#pragma once
#include <stdint.h>

#define NF_FAULT_HOLD 180000UL   // the fault stays on this long after the last INT_NH at the maximum floor: noise comes and goes

inline bool noiseHoldDone(uint32_t now, uint32_t lastMs) { return now - lastMs >= NF_FAULT_HOLD; }   // millis rollover safe

// Lowest WD or SR allowed: base (the profile's value) up to floor 4, then one more per step, and base + 4 in a fault.
inline uint8_t noiseFilterMin(uint8_t base, uint8_t floor, bool fault) {
  return (uint8_t)(base + (fault ? 4 : floor > 4 ? floor - 4 : 0));
}

// true = keep the strike out of alerts and records. STORMCHASE (frozen) is attended use, unfiltered by design.
inline bool strikeHeld(bool fault, bool frozen) { return fault && !frozen; }

#define NOISE_WAKE_MS 600000UL   // strikes held for this long: a dark screen lights once to say so

struct NoiseWake {
  uint32_t sinceMs;              // start of the noisy spell: one unbroken time in which strikeHeld() is true
  bool on, shown;                // a spell is running; its message has been on the screen
};

// Every pass. `held`: strikeHeld(). `blocked`: a demo runs, or the sensor is muted or lost: try again at a later pass.
// true = light the dark screen on Main now. A screen that is on with Main has shown the message by itself. With another
// page, wait: the 2-minute return brings Main back.
inline bool noiseWakeTick(NoiseWake &w, bool held, bool blocked, bool screenOn, bool onMain, uint32_t now) {
  if (!held) { w.on = w.shown = false; return false; }
  if (!w.on) { w.on = true; w.sinceMs = now; }
  if (w.shown || blocked || now - w.sinceMs < NOISE_WAKE_MS) return false;
  if (screenOn && !onMain) return false;
  w.shown = true;
  return !screenOn;
}
