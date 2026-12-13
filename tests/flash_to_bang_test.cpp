#include <cassert>
#include <cstring>
#include "flash_to_bang.h"

static void check(float seconds, const char *miles, const char *km) {
  char buf[8];
  fmtF2BDist(buf, sizeof(buf), seconds, true);
  assert(strcmp(buf, miles) == 0);
  fmtF2BDist(buf, sizeof(buf), seconds, false);
  assert(strcmp(buf, km) == 0);
}

int main() {
  check(0.0f, "0.00", "0.0");
  check(2.0f, "0.40", "0.7");
  check(2.2f, "0.44", "0.7");
  check(4.96f, "0.99", "1.7");
  check(4.999f, "1.00", "1.7");
  check(5.0f, "1.0", "1.7");
  check(5.1f, "1.0", "1.7");
  check(10.0f, "2.0", "3.3");
  check(59.999f, "12.0", "20.0");
  puts("ok: sub-mile precision, one-mile boundary and kilometers");
}
