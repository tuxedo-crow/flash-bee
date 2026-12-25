#include <cassert>
#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include "mqtt_guard.h"

// Every console command, and what MQTT may do with it. A command that console.ino knows and this table does not fails the
// test: decide first, then add it here and, if it is safe, in mqtt_guard.h.
struct Row { const char* line; bool ok; };
static const Row ROWS[] = {
  // switches the alerts off, weakens them, or fakes data
  { "mute on", false }, { "mute", false }, { "MUTE ON", false }, { "  mute   on  ", false }, { "mute off", true }, { "MUTE OFF", true }, { "Status", true },
  { "noise", false }, { "dist", false }, { "fault nh", false }, { "fault i2c on", false }, { "fault strike 5 1000", false },
  { "strike 5 1000", false }, { "burst 10 100", false }, { "burst stop", false },
  // wipes or cuts off
  { "resetrec", false }, { "factory", false }, { "diag reset", false }, { "heaplow reset", false }, { "sensev reset", false },
  { "battlog reset", false }, { "battlog now", false }, { "battcut test", false }, { "hang", false }, { "tune", false },
  { "wifi off", false }, { "wifi forget", false }, { "wifi ssid x", false }, { "ota pass x", false }, { "mqtt host x", false },
  { "mqtt forget", false }, { "ha off", false }, { "ha on", false }, { "sleep on", false }, { "splash hello", false },
  // prints to USB only, or runs another line
  { "shot", false }, { "battlog", false }, { "mqtt dump", false }, { "mqttcmd status", false },
  // status
  { "status", true }, { "heaplow", true }, { "wifi", true }, { "ota", true }, { "mqtt", true }, { "ha", true },
  { "sleep", true }, { "splash", true }, { "sensev", true }, { "battcut", true }, { "help", true }, { "records", true },
  // documented as allowed (README)
  { "profile station", true }, { "profile", true }, { "set mnl 0", true }, { "set bright 2", true }, { "rst", true },
  { "resetfilters", true }, { "flush", true }, { "page 6", true }, { "next", true }, { "prev", true }, { "tap 1 2", true },
  { "swipe l", true }, { "hold 1 2", true }, { "demo on", true },
  // not a command
  { "", false }, { " \t ", false }, { "statusx", false }, { "xstatus", false }, { "status-and-a-very-long-word", false },
};

int main(int argc, char** argv) {
  std::set<std::string> known;
  for (const Row& r : ROWS) {
    if (conMqttAllowed(r.line) != r.ok) { printf("wrong for \"%s\"\n", r.line); return 1; }
    std::string s(r.line);
    size_t a = s.find_first_not_of(" \t");
    if (a != std::string::npos) known.insert(s.substr(a, s.find_first_of(" \t", a) - a));
  }
  // The commands in console.ino are the IS("...") tests.
  assert(argc > 1);
  std::ifstream f(std::string(argv[1]) + "/console.ino");
  std::string src((std::istreambuf_iterator<char>(f)), {});
  int n = 0;
  for (size_t p = 0; (p = src.find("IS(\"", p)) != std::string::npos; n++) {
    p += 4;
    std::string c = src.substr(p, src.find('"', p) - p);
    if (!known.count(c)) { printf("no decision for the console command \"%s\"\n", c.c_str()); return 1; }
  }
  assert(n >= 38);
  printf("ok: %d console commands, each with a decision for MQTT\n", n);
}
