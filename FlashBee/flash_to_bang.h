// Flash-to-bang timer and distance display.
#pragma once
#include <stdio.h>

#define F2B_TIMEOUT_MS   60000UL
#define F2B_SENSOR_MS    60000UL       // a sensor strike this recent is shown next to the result
#define F2B_HIST         3

// Select precision from the unrounded distance so the result, history and log agree.
inline void fmtF2BDist(char *buf, size_t n, float seconds, bool miles) {
  float distance = seconds / (miles ? 5.0f : 3.0f);
  snprintf(buf, n, miles && distance < 1.0f ? "%.2f" : "%.1f", distance);
}
