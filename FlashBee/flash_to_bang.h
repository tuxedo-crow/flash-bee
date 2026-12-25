// Flash-to-bang timer and distance display.
#pragma once
#include <stdio.h>

#define F2B_TIMEOUT_MS   60000UL
#define F2B_SENSOR_MS    60000UL       // a sensor strike this recent is shown next to the result
#define F2B_HIST         3
#define F2B_PRESS_MAX_MS 1000UL        // the thunder press may be this long (TAP_MAX_MS elsewhere): the time counts from the touch

// A real strike leaves the flash-to-bang page alone while the timer runs, and also when the screen is on: the sensor can
// hear the flash before the user taps. With the screen off nobody is about to tap. A timer that still runs after the user
// has left the page keeps no other page.
inline bool f2bKeepsPage(bool timing, bool onF2BPage, bool screenWasOn) {
  return onF2BPage && (timing || screenWasOn);
}

// Select precision from the unrounded distance so the result, history and log agree.
inline void fmtF2BDist(char *buf, size_t n, float seconds, bool miles) {
  float distance = seconds / (miles ? 5.0f : 3.0f);
  snprintf(buf, n, miles && distance < 1.0f ? "%.2f" : "%.1f", distance);
}
