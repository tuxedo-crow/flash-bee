// Host test for FlashBee/battcut.h (the low-battery cutoff decisions). Run: bash tests/run.sh
// Readings are calibrated pin mV (cell voltage / 2) and the spread of the 16 samples, as battSample() gives them.
#include <stdio.h>
#include "battcut.h"

static int failed = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { failed++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

// Feed readings (all with the same spread) into the run counter, as battTick does every 10 s.
static uint8_t feed(uint8_t runs, const uint32_t* mv, int n, uint32_t spread) {
  for (int i = 0; i < n; i++) runs = battCutRunsNext(runs, mv[i], spread);
  return runs;
}

static void testDisplayRange() {
  CHECK(battReadingValid(2000, 20));
  CHECK(battReadingValid(1500, 200));
  CHECK(!battReadingValid(1499, 20));            // below 3.00 V: the screen shows "--"
  CHECK(!battReadingValid(2301, 20));
  CHECK(!battReadingValid(2000, 201));           // noisy = floating pin
}

static void testCutoffNeedsThreeLowReadingsInARow() {
  const uint32_t low[] = { 1700, 1700, 1700 };
  CHECK(feed(0, low, 2, 20) == 2);
  CHECK(feed(0, low, 3, 20) == BATT_CUT_READS);
  const uint32_t dip[] = { 1700, 1700, 1730, 1700 };   // one reading at 3.46 V starts the run again
  CHECK(feed(0, dip, 4, 20) == 1);
  CHECK(battCutRunsNext(2, 1725, 20) == 0);      // exactly 3.45 V is not below it
  CHECK(battCutRunsNext(2, 1724, 20) == 3);
  CHECK(battCutRunsNext(255, 1700, 20) == 255);  // no wrap
}

static void testNoBatteryNeverCutsOff() {
  CHECK(battCutRunsNext(2, 1700, 400) == 0);     // noisy: cell not connected (slide switch off, on USB)
  CHECK(battCutRunsNext(2, 0, 0) == 0);          // steady 0 V: divider not connected (KE switch off)
  CHECK(battCutRunsNext(2, 2400, 20) == 0);      // above the range
}

// The defect found in the review of PR #29: a cell that has fallen below 3.00 V (BATT_MV_MIN) reads as "no battery".
static void testCellBelowDisplayRangeStillCutsOff() {
  const uint32_t sag[] = { 1700, 1600, 1450 };   // 3.40, 3.20, 2.90 V: a weak cell under load
  CHECK(feed(0, sag, 3, 20) == BATT_CUT_READS);
  const uint32_t flat[] = { 1450, 1440, 1430 };  // a boot on a cell already under 3.00 V
  CHECK(feed(0, flat, 3, 20) == BATT_CUT_READS);
}

static void testResumeHysteresis() {
  CHECK(battStayCutOff(1700, 20));               // still at the cutoff voltage
  CHECK(battStayCutOff(1725, 20));               // 3.45 V .. 3.75 V: above the cutoff, below the resume point
  CHECK(battStayCutOff(1874, 20));
  CHECK(!battStayCutOff(1875, 20));              // 3.75 V: a charger is on it, boot
  CHECK(!battStayCutOff(2100, 20));
}

static void testCutoffWakeNoBatteryBoots() {
  CHECK(!battStayCutOff(1700, 400));             // noisy: the cell was taken off, the board is on USB
  CHECK(!battStayCutOff(0, 0));                  // divider not connected
  CHECK(!battStayCutOff(2400, 20));
}

// The same defect on the cutoff wake: the cell kept draining in deep sleep and is now under 3.00 V.
// It must stay asleep. A full boot here (screen, WiFi) on an empty cell is the reboot loop the cutoff exists to stop.
static void testCutoffWakeBelowDisplayRangeStaysAsleep() {
  CHECK(battStayCutOff(1499, 20));               // 3.00 V
  CHECK(battStayCutOff(1400, 20));               // 2.80 V
}

// Under the floor (2.40 V) the reading cannot be the cell that runs the board: no cutoff, and a cutoff wake boots.
static void testCellFloor() {
  CHECK(battCellSeen(1200, 20));
  CHECK(!battCellSeen(1199, 20));
  CHECK(battCellSeen(2300, 200));
  CHECK(!battCellSeen(2301, 20));
  CHECK(!battCellSeen(1700, 201));
  CHECK(battCutRunsNext(2, 1200, 20) == 3);
  CHECK(battCutRunsNext(2, 1199, 20) == 0);
  CHECK(battStayCutOff(1200, 20));
  CHECK(!battStayCutOff(1199, 20));
  CHECK(!battReadingValid(1450, 20) && battCellSeen(1450, 20));   // 2.90 V: "--" on the screen, a cell for the cutoff
}

int main() {
  testDisplayRange();
  testCutoffNeedsThreeLowReadingsInARow();
  testNoBatteryNeverCutsOff();
  testCellBelowDisplayRangeStillCutsOff();
  testResumeHysteresis();
  testCutoffWakeNoBatteryBoots();
  testCutoffWakeBelowDisplayRangeStaysAsleep();
  testCellFloor();
  printf("%s: %d checks, %d failed\n", failed ? "FAILED" : "ok", checks, failed);
  return failed ? 1 : 0;
}
