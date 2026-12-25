// Flash Bee: battery reading rules and the low-battery cutoff decisions.
// No Arduino dependency: battery.ino and the host test (tests/battcut_test.cpp, run with `bash tests/run.sh`) both
// compile this file, so the thresholds and the rules are tested exactly as shipped.
// Every value is calibrated pin mV (cell voltage / 2).
#pragma once
#include <stdint.h>

#define BATT_READ_MS     10000UL       // interval between readings while running
#define BATT_MV_MIN      1500          // outside 1500-2300 mV at the pin = no battery reading
#define BATT_MV_MAX      2300
#define BATT_SPREAD_MV   200           // samples spread wider than this = floating pin, no reading
// Low-battery cutoff (battery.ino). The firmware switches itself off and checks for a charger every 10 min. In one
// battery run the noise the AS3935 sees rose from about 3.62 V down, and all 4 false strikes came at
// 3.54 V or lower and gave a false SHELTER; below ~3.4 V it is a strike flood and the board reboot-loops. No false
// alerts matters more than the last hour of a charge.
#define BATT_CUT_MV      1800          // 3.60 V cell: this many consecutive readings below it start the cutoff
#define BATT_RESUME_MV   1900          // 3.80 V cell: resume only well above the cutoff (a cell recovers a little once the load is gone; a charger lifts it past this quickly)
#define BATT_CUT_READS   3             // consecutive battTick readings (BATT_READ_MS = 10 s apart) below BATT_CUT_MV
// A cell under BATT_MV_MIN (3.00 V) is too low for the screen ("--") but it is still a cell, and the lowest one there is:
// the cutoff rules count every steady reading down to this floor. 2.40 V cell: lower than a cell that can still run the
// board (an assumption from the C3's brown-out reset, not measured here), so a steady reading under it is a pin with
// no cell on it (KE switch off, board on USB) and never starts or holds a cutoff.
#define BATT_CELL_FLOOR_MV 1200

static_assert(BATT_CELL_FLOOR_MV < BATT_MV_MIN && BATT_MV_MIN < BATT_CUT_MV && BATT_CUT_MV < BATT_RESUME_MV
              && BATT_RESUME_MV < BATT_MV_MAX, "battery thresholds out of order");

// A reading the screen can show: in range and steady.
static inline bool battReadingValid(uint32_t avg, uint32_t spread) {
  return avg >= BATT_MV_MIN && avg <= BATT_MV_MAX && spread <= BATT_SPREAD_MV;
}

// A reading that comes from a cell, also one too low for the screen: steady, from the floor up to the top of the range.
// Noisy samples (cell not connected), a steady reading under the floor (divider not connected) and one above the
// range are not a cell.
static inline bool battCellSeen(uint32_t avg, uint32_t spread) {
  return avg >= BATT_CELL_FLOOR_MV && avg <= BATT_MV_MAX && spread <= BATT_SPREAD_MV;
}

// One battTick reading into the run of low readings: the new run length. BATT_CUT_READS in a row start the cutoff.
static inline uint8_t battCutRunsNext(uint8_t runs, uint32_t avg, uint32_t spread) {
  if (!(battCellSeen(avg, spread) && avg < BATT_CUT_MV)) return 0;
  return runs < 255 ? (uint8_t)(runs + 1) : (uint8_t)255;
}

// The reading on a cutoff wake (battResumeCheck): true = the cell is still low, deep-sleep again.
static inline bool battStayCutOff(uint32_t avg, uint32_t spread) {
  return battCellSeen(avg, spread) && avg < BATT_RESUME_MV;
}
