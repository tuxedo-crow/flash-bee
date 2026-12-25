// Which console lines run when they arrive on <pfx>/cmd. No Arduino dependency: tests/mqtt_guard_test.cpp compiles this
// file. An allow list: a new console command is refused over MQTT until somebody decides here that it is safe.
// Refused on purpose: everything that can cut the device off or hang it, switch the alerts off (`mute on`, `noise`, `fault`,
// `dist`), fake or wipe strikes and records, erase diagnostics, or change the network. `rst`, `profile` and `set` are
// allowed and can still weaken the alerts (README "MQTT and Home Assistant"): protect the broker.
#pragma once
#include <ctype.h>
#include <string.h>

inline bool conMqttAllowed(const char* raw) {
  char t[2][16] = { "", "" };                        // the first two words, lower case; a longer word matches nothing
  const char* p = raw;
  for (int k = 0; k < 2; k++) {
    while (*p == ' ' || *p == '\t') p++;
    size_t i = 0;
    for (; *p && *p != ' ' && *p != '\t'; p++) if (i < sizeof(t[k]) - 1) t[k][i++] = (char)tolower((unsigned char)*p);
    t[k][i] = '\0';
  }
  // Any arguments.
  static const char* const ANY[] = { "help", "records", "page", "next", "prev", "tap", "swipe", "hold", "demo", "set",
                                     "profile", "resetfilters", "flush", "rst" };
  for (const char* c : ANY) if (!strcmp(t[0], c)) return true;
  // The status form only (no argument).
  static const char* const STATUS[] = { "status", "heaplow", "wifi", "ota", "mqtt", "ha", "sleep", "splash", "sensev", "battcut" };
  for (const char* c : STATUS) if (!strcmp(t[0], c)) return t[1][0] == '\0';
  // A unit muted over USB can be made to listen again from outside, never the other way round.
  return !strcmp(t[0], "mute") && !strcmp(t[1], "off");
}
