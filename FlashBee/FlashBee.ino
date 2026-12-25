// Flash Bee: handheld lightning sensing and ranging device
// Source: "Flash Bee : Handheld Lightning Sensing and Ranging Device" by gokux (Instructables, CC BY-NC-SA)
// Transcribed from the instructable, then fixed:
//   - Wire.begin(D4, D5) instead of Wire.begin(6, 7): runs on XIAO ESP32-C3, -C6 and -S3
//   - AFE gain from datasheet values (original 0x12 was not a valid setting); the gain is now set by the
//     operating profile (always OUTDOOR, no gain button)
//   - Real PRESET_DEFAULT + CALIB_RCO with status check (original never sent the 0x96 commands)
//   - Antenna (LCO) tuning on the IRQ wire (D2, USE_IRQ_TUNING): swept once, saved in NVS, `tune` console command re-runs it
//   - REG0x02 written with a mask (original clobbered reserved/CL_STAT/MIN_NUM_LIGH bits)
//   - Noise floor now decays after quiet periods (original only ratcheted up)
//   - Sensitivity function names corrected; NF shown on screen
//   - Demo mode is a runtime state: hold a finger still on the screen for 3 s to start/stop fake strikes
//     (magenta "DEMO - NOT REAL" label and border; ends after 10 min, on a real strike, or on power-off).
//     Every boot starts in real mode. Works without an AS3935 too (Main page shows NOT FOUND).
//   - Noise-floor raises rate-limited (NF_RAISE_INTERVAL): INT_NH stays asserted while noisy,
//     so polling used to ramp NF to 7 in half a second
//   - Sensitivity recovery stops at the active profile's WD/SR (2/2 for STATION and PORTABLE)
//   - Watchdog/spike write keeps reserved bit 7 of REG0x01 (masked write)
//   - Screen shows time since the last strike; distance dims after 15 min (AS3935 purges its stats)
//   - Storm trend from the last 10 min of in-range strikes, count of the last 15 min: APPROACHING / STEADY / MOVING AWAY
//   - Demo distance is a random walk in and out so the trend text shows
//   - Real and demo strike state live in separate structs (realStats / demoStats): fake strikes
//     never touch the real counts, ticker, trend, chart, all-clear or records
//   - Gauge arc and ticks fixed to the same 270 degree sweep: empty at 7:30, full at 4:30, gap at the bottom
//   - Units mi/km chosen on the Settings page (USE_MILES = first-boot default); internals and serial in km
//   - Touch: CHSC6X INT on D7 (LOW while touched) plus I2C coordinates (0x2E) read only while INT is LOW.
//     One input state machine: tap, swipe left/right, 3 s long press (demo), 3 s hold on the Records RESET button
//   - Seven pages, swipe to move, dots at the bottom: Main, Storm chart (60 min), Flash-to-bang,
//     Records (NVS, reset by 3 s hold), Settings (profile, units, brightness, screen-off), Signal, Nerd stats.
//     A real strike jumps to Main, but not from the flash-to-bang page while it is timing or the screen is on (the
//     user is about to tap; that page shows the alert itself). Any other page returns to Main after 2 min without
//     touch (not while flash-to-bang is timing).
//   - 30-minute all-clear (NWS 30-30 rule) after strikes at <= 10 mi / 16 km, shown on Main
//   - Battery % on Main (Round Display A0 divider on D0), brightness by backlight PWM on D6
//   - Network (net.ino): WiFi, OTA, MQTT, Home Assistant discovery, remote log and commands. Without an SSID
//     there is no radio at all. Operating profiles (profiles.ino) replace the indoor/outdoor gain choice.
//   - Sensor safety: I2C failures counted (lost after 8, retry + full initSensor every 3 s), 60 s config read-back,
//     ENV TOO NOISY fault, distance code 0 = unknown, MIN_NUM_LIGHTNING, two-stage alert (ACTIVITY / SHELTER),
//     reset filters, screen-off timeout. See README "Sensor safety and alerts".
//   - Light sleep (power.ino) while the screen is off: wakes on the AS3935 IRQ (D2), a touch (D7) or after 1 s.
//     See README "Light sleep".

#include <Wire.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <Preferences.h>
#include <WiFi.h>
#include <Network.h>
#include <esp_wifi.h>
#include <WiFiClient.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <PubSubClient.h>
#include <lwip/sockets.h>
#include "esp_mac.h"
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_rom_sys.h"
#include "driver.h"
#include "FlashBee.h"
#include "clear_gate.h"
#include "mqtt_guard.h"
#include <math.h>

// -- Display -------------------------------------------------------------
TFT_eSPI tft = TFT_eSPI();
TFT_eSprite spr = TFT_eSprite(&tft);
uint16_t sprH = 240;                   // sprite rows actually allocated (see setup)

// -- Strike state ----------------------------------------------------------
Stats realStats;
Stats demoStats;
HistCache histCacheReal, histCacheDemo;   // histSummary() cache, one slot per Stats
Stats *st = &realStats;                // the one the UI and recordStrike use
bool demoActive = false;
uint32_t demoStartMs = 0;
bool sensorOk = false;                 // sensor found (at boot, or by a later retry): gates every AS3935 read/write
SensorBus sensorBus = BUS_NONE;        // which bus found the sensor
bool sensorLost = false;               // found at boot, then stopped answering (SENSOR_LOST_FAILS failures in a row)
uint8_t i2cFails = 0;                  // consecutive failed transfers, reset by any success
uint32_t i2cErrTotal = 0;              // every failed transfer since boot (recovery checks that it did not move)
uint16_t sensorLostN = 0, cfgReinitN = 0;   // since boot: times lost, times the config check had to set the chip up again
uint32_t sensorRetryMs = 0;            // last recovery attempt
uint32_t cfgCheckMs = 0;               // last config read-back
bool faultI2c = false;                 // test console: every sensor read and write fails (RAM only)
bool noiseFault = false;               // INT_NH while the noise floor is already at NF_MAX
uint32_t noiseMaxMs = 0;               // last INT_NH at NF_MAX: the fault holds NF_FAULT_HOLD from here (noise_gate.h)
uint32_t heldStrikes = 0;              // since boot: sensor strikes not used because of the noise fault
NoiseWake noiseWake = {};              // a dark screen lights once in a long noisy spell (noise_gate.h)
ConfirmGate cgate;                     // real strikes only: the unconfirmed ones wait here (confirm_gate.h)
BlindWatch blindWatch;                 // when strikes were last not used: no green ALL CLEAR after such a gap (clear_gate.h)
AlertStage alertStage = ALERT_IDLE;
bool screenOn = true;                  // false = backlight off and panel in sleep
bool screenDim = false;                 // SHELTER with nobody around: backlight at LOW (screenTick)
uint8_t blGlow = 0;                    // backlight duty behind the sleeping panel, 0 while the screen is on
uint32_t lastActMs = 0;                // last strike or wake (touch is lastTouchMs): the screen-off timer
uint32_t filtersMsgUntil = 0;          // "FILTERS RESET" confirmation on the Nerd page

uint8_t noiseFloor = 2;
uint8_t watchdog = 2;
uint8_t spikeRej = 2;
uint32_t senseLastAdj = 0;
uint32_t nfLastAdj = 0;
uint32_t nfLastRaise = 0;
SignalCheck sig;                       // SIGNAL page: finds the lowest quiet noise floor (signal_check.h)
bool sigOn = false;                    // the check owns the noise floor now
uint8_t sigPrev = 0;                   // the reading before this one, to compare two spots (0 = none)
uint8_t sigFloor0 = 2;                 // the automatic floor before the check: kept when the page is left without a reading
NoiseDecay nfDecay;                    // when the noise floor may go down again (noise_decay.h)
uint8_t tunCap = TUN_CAP_DEFAULT;
uint32_t lcoHz = 0;             // measured antenna frequency (0 = not measured)
uint8_t tunSaved = 0xFF;        // TUN_CAP loaded from NVS (0xFF = never tuned)
bool tuneOk = false;            // the last sweep measured pulses
bool irqWired = false;          // pulses were measured on IRQ (this boot's sweep, or a saved sweep): D2 is a real IRQ wire
bool irqHighSeen = false;       // IRQ read HIGH on the last poll pass ...
uint32_t irqHighUs = 0;         // ... and since when (micros): REG0x03 is read only 2 ms after the edge
uint32_t sensorReadMs = 0;      // last REG0x03 read (IRQ mode: the slow fallback poll runs from here)
bool uiDirty = true;            // something changed that a static page must redraw now (see drawUI)
bool rcoCalOk = false;
uint8_t calTrco = 0, calSrco = 0;
uint32_t disturbers = 0;        // since boot
uint32_t noiseEvents = 0;       // rate-limited INT_NH reactions since boot
StrikeFlash strikeFlash;

// -- UI / input state ------------------------------------------------------
Page curPage = PAGE_MAIN;
uint32_t lastTouchMs = 0;        // any touch activity (down, held, up)
char splashText[32] = "";        // owner's dedication line (NVS key "splash", max 31 chars); empty = title only
uint32_t splashUntil = 0;        // `splash show`: drawUIFrame() draws the splash instead of the page until this millis() (0 = off)
TouchState ts;
TouchEvent evQ[EVQ_LEN];
uint8_t evHead = 0, evCount = 0;
FlashToBang f2b;
uint32_t resetMsgUntil = 0;      // "RECORDS RESET" confirmation on Records

// -- Settings / records (NVS) -----------------------------------------------
Preferences prefs;
bool prefsOk = false;
uint32_t bootCount = 0, crashCount = 0;   // restart diagnostics (NVS), never cleared by a records reset
uint8_t lastCrash = 0;                    // esp_reset_reason_t of the last crash, 0 = none
uint32_t brownCount = 0;                  // brown-out resets (NVS): a fast reboot loop leaves no battlog entry
Settings cfg = { 0, USE_MILES, 2, 0, 0, SCR_DEFAULT };   // indoor / mnl: live values, set by the profile
Settings savedCfg = cfg;
Records rec = {};
Records savedRec = {};
uint32_t nvsLastWrite = 0;
bool stormSeen = false;          // current storm (RAM only; a reboot starts a new one)
uint32_t stormLastMs = 0;
uint32_t stormCount = 0;

// -- Battery ---------------------------------------------------------------
uint32_t battMv = 0;             // smoothed pin mV, 0 = no reading
int battPct = -1;                // -1 = no reading
uint32_t battLastRead = 0;
uint32_t battLastLog = 0;
bool battEverRead = false;
uint32_t battRawMv = 0;
uint32_t battLastCell = 0;       // last calibrated pin mV that came from a cell (battCellSeen: the unsmoothed average the cutoff compares), 0 = none
uint8_t battCutRuns = 0;         // consecutive cell readings below BATT_CUT_MV
RTC_DATA_ATTR uint32_t cutoffMagic = 0;   // BATT_CUT_MAGIC while a low-battery deep sleep is on (survives deep sleep; checked with the reset reason)

// -- Serial test console ------------------------------------------------------
char conBuf[CON_LINE_MAX + 1];
uint8_t conLen = 0;
bool conOverflow = false;               // current line too long: drop it up to the next newline
uint32_t burstLeft = 0;                 // strikes still to inject
bool sensorMuted = false;               // test console: ignore sensor strikes (RAM only, a reboot clears it)
uint32_t burstIntervalMs = 0;
bool usbDumpOk = true;                  // `shot`, `battlog`, `mqtt dump`: false = the computer stopped reading, the rest is skipped
uint32_t burstNextMs = 0;
const uint8_t DIST_CODES[15] = {1, 5, 6, 8, 10, 12, 14, 17, 20, 24, 27, 31, 34, 37, 40};   // valid AS3935 km codes (plus DIST_OOR)

// -- Health line (per-minute loop statistics) ---------------------------------
uint32_t loopStartUs = 0;
uint32_t healthLastMs = 0;
uint32_t healthLoops = 0;
uint32_t healthMaxUs = 0;
uint64_t healthSumUs = 0;
uint32_t healthFull = 0;               // frames pushed whole / as ring box only, in the window
uint32_t healthBox = 0;
uint64_t healthDrawUs = 0;             // drawUIFrame() time, summed over the window
uint64_t healthPushUs = 0;             // pushSprite time, summed over the window
uint32_t healthMaxFrameUs = 0;         // longest draw + push
uint32_t uiNextFrameMs = 0;            // millis() when the next Main frame is due (set by drawUI, read by restOrSleep)

// -- Light sleep (power.ino; counters are RAM only, since boot) ---------------------
bool sleepEnabled = false;             // off by default: on battery below about 4.05 V light sleep gives false strikes (README "Light sleep"); console `sleep on|off` (not saved)
bool sleepUsb = false;                 // console `sleep usb on`: sleep with a USB host attached (test; the host loses the port)
uint32_t usbSeenMs = 0;                // last loop pass that saw SOF from a USB host
uint32_t usbListenMs = 0;              // start of the last USB listen window
uint32_t slpCount = 0, slpWTimer = 0, slpWIrq = 0, slpWTouch = 0, slpWOther = 0;   // sleeps = sum of the wakes
uint64_t slpUs = 0;                    // time asleep
uint32_t slpWinMs = 0, slpWinN = 0, slpWinIrq = 0, slpWinTouch = 0;   // the current [SLEEP] log window
uint64_t slpWinUs = 0;
uint32_t lastWakeMs = 0;               // millis() at the end of the last light sleep, 0 = never slept
uint16_t lastSegMs = SENSEV_SEG_NONE;   // length of the last light sleep (ms, capped), and whether the AS3935 IRQ ended it
bool lastSegIrq = false;
uint32_t sevSeg[4] = { 0, 0 };    // INT_L that ended a sleep, by ms into that sleep: <50, <200, <500, >=500
uint32_t sleepRunMs = 0;               // millis() when the current run of sleeps began (sleeps less than 3 s apart form one run)

// -- Sensor events (diagnostic, RAM only; console `sensev`) ---------------------------
uint32_t sevL = 0, sevD = 0, sevNH = 0;          // INT_L / INT_D / INT_NH events read since boot (muted ones too)
uint32_t sevLw2 = 0, sevLw10 = 0, sevLw60 = 0;   // INT_L within 2 s / 10 s / 60 s after the last light-sleep wake
uint32_t sevLScrOn = 0, sevLScrOff = 0;          // INT_L with the screen on / off
bool sleepCycleOn = false, sleepCycleRan = false;   // `sleep cycle on` test: alternate two sleep modes (RAM only)
uint8_t sleepCycleMode = 0;                          // 0 = plain (domains AUTO, control), 1 = allon (the normal sleep); valid while cycling
uint32_t sleepCycleSwitchMs = 0, sleepCycleTickMs = 0;   // when the current mode began / the last tick
uint32_t scOffMs[SC_MODES] = { 0, 0 };         // per mode: ms with the screen off
uint32_t scL[SC_MODES] = { 0, 0 }, scNH[SC_MODES] = { 0, 0 }, scD[SC_MODES] = { 0, 0 };   // per mode: INT_L / INT_NH / INT_D with the screen off
int32_t scDvMv[SC_MODES] = { 0, 0 };           // per mode: sum of (end - start) pin mV over the counted periods
uint32_t scDvN[SC_MODES] = { 0, 0 }, scDvMs[SC_MODES] = { 0, 0 };   // per mode: counted periods / their length in ms
uint32_t scStartMv = 0;                              // pin mV at the start of the current period, 0 = no valid reading
bool scPeriodUsb = false;                            // a USB host was seen during the current period: it does not count for dV
SensEv sevRing[SENSEV_N];
uint32_t sevTotal = 0;                 // events pushed into the ring; slot = sevTotal % SENSEV_N

// -- Battery run log (battery.ino; the ring itself lives in NVS) ---------------------
BattLogMeta blMeta = { 0, 0, BLOG_MAGIC };   // read from NVS key "blm" at boot
uint8_t bootReason = 0;                // esp_reset_reason of this boot (set by bootDiag)
bool blInit = false, blFirstDone = false;   // interval started / first entry of this boot written
uint32_t blStartMs = 0, blLastMs = 0;  // open interval: start, and the last tick that counted screen time
uint32_t blScrMs = 0;                  // screen-on ms in the open interval
uint64_t blSlp0 = 0;                   // slpUs at the interval start
uint16_t blStrikes = 0, blWakes = 0, blTouch = 0;   // counts in the open interval
uint8_t blFlags = 0;                   // BLOG_FL_* seen in the open interval
uint8_t blHeld = 0, blNoise = 0;       // BattLogEntry held / noise for the open interval

// -- Uptime (64-bit, survives the 49.7-day millis wrap) ----------------------
uint32_t upLast = 0, upHi = 0;

// -- Remote log (every LOG.print goes to Serial; lines also queue for MQTT) -------
LogPrint LOG;

// -- Operating profiles ----------------------------------------------------------
const ProfileDef PROFILES[PROF_COUNT] = {
  { "station",    2, 2, 1, 1, 0 },     // WD SR MNL MASK_DIST freeze
  { "portable",   2, 2, 0, 1, 0 },
  { "stormchase", 1, 0, 0, 0, 1 },
};
const uint8_t MNL_STRIKES[4] = { 1, 5, 9, 16 };      // strikes in 15 min before the chip raises INT_L
const char* const WIFI_NAME[4] = { "off", "connecting", "up", "retry" };
const char* const PMODE_NAME[PM_COUNT] = { "auto", "station", "portable", "stormchase" };
ProfileMode profMode = PM_AUTO;        // mode in use this run (STORMCHASE is never saved)
ProfileMode profSaved = PM_AUTO;       // what NVS holds
Profile profEff = PROF_PORTABLE;       // what is applied to the chip
bool profPending = false;              // AUTO at boot with an SSID: STATION until PROF_BOOT_PENDING_MS without WiFi
uint32_t profBootMs = 0;
bool profOverride = false;             // set gain / set mnl changed a knob since the last profile apply
uint8_t mnlChip = 0;                   // MIN_NUM_LIGH as last written to the chip (mnlNow() is what it should be)
bool profAssoc = false;                // association state AUTO is tracking, and since when
uint32_t profAssocSince = 0;
uint8_t reg3Last = 0;                  // REG0x03 as the last poll read it (reading it clears the interrupt: never read it twice)
bool reg3Ok = false;

// -- Network ---------------------------------------------------------------------
NetCfg ncfg;
char devId[7] = "000000";              // last 3 bytes of the STA MAC, lowercase hex
char devHost[20] = "flashbee-000000";
WifiState wifiState = WIFI_ST_OFF;
bool wifiRadioOn = false;
uint32_t wifiAttemptMs = 0, wifiRetryAt = 0, wifiBackoff = WIFI_BACKOFF_MIN;
bool mdnsOk = false;
bool otaRunning = false;               // ArduinoOTA.begin() done
bool otaActive = false;                // an update is in progress (UPDATING screen)
bool otaRestart = false;               // OTA settings changed: restart the service
uint8_t otaPct = 0;
uint32_t otaDrawMs = 0;
WiFiClient netClient;
PubSubClient mqtt(netClient);
volatile MqttState mqttState = MQTT_ST_OFF;   // written by the net task, read by the loop (UI only)
volatile bool mqttResetReq = false;    // loop -> task: settings changed, reconnect now
volatile bool netTaskRun = false;      // loop -> task: WiFi is up and an MQTT host is set
volatile uint32_t mqttConnSeq = 0;     // task: +1 on every new connection (the loop then republishes discovery and state)
volatile uint32_t netBusySince = 0;    // task: millis() when the current network call began, 0 = idle (stall guard)
// Crash breadcrumb: plain stores only. Lives in RTC memory, so a watchdog/panic reset keeps it; power loss does not.
RTC_NOINIT_ATTR Crumb crumb;
Crumb crumbSaved = {};                 // the crumb of the last crash (NVS), magic 0 = none
RTC_NOINIT_ATTR HeapRec heapRec;       // heap low-water ring (see heapWatch in console.ino)
RTC_NOINIT_ATTR HeapFail heapFail;
uint32_t heapLastMin = 0xFFFFFFFFUL;   // lowest minimum already recorded this boot
uint32_t heapFailSeen = 0;             // heapFail.count already printed
uint8_t heapPrevStage = 0;
volatile uint8_t netOp = 0;            // task: what the last network call was (NetOp); valid while netBusySince != 0
#define CRUMB(s)     do { crumb.stage = (s); crumb.page = (uint8_t)curPage; crumb.net = netBusySince != 0; } while (0)
#define CRUMB_EVT(e) (crumb.evt = (e))
volatile int netSockFd = -1;          // task: socket fd while connected, else -1 (the loop may only shutdown() it)
volatile uint32_t netStallS = 0;       // test hook `fault netstall <s>`: the task blocks this long
uint32_t mqttSeenSeq = 0;
uint32_t mqttStateMs = 0;              // last state publish
bool mqttStateDirty = false;
int8_t discIdx = -1;                   // next discovery document to publish, -1 = none pending
char tState[NET_TOPIC_MAX], tStrike[NET_TOPIC_MAX], tLog[NET_TOPIC_MAX];   // loop side; the task gets avail/cmd through msnap
MqttSnap msnap;
SemaphoreHandle_t netMtx = nullptr;    // guards msnap
QueueHandle_t netOutQ = nullptr;       // loop -> task: NetMsg
QueueHandle_t netCmdQ = nullptr;       // task (and the mqttcmd test hook) -> loop: console lines
QueueHandle_t netLogQ = nullptr;       // task -> loop: log lines (LOG is not thread-safe)
TaskHandle_t netTaskH = nullptr;
AlertStage mqttLastAlert = ALERT_IDLE;   // values behind the last state publish (change = publish at once)
uint8_t mqttLastProf = 255, mqttLastMode = 255, mqttLastSensor = 255;
bool mqttLastFault = false;
bool discRemove = false;               // `ha off` while connected: publish empty retained documents
char conRaw[CON_LINE_MAX + 1];         // the console line before tokenizing: wifi / mqtt values take the rest of it
bool conFromMqtt = false;              // the line being executed came from <pfx>/cmd

// -- Units -----------------------------------------------------------------
const char* distUnit()      { return cfg.miles ? "mi" : "km"; }
const char* distMaxStr()    { return cfg.miles ? ">25" : ">40"; }
const char* distOverheadStr() { return cfg.miles ? "< 1 mi" : "< 1 km"; }
// AS3935 km code -> number shown on screen
int distForDisplay(uint8_t km) { return cfg.miles ? (int)(km * 0.621371f + 0.5f) : (int)km; }

// -- AS3935 helpers ------------------------------------------------------
// Bit-banged open-drain I2C master for the microSD-slot wiring. The ESP32-C3 has one I2C
// controller and Wire uses it. D9 belongs to the SPI bus (TFT_MISO), so use gpio_* directly:
// pinMode on arduino-esp32 3.x would detach the pin from SPI. Lines are released (high) when idle.
static inline void sdLine(gpio_num_t p, int level) { gpio_set_level(p, level); esp_rom_delay_us(SOFTI2C_HALF_US); }
#define SDA_G ((gpio_num_t)SD_SDA_PIN)
#define SCL_G ((gpio_num_t)SD_SCL_PIN)

void softI2cInit() {
  gpio_set_direction(SDA_G, GPIO_MODE_INPUT_OUTPUT_OD);
  gpio_set_direction(SCL_G, GPIO_MODE_INPUT_OUTPUT_OD);
  gpio_set_level(SDA_G, 1);
  gpio_set_level(SCL_G, 1);
}

static void softStart() {   // also a repeated start: SDA falls while SCL is high
  sdLine(SDA_G, 1); sdLine(SCL_G, 1);
  sdLine(SDA_G, 0); sdLine(SCL_G, 0);
}

static void softStop() {
  sdLine(SDA_G, 0); sdLine(SCL_G, 1); sdLine(SDA_G, 1);
}

static bool softWrite(uint8_t b) {   // true = ACK
  for (int i = 7; i >= 0; i--) {
    sdLine(SDA_G, (b >> i) & 1);
    sdLine(SCL_G, 1); sdLine(SCL_G, 0);
  }
  sdLine(SDA_G, 1);                  // release for the ACK bit
  sdLine(SCL_G, 1);
  bool ack = gpio_get_level(SDA_G) == 0;
  sdLine(SCL_G, 0);
  return ack;
}

static uint8_t softRead() {          // reads one byte, answers NACK (last byte)
  uint8_t v = 0;
  sdLine(SDA_G, 1);
  for (int i = 0; i < 8; i++) {
    sdLine(SCL_G, 1);
    v = (v << 1) | gpio_get_level(SDA_G);
    sdLine(SCL_G, 0);
  }
  sdLine(SDA_G, 1); sdLine(SCL_G, 1); sdLine(SCL_G, 0);   // NACK
  return v;
}

// Every transfer reports success. A run of SENSOR_LOST_FAILS failures marks the sensor lost.
// While lost the counter keeps running but changes no state: the recovery path decides.
static void i2cNote(bool ok) {
  if (ok) { i2cFails = 0; return; }
  i2cErrTotal++;
  if (i2cFails < 255) i2cFails++;
  if (i2cFails >= SENSOR_LOST_FAILS && sensorOk && !sensorLost) {
    sensorLost = true;
    sensorLostN++;
    uiDirty = true;
    sensorRetryMs = millis();
    LOG.println("[I2C] sensor lost");
  }
}

static bool rawRead(uint8_t reg, uint8_t &v) {
  if (sensorBus == BUS_SD) {
    bool ok = false;
    softStart();
    if (softWrite(AS3935_ADDR << 1) && softWrite(reg)) {
      softStart();
      if (softWrite((AS3935_ADDR << 1) | 1)) { v = softRead(); ok = true; }
    }
    softStop();
    return ok;
  }
  Wire.beginTransmission(AS3935_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(AS3935_ADDR, 1) != 1 || !Wire.available()) return false;
  v = Wire.read();
  return true;
}

// n bytes from consecutive registers in one transfer (the AS3935 auto-increments). Wire bus only.
static bool rawReadBurst(uint8_t reg, uint8_t* buf, uint8_t n) {
  Wire.beginTransmission(AS3935_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)AS3935_ADDR, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) {
    if (!Wire.available()) return false;
    buf[i] = Wire.read();
  }
  return true;
}

static bool rawWrite(uint8_t reg, uint8_t val) {
  if (sensorBus == BUS_SD) {
    bool ok = false;
    softStart();
    if (softWrite(AS3935_ADDR << 1) && softWrite(reg)) ok = softWrite(val);
    softStop();
    return ok;
  }
  Wire.beginTransmission(AS3935_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission(true) == 0;
}

// true = value read. No traffic at all when no sensor was found at boot.
bool readRegOk(uint8_t reg, uint8_t &v) {
  if (!sensorOk) return false;
  bool ok = !faultI2c && rawRead(reg, v);
  i2cNote(ok);
  return ok;
}

// n consecutive registers: one burst on the Wire bus (one i2cNote per transfer), single reads on the SD-slot bus.
bool readBurstOk(uint8_t reg, uint8_t* buf, uint8_t n) {
  if (!sensorOk) return false;
  if (sensorBus == BUS_SD) {
    for (uint8_t i = 0; i < n; i++) if (!readRegOk(reg + i, buf[i])) return false;
    return true;
  }
  bool ok = !faultI2c && rawReadBurst(reg, buf, n);
  i2cNote(ok);
  return ok;
}

bool writeRegOk(uint8_t reg, uint8_t val) {
  if (!sensorOk) return false;
  bool ok = !faultI2c && rawWrite(reg, val);
  i2cNote(ok);
  return ok;
}

uint8_t readReg(uint8_t reg) {          // 0xFF on failure: only for callers that do not care
  uint8_t v = 0xFF;
  readRegOk(reg, v);
  return v;
}

void writeReg(uint8_t reg, uint8_t val) { writeRegOk(reg, val); }

// Read-modify-write. Writes nothing when the read failed (it would clobber the other bits with 0xFF).
bool maskWrite(uint8_t reg, uint8_t mask, uint8_t val) {
  uint8_t cur;
  if (!readRegOk(reg, cur)) return false;
  return writeRegOk(reg, (cur & ~mask) | (val & mask));
}

// REG0x03 write without a read (a read clears a pending interrupt). Bits 7:6 LCO_FDIV, 5 MASK_DIST, 4 reserved (0).
bool writeReg3(uint8_t lcoFdiv, uint8_t maskDist) {
  uint8_t v = (uint8_t)((lcoFdiv << 6) | ((maskDist & 1) << 5));
  if (!writeRegOk(0x03, v)) return false;
  reg3Last = (reg3Last & 0x1F) | v;                  // `profile` prints the new MASK_DIST; the INT bits stay as polled
  return true;
}

// Energy (REG0x04..06) and distance (REG0x07) in one burst: d is the 6-bit code.
bool readStrikeOk(uint32_t &e, uint8_t &d) {
  uint8_t b[4];
  if (!readBurstOk(0x04, b, 4)) return false;
  e = ((uint32_t)(b[2] & 0x1F) << 16) | ((uint32_t)b[1] << 8) | b[0];
  d = b[3] & 0x3F;
  return true;
}

uint8_t afeValue() { return cfg.indoor ? AFE_INDOOR : AFE_OUTDOOR; }

// AFE_GB is REG0x00 bits 5:1; bit 0 (PWD) must stay 0 or the sensor powers down.
void applyGain() {
  if (!sensorOk) return;
  maskWrite(0x00, 0x3F, afeValue() & 0x3E);
}

// MIN_NUM_LIGH (REG0x02 bits 5:4) to use now. While a real alert is on (a strike waits for a second one, ACTIVITY, SHELTER,
// the countdown, the message after it), the chip reports every strike, whatever the profile or `set mnl` say. With "5 strikes
// in 15 min" it held back the last close strikes of a storm that thinned out, and the countdown ended in a green ALL CLEAR. It
// also held back the second strike that the first one waits for.
uint8_t mnlNow() { return realAlertOn(realStats, cgate, blindWatch, millis()) || clearGreen(blindWatch, realStats) ? 0 : cfg.mnl & 3; }

void applyMnl() {                       // the other bits of REG0x02 stay
  if (!sensorOk) return;
  uint8_t m = mnlNow();
  if (maskWrite(0x02, 0x30, m << 4)) mnlChip = m;
}

// Every sensor tick: follow the alert. A failed write is tried again at the next tick.
static void mnlTick() {
  if (mnlChip == mnlNow()) return;
  applyMnl();
  if (mnlChip == mnlNow())
    LOG.printf("[SET] the sensor reports %s\n", mnlChip ? "as the profile says again" : "every strike while the alert is on");
}

void applyWatchdogSpike() {
  maskWrite(0x01, 0x7F, (noiseFloor << 4) | (watchdog & 0x0F));   // keep reserved bit 7
  maskWrite(0x02, 0x0F, spikeRej & 0x0F);
}

// Higher WDTH/SREJ = more disturber rejection = LESS sensitive.
// (Original names were inverted: "increaseSensitivity" actually reduced it.)
void desensitize() {
  if (PROFILES[profEff].freeze) return;              // STORMCHASE: sensitivity is frozen
  if (spikeRej < watchdog) {
    if (spikeRej < 11) { spikeRej++; LOG.print("[TUNE] Spike up: "); LOG.println(spikeRej); }
  } else {
    if (watchdog < 10) { watchdog++; LOG.print("[TUNE] WD up: "); LOG.println(watchdog); }
  }
  applyWatchdogSpike();
}

// Lowers the higher of SREJ/WDTH; if that one is at its minimum, lowers the other.
// Never goes below the datasheet defaults. Does nothing (no write, no log) when both are at min.
void resensitize() {
  if (PROFILES[profEff].freeze) return;              // STORMCHASE: sensitivity is frozen
  if (sigOn) return;                                 // noiseFloor is the scan's, not the noise here: hold WD/SR
  uint8_t wdMin = noiseFilterMin(PROFILES[profEff].wd, noiseFloor, noiseFault);   // the floor: the profile's values,
  uint8_t srMin = noiseFilterMin(PROFILES[profEff].sr, noiseFloor, noiseFault);   // raised while it is noisy
  bool srHigher = spikeRej > watchdog;
  bool lowerSr;
  if (srHigher && spikeRej > srMin)        lowerSr = true;
  else if (!srHigher && watchdog > wdMin)  lowerSr = false;
  else if (spikeRej > srMin)               lowerSr = true;
  else if (watchdog > wdMin)               lowerSr = false;
  else return;

  LOG.println("[TUNE] Quiet - restoring sensitivity");
  if (lowerSr) { spikeRej--; LOG.print("[TUNE] Spike dn: "); LOG.println(spikeRej); }
  else         { watchdog--; LOG.print("[TUNE] WD dn: "); LOG.println(watchdog); }
  applyWatchdogSpike();
}

// Disturbers are masked in STATION and PORTABLE, so noise alone must raise WD and SR too (noise_gate.h).
// Only raises; resensitize() brings them down as the noise falls. Writes nothing when nothing changes.
void noiseFilterApply() {
  if (sigOn || PROFILES[profEff].freeze) return;     // the scan moves the floor; STORMCHASE is frozen
  uint8_t wd = noiseFilterMin(PROFILES[profEff].wd, noiseFloor, noiseFault);
  uint8_t sr = noiseFilterMin(PROFILES[profEff].sr, noiseFloor, noiseFault);
  if (wd <= watchdog && sr <= spikeRej) return;
  if (wd > watchdog) watchdog = wd;
  if (sr > spikeRej) spikeRej = sr;
  applyWatchdogSpike();
  LOG.printf("[TUNE] noise filter: WD %u SR %u (NF %u%s)\n", watchdog, spikeRej, noiseFloor, noiseFault ? ", fault" : "");
}

void raiseNoiseFloor() {
  if (noiseFloor < NF_MAX) {
    noiseFloor++;
    nfDecay.raised();
    maskWrite(0x01, 0x70, noiseFloor << 4);
    LOG.print("[NF] Raised to ");
    LOG.println(noiseFloor);
    noiseFilterApply();
  }
}

// Original only ever raised the noise floor, so sensitivity ratcheted down until reboot.
void lowerNoiseFloor() {
  if (noiseFloor > NF_MIN) {
    noiseFloor--;
    nfDecay.lowered(noiseFloor, NF_DEFAULT, millis());
    maskWrite(0x01, 0x70, noiseFloor << 4);
    LOG.print("[NF] Lowered to ");
    LOG.println(noiseFloor);
  }
}

// -- AS3935 init / calibration -------------------------------------------
bool sensorPresent() {
  if (faultI2c) return false;
  if (sensorBus == BUS_SD) {
    softStart();
    bool ack = softWrite(AS3935_ADDR << 1);
    softStop();
    return ack;
  }
  Wire.beginTransmission(AS3935_ADDR);
  return Wire.endTransmission() == 0;   // ACK
}

// Direct commands: write 0x96 to the command register.
void presetDefault() { writeReg(0x3C, 0x96); delay(2); }

// CALIB_RCO, then pulse DISP_SRCO for 2 ms (datasheet procedure).
// Must run after antenna tuning: the RCOs are calibrated against the LCO.
bool calibrateRCO() {
  writeReg(0x3D, 0x96);
  delay(2);
  maskWrite(0x08, 0x40, 0x40);
  delay(2);
  maskWrite(0x08, 0x40, 0x00);
  delay(2);
  calTrco = readReg(0x3A);
  calSrco = readReg(0x3B);
  bool ok = (calTrco & 0x80) && !(calTrco & 0x40) && (calSrco & 0x80) && !(calSrco & 0x40);
  LOG.printf("[CAL] TRCO 0x%02X SRCO 0x%02X -> %s\n", calTrco, calSrco, ok ? "OK" : "FAIL");
  return ok;
}

#if USE_IRQ_TUNING
volatile uint32_t lcoPulses = 0;
void IRAM_ATTR onLcoPulse() { lcoPulses = lcoPulses + 1; }

// Output LCO/128 on IRQ, count pulses for each TUN_CAP, keep the one closest to 500 kHz.
// Returns false (cap and hz untouched) when no cap gave a single pulse: IRQ is not connected.
bool tuneAntenna(uint8_t &bestCap, uint32_t &bestHz) {
  pinMode(IRQ_PIN, INPUT);
  writeReg3(3, PROFILES[profEff].maskDist);   // LCO_FDIV = 128
  uint8_t best = 0;
  uint32_t bestErr = UINT32_MAX, hzBest = 0;
  bool any = false;
  for (uint8_t cap = 0; cap < 16; cap++) {
    // 16 x 220 ms: keep the 8 s task watchdog fed. At boot the loop task is not subscribed yet, and an
    // unguarded reset logs "task_wdt: task not found" on every step.
    if (esp_task_wdt_status(NULL) == ESP_OK) esp_task_wdt_reset();
    maskWrite(0x08, 0x0F, cap);
    maskWrite(0x08, 0x80, 0x80);            // DISP_LCO on
    delay(20);
    lcoPulses = 0;
    uint32_t t0 = micros();
    attachInterrupt(digitalPinToInterrupt(IRQ_PIN), onLcoPulse, RISING);
    delay(200);
    detachInterrupt(digitalPinToInterrupt(IRQ_PIN));
    uint32_t dt = micros() - t0;
    maskWrite(0x08, 0x80, 0x00);            // DISP_LCO off
    uint32_t hz = (uint32_t)((uint64_t)lcoPulses * 128ULL * 1000000ULL / dt);
    uint32_t err = hz > 500000 ? hz - 500000 : 500000 - hz;
    LOG.printf("[ANT] cap %2u: %lu Hz\n", cap, (unsigned long)hz);
    if (hz) any = true;
    if (err < bestErr) { bestErr = err; best = cap; hzBest = hz; }
  }
  writeReg3(0, PROFILES[profEff].maskDist);   // LCO_FDIV back to 16
  if (!any) {
    LOG.println("[ANT] no pulses on IRQ - wire not connected? keeping the old TUN_CAP");
    return false;
  }
  bestCap = best;
  bestHz = hzBest;
  LOG.printf("[ANT] Best cap %u: %lu Hz (%.1f%%)\n", best, (unsigned long)hzBest,
                100.0 * ((double)hzBest - 500000.0) / 500000.0);
  return true;
}
#endif

// -- Storm statistics ------------------------------------------------------
// Cached per Stats object (real, demo): recomputed when the history changed, after HIST_CACHE_MS, or when the clock
// reads earlier than the cached time. A pass that asks several times (alert, Main, MQTT, console) scans once.
const HistSummary& histSummary(const Stats &S, uint32_t now) {
  HistCache &c = (&S == &demoStats) ? histCacheDemo : histCacheReal;
  if (!c.valid || c.head != S.histHead || c.count != S.histCount || c.strikes != S.strikeCount ||
      (int32_t)(now - c.at) < 0 || now - c.at >= HIST_CACHE_MS) {
    c.h = histCompute(S, now);
    c.at = now;
    c.head = S.histHead; c.count = S.histCount; c.strikes = S.strikeCount;
    c.valid = true;
  }
  return c.h;
}

void histInvalidate(const Stats &S) {
  (&S == &demoStats ? histCacheDemo : histCacheReal).valid = false;
}

const char* trendText(Trend t) {
  switch (t) {
    case TREND_APPROACH: return "APPROACHING";
    case TREND_AWAY:     return "MOVING AWAY";
    case TREND_STEADY:   return "STEADY";
    default:             return "";
  }
}

// Record one strike (real or demo) and flash the screen.
void recordStrike(uint32_t e, uint8_t d, bool confirmed) {
  CRUMB_EVT(CE_STRIKE);
  uint32_t now = millis();
  screenWake("strike");                  // before the flash, so the flash is seen
  uiDirty = true;
  bool restart = st->clearRunning;
  addStrike(*st, e, d, now, confirmed);
  const HistSummary &hs = histSummary(*st, now);
  int n = hs.rangeN;
  bool capped = hs.capped;
  Trend tr = hs.trend;
  if (demoActive) LOG.print("[DEMO] ");
  LOG.print("#"); LOG.print(st->strikeCount);
  if (d == DIST_UNKNOWN) {
    LOG.print(" D:unknown");
  } else {
    LOG.print(" D:"); LOG.print(st->lastDist);
    LOG.print("km");
  }
  if (cfg.miles && d != DIST_OOR && d != DIST_UNKNOWN) {
    LOG.print(" ("); LOG.print(distForDisplay(st->lastDist)); LOG.print("mi)");
  }
  LOG.print(" E:");
  LOG.print(st->lastEnergy);
  LOG.print(" "); LOG.print(n); LOG.print(capped ? "+" : ""); LOG.print(" in 15m");
  if (tr != TREND_NONE) { LOG.print(" "); LOG.print(trendText(tr)); }
  LOG.println();
  if (confirmed && isCloseStrike(d))
    LOG.printf("%s[CLEAR] %s: 30:00 (strike at %u km)\n", demoActive ? "[DEMO] " : "",
               restart ? "countdown restarted" : "countdown started", d);
  alertUpdate(now);                      // a rise to SHELTER is logged right after the strike line
  strikeFlash.request(millis());
}

// Every used real strike, confirmed or not.
static void strikeArrived() {
  splashUntil = 0;       // a splash preview must never cover a real strike
  if (blStrikes < 255) blStrikes++;
  if (demoActive) exitDemo("real strike");   // real data wins: record it into realStats
}

// screenWasOn: read before recordStrike(), which wakes the screen.
static void strikeShowMain(bool screenWasOn) {
  if (curPage == PAGE_MAIN || f2bKeepsPage(f2b.state == F2B_TIMING, curPage == PAGE_F2B, screenWasOn)) return;
  if (ts.down) ts.consumed = true;           // the press in progress was meant for the old page: a swipe must not leave Main again
  setPage(PAGE_MAIN, "real strike");
}

// Count the unconfirmed strikes of the last 15 min: into the alert, records and MQTT, oldest first, with their own times.
static void promoteUnconfirmed(uint32_t now) {
  bool close = cgate.closeSeen;
  uint8_t n = gatePromote(realStats, cgate, now);
  if (!n) return;
  LOG.printf("[STRIKE] confirmed: %u earlier strike%s now count%s\n", n, n == 1 ? "" : "s", n == 1 ? "s" : "");
  if (close && realStats.clearRunning)
    LOG.printf("[CLEAR] countdown from an earlier strike, %lu s ago\n", (unsigned long)((now - realStats.clearFromMs) / 1000UL));
  for (uint8_t i = 0; i < n; i++) {
    const StrikeRec& r = cgate.pend[i];
    recordsOnStrike(srE(r), srD(r), r.t);
    mqttQueueStrike(srE(r), srD(r), now - r.t);
  }
}

// A confirmed real strike (sensor or test console): ends demo, records it, updates records, shows Main (see strikeShowMain).
void onRealStrike(uint32_t e, uint8_t d) {
  strikeArrived();
  promoteUnconfirmed(millis());
  bool wasOn = screenOn;
  recordStrike(e, d, true);
  recordsOnStrike(e, d, realStats.lastStrikeMs);
  mqttQueueStrike(e, d, 0);                  // real strikes only: the demo never reaches MQTT
  strikeShowMain(wasOn);
}

// A sensor strike still waiting for a later one: wakes the screen and shows ACTIVITY. No countdown, record or MQTT strike yet.
void onUnconfirmedStrike(uint32_t e, uint8_t d) {
  strikeArrived();
  bool wasOn = screenOn;
  recordStrike(e, d, false);
  gateHold(cgate, e, d, realStats.lastStrikeMs);
  strikeShowMain(wasOn);
}

// Strikes are not used now: no sensor, or the unit holds them back.
bool sensorDeaf() {
  return !sensorOk || sensorLost || sensorMuted || strikeHeld(noiseFault, PROFILES[profEff].freeze);
}

// The demo would hide a real SHELTER, a waiting strike or SENSOR LOST for up to 10 min, so it does not start over one.
// That also covers a hold meant to stop the demo when a real strike ends it first.
bool demoBlocked() {
  return !demoActive && (sensorLost || alertCompute(realStats, millis()) != ALERT_IDLE);
}

// Demo on: fresh empty demoStats, UI switches to it. Real stats are left alone.
void enterDemo() {
  if (demoBlocked()) {
    LOG.printf("[DEMO] not started: %s\n", sensorLost ? "sensor lost" : "a real alert is on");
    return;
  }
  memset(&demoStats, 0, sizeof(demoStats));
  histInvalidate(demoStats);
  demoStats.demoKm = random(30, 41);
  demoStats.demoDir = -1;
  demoStats.demoNextStrike = millis() + 3000;
  demoStartMs = millis();
  demoActive = true;
  st = &demoStats;
  LOG.println("[DEMO] on");
}

// Demo off: back to realStats untouched. Without a sensor, Main shows NOT FOUND again.
void exitDemo(const char* reason) {
  uiDirty = true;
  demoActive = false;
  st = &realStats;
  LOG.printf("[DEMO] off (reason: %s)\n", reason);
}

// Fake strike every ~4-10 s, using the same distance codes the AS3935 reports.
// Distance is a random walk (1-4 km steps) that drifts in to 1 km, then back out to 40 km,
// so the APPROACHING / MOVING AWAY trend shows. Occasional out-of-range and unknown-distance strike.
void demoTick() {
  if ((int32_t)(millis() - demoStats.demoNextStrike) < 0) return;
  demoStats.demoNextStrike = millis() + random(4000, 10001);
  uint8_t d;
  if (random(10) == 0) {
    d = DIST_OOR;
  } else if (random(15) == 0) {
    d = DIST_UNKNOWN;
  } else {
    demoStats.demoKm += demoStats.demoDir * (int)random(1, 5);
    if (demoStats.demoKm <= 1)  { demoStats.demoKm = 1;  demoStats.demoDir = 1; }
    if (demoStats.demoKm >= 40) { demoStats.demoKm = 40; demoStats.demoDir = -1; }
    d = DIST_CODES[0];
    for (size_t i = 1; i < sizeof(DIST_CODES); i++)      // snap to nearest valid code
      if (abs((int)DIST_CODES[i] - demoStats.demoKm) < abs((int)d - demoStats.demoKm)) d = DIST_CODES[i];
  }
  float r = random(1000) / 1000.0f;                 // squared: mostly small, some big
  uint32_t e = 5000 + (uint32_t)(r * r * 2090000.0f);   // 20-bit range
  LOG.printf("[DEMO] strike dist=%u energy=%lu\n", d, (unsigned long)e);
  recordStrike(e, d, true);
}

// -- Boot screen (drawn straight to the TFT, before the loop runs) -----------
void drawBoot(const char* msg, uint16_t color) {
  tft.fillScreen(C_BG);
  tft.drawCircle(CX, CY, 118, C_DIMRING);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_GOLD, C_BG);
  tft.setTextSize(2);
  tft.drawString("AS3935", CX, CY - 14);
  tft.setTextSize(1);
  tft.setTextColor(color, C_BG);
  tft.drawString(msg, CX, CY + 12);
}

// -- Splash (boot and `splash show`) --------------------------------------------
// Draws onto any TFT_eSPI target: `tft` at boot, `spr` for `splash show` (so `shot` can capture it).
// The glass is a circle (radius 118 around CX,CY), so every line stays within its chord: at size 2 a line is
// at most 16 chars (192 px). Longer dedications wrap at the first space where both lines fit; if none does
// (or there is no space) the text drops to size 1 on one line (31 chars = 186 px).
void drawSplash(TFT_eSPI &g) {
  const char* txt = splashText;
  size_t len = strlen(txt);
  int dy = len ? 0 : 14;                               // title only: centre the group
  g.fillScreen(C_BG);
  g.drawCircle(CX, CY, 118, C_DIMRING);
  g.setTextDatum(MC_DATUM);
  g.fillTriangle(CX + 6, 34 + dy, CX - 8, 56 + dy, CX + 1, 56 + dy, C_GOLD);   // lightning bolt
  g.fillTriangle(CX - 1, 50 + dy, CX + 9, 50 + dy, CX - 5, 72 + dy, C_GOLD);
  g.setTextColor(C_GOLD, C_BG);
  g.setTextSize(3);
  g.drawString("FLASH BEE", CX, 92 + dy);
  if (len) {
    g.setTextColor(C_WHITE, C_BG);
    if (len <= 16) {
      g.setTextSize(2);
      g.drawString(txt, CX, 138);
    } else {
      int best = -1;                                   // split at the first space where both halves fit, so a name
      for (size_t i = 1; i + 1 < len; i++) {           // after "for" stays together: "for" / "Some Long Name"
        if (txt[i] == ' ' && i <= 16 && len - i - 1 <= 16) { best = (int)i; break; }
      }
      if (best > 0) {
        char l1[17], l2[17];
        memcpy(l1, txt, best); l1[best] = '\0';
        strlcpy(l2, txt + best + 1, sizeof(l2));
        g.setTextSize(2);
        g.drawString(l1, CX, 128);
        g.drawString(l2, CX, 152);
      } else {
        g.setTextSize(1);
        g.drawString(txt, CX, 138);
      }
    }
  }
  g.setTextSize(1);
}

uint64_t uptimeMs() {
  uint32_t m = millis();
  if (m < upLast) upHi++;
  upLast = m;
  return ((uint64_t)upHi << 32) | m;
}

// -- Sensor init (boot and recovery share it) -------------------------------------
// PRESET_DEFAULT, gain, antenna, RCO calibration, then the detection thresholds at their defaults and
// the saved MIN_NUM_LIGH. `tune` runs the (slow, ~4 s) antenna sweep and saves the result in NVS: it is for the
// first boot and the `tune` command; later calls re-apply the saved TUN_CAP. Returns true if no transfer failed.
// maskWrite keeps reserved / CL_STAT bits (the original overwrote all of REG0x02).
bool initSensor(bool tune) {
  uint32_t errs = i2cErrTotal;
  presetDefault();                                   // reset all registers to defaults
  mnlChip = 0;

  applyGain();                                       // AFE gain: OUTDOOR from the profile (or the live override)
  LOG.printf("[AS3935] AFE 0x%02X (%s), profile %s\n", afeValue(), cfg.indoor ? "indoor" : "outdoor", PROFILES[profEff].name);

#if USE_IRQ_TUNING
  if (tune) {
    drawBoot("TUNING ANTENNA...", C_GREY);
    uint8_t cap = tunCap;
    uint32_t hz = lcoHz;
    tuneOk = tuneAntenna(cap, hz);
    irqWired = tuneOk;
    pinMode(IRQ_PIN, INPUT);                         // plain input again (the sweep attached and detached an ISR)
    if (tuneOk) { tunCap = cap; lcoHz = hz; saveTune(); }
  }
#else
  (void)tune;
#endif
  maskWrite(0x08, 0x0F, tunCap);                     // the saved (or default) cap, also after a sweep

  for (int i = 0; i < 3 && !(rcoCalOk = calibrateRCO()); i++) delay(10);   // after tuning: the RCOs are calibrated against the LCO

  const ProfileDef &pd = PROFILES[profEff];          // the current profile decides WD, SR, MASK_DIST (MNL is in cfg.mnl)
  noiseFloor = NF_DEFAULT;
  nfDecay.reset();
  watchdog = pd.wd;
  spikeRej = pd.sr;
  noiseFault = false;
  maskWrite(0x01, 0x7F, (noiseFloor << 4) | watchdog);
  maskWrite(0x02, 0x0F, spikeRej);
  writeReg3(0, pd.maskDist);                        // LCO_FDIV 16, MASK_DIST per profile
  applyMnl();

  senseLastAdj = nfLastAdj = millis();
  nfLastRaise = millis() - NF_RAISE_INTERVAL;        // first raise is allowed immediately
  cfgCheckMs = millis();
  blindTick(blindWatch, true, millis());             // until now the chip did not have our setup: a gap for ALL CLEAR
  return i2cErrTotal == errs;
}

// -- Setup ---------------------------------------------------------------
void setup() {
  battResumeCheck();             // first: a low-battery cutoff wake goes back to deep sleep here, before the screen, NVS or Serial
  Serial.begin(115200);
  // Keep USB logging short. With USB plugged into a computer that is not reading the port, the HWCDC TX buffer fills and
  // every write waits 20 x the timeout: about 2 s at the default 100 ms, about 20 ms at 1 ms (core 3.3.10: it goes on for
  // every write until the host reads again). Never 0: core 3.3.7 counts `tries--` before testing `tries == 0`, so 0 wraps
  // and a full buffer spins until TASK_WDT reboots the board.
  Serial.setTxTimeoutMs(1);
  tft.init();                    // also drives TFT_BL HIGH and starts Wire for touch
  tft.fillScreen(C_BG);          // rotation is applied after loadPrefs() below
  // The sprite is one 115,200-byte block. With WiFi linked the largest free block is only 114,676 bytes (the heap
  // is two regions), so a full 240-row sprite no longer fits: take as many rows as fit, never fail silently.
  // The missing bottom rows (the glass is only ~40 px wide there) stay black from the fillScreen above.
  size_t heapBefore = ESP.getMaxAllocHeap();
  sprH = 240;
  while (!spr.createSprite(240, sprH) && sprH > 200) sprH--;   // 240 down to 200 inclusive
  spr.setTextFont(1);
  if (!spr.created()) LOG.printf("[BOOT] sprite FAILED (largest free block was %lu, now %lu, free %lu)\n",
                                 (unsigned long)heapBefore, (unsigned long)ESP.getMaxAllocHeap(), (unsigned long)ESP.getFreeHeap());
  else LOG.printf("[BOOT] sprite 240x%u (largest free block was %lu, now %lu, free %lu)\n", (unsigned)sprH,
             (unsigned long)heapBefore, (unsigned long)ESP.getMaxAllocHeap(), (unsigned long)ESP.getFreeHeap());
  pinMode(TOUCH_PIN, INPUT_PULLUP);
#if USE_IRQ_TUNING
  pinMode(IRQ_PIN, INPUT);       // light sleep reads it and wakes on it (the tuning sweep only runs on the first boot)
#endif
  randomSeed(esp_random());
  memset(&ts, 0, sizeof(ts));
  memset(&f2b, 0, sizeof(f2b));

  loadPrefs();
  netInit();                     // device id, network settings; starts nothing
  profileBoot();                 // profile from NVS: before the first chip write
  tft.setRotation(cfg.rot);      // saved screen rotation (touch is mapped to match in readTouchXY)
  tft.fillScreen(C_BG);
  bootDiag();
  battLogLoad();
  heap_caps_register_failed_alloc_callback(heapFailCb);
  CRUMB(CS_BOOT);
  // Backlight PWM after tft.init(), which set the pin as a plain HIGH output.
  if (!ledcAttach(BL_PIN, BL_PWM_HZ, BL_PWM_BITS)) LOG.println("[SET] backlight PWM attach failed");
  applyBrightness();
  analogReadResolution(12);

  drawSplash(tft);                                   // before startWatchdog(): a plain delay is fine (it yields)
  delay(splashText[0] ? 2500 : 1200);

  drawBoot("INITIALIZING...", C_GREY);

  // Original: Wire.begin(6, 7) (raw GPIO, C3 only). D4/D5 maps correctly on C3, C6 and S3.
  Wire.begin(D4, D5);
  Wire.setClock(100000);

  // Presence: real I2C ACK check (original wrote register addresses with no data
  // and called that calibration; it was only a presence check).
  // Probe the soldered D4/D5 bus first, then the microSD-slot bus (sniffer adapter).
  sensorBus = BUS_WIRE;
  for (int i = 0; i < 5 && !(sensorOk = sensorPresent()); i++) delay(50);   // one missed ACK is not a missing sensor
  if (!sensorOk) {
#if USE_IRQ_TUNING
    if (IRQ_PIN == SD_SDA_PIN) LOG.println("[AS3935] microSD-slot bus skipped: D2 carries the IRQ wire");
    else
#endif
    {
      softI2cInit();
      sensorBus = BUS_SD;
      sensorOk = sensorPresent();
    }
  }
  if (!sensorOk) {
    sensorBus = BUS_NONE;
    LOG.println("[AS3935] Not found - hold screen for demo");
    drawBoot("NOT FOUND", 0xF800);
    startWatchdog();
    waitSampling(1500);
    return;
  }
  LOG.println(sensorBus == BUS_SD ? "[AS3935] Found on microSD slot (D2/D9)" : "[AS3935] Found on D4/D5");

  irqWired = tunSaved != 0xFF;                       // a saved cap means an earlier sweep measured pulses
  initSensor(tunSaved == 0xFF);                      // sweep once if never tuned, else apply the saved cap

  // Boot status
  char msg[32];
  if (lcoHz) snprintf(msg, sizeof(msg), "ANT %.1fk %s", lcoHz / 1000.0, rcoCalOk ? "CAL OK" : "CAL FAIL");
  else       snprintf(msg, sizeof(msg), "READY %s", rcoCalOk ? "CAL OK" : "CAL FAIL");
  drawBoot(msg, rcoCalOk ? C_GREEN : C_REDORG);
  startWatchdog();
  waitSampling(1500);

  LOG.println("[AS3935] Ready - polling, auto-tune active");
}

// -- Sensor poll (only when sensorOk) -------------------------------------
// INT_NH stays asserted while noisy: rate-limit raises, but keep postponing recovery/decay.
void onNoiseHigh() {
  // Rate-limit register changes, not warnings. The first alarm *at* 7 is already a fault.
  if (noiseFloor >= NF_MAX) {
    // An alarm raised between the REG0x03 read and the new floor is still the old one. Real noise answers again at once.
    if (millis() - nfLastRaise < NF_STALE_MS) return;    // also in a fault: it must not restart the hold
    noiseMaxMs = millis();                           // every one restarts the hold
    if (!noiseFault) {
      noiseFault = true;
      uiDirty = true;
      LOG.println("[NH] noise fault - readings not trustworthy");
      noiseFilterApply();
    }
  }
  if (millis() - nfLastRaise >= NF_RAISE_INTERVAL) {
    LOG.println("[NH] Noise floor too high");
    noiseEvents++;
    raiseNoiseFloor();
    nfLastRaise = millis();
  }
  senseLastAdj = millis();
  nfLastAdj = millis();
}

// -- Signal check (SIGNAL page) ----------------------------------------------------
// noiseFloor always holds what the chip has, so the config check and the status line stay right during the check.
static_assert(SIG_MIN == NF_MIN && SIG_MAX == NF_MAX && SIG_GOOD_MAX == NF_DEFAULT, "signal_check.h and FlashBee.h differ");

static bool sigStale = false;                        // IRQ was already high when the level changed: that alarm belongs to the old level
static void sigApply() {
  if (noiseFloor == sig.level) return;
  noiseFloor = sig.level;
  maskWrite(0x01, 0x70, noiseFloor << 4);
  sigStale = irqWired && digitalRead(IRQ_PIN) == HIGH;
}

void sigStart() {
  if (sig.reading()) sigPrev = sig.reading();
  sig.begin(millis());
  sigApply();
  uiDirty = true;
}

static void sigResult() {
  static uint8_t logged = 0;
  uint8_t r = sig.last[0];
  bool fault = r > NF_MAX;
  if (fault) noiseMaxMs = millis();
  if (r != NF_MAX && fault != noiseFault) {          // quiet only at the maximum: leave the fault as it is
    noiseFault = fault;
    LOG.println(fault ? "[NH] noise fault - readings not trustworthy" : "[NH] noise fault cleared");
  }
  if (sig.reading() != logged) {
    logged = sig.reading();
    if (logged) LOG.printf("[SIG] noise level %u of %u: %s\n", logged, SIG_MAX, signalName(signalRate(logged)));
  }
  uiDirty = true;
}

// Every sensor tick: start or stop with the page. On leaving, the automatic floor starts from the reading, not from
// wherever the scan was.
static void sigTick() {
  bool want = curPage == PAGE_SIGNAL && screenOn;
  if (want && !sigOn) {
    sigOn = true;
    sigFloor0 = noiseFloor;
    sigStart();
  } else if (!want && sigOn) {
    sigOn = false;
    uint8_t r = sig.reading();                       // 0 = left before the third scan (swiped past): keep the old floor
    if (!r) r = sigFloor0;
    noiseFloor = r > NF_MAX ? NF_MAX : r > NF_DEFAULT ? r : NF_DEFAULT;
    maskWrite(0x01, 0x70, noiseFloor << 4);
    nfDecay.reset();
    nfLastAdj = nfLastRaise = millis();              // an alarm still pending belongs to the level the check was at
    LOG.printf("[SIG] end, noise floor %u\n", noiseFloor);
    if (noiseFault) noiseMaxMs = millis();           // the hold starts again: no INT_NH was timed during the check
    noiseFilterApply();
  }
  if (!sigOn) return;
  if (noiseFloor != sig.level) { sigFloor0 = noiseFloor; sigStart(); }   // a re-init, profile change or filter reset moved the floor
  if (i2cFails) sig.hold(millis());
  else if (sig.tick(millis())) sigResult();
  sigApply();
}

void onDisturber() {
  LOG.println(PROFILES[profEff].freeze ? "[D] Disturber (sensitivity frozen)" : "[D] Disturber - desensitizing");
  disturbers++;
  desensitize();
  senseLastAdj = millis();
  // silent: no flash, no screen update
}

// REG0x03 is read every loop pass, except in IRQ mode: wire on D2 proven by the antenna sweep, sensor on the
// D4/D5 bus. Then it is read only when IRQ is HIGH and has been for AS3935_IRQ_WAIT_US (datasheet: wait 2 ms),
// or every IRQ_FALLBACK_MS as a net for a missed edge and for the I2C health check. INT_NH holds IRQ high while
// noisy: that reads every pass, as before, and onNoiseHigh rate-limits itself.
#define IRQ_FALLBACK_MS 500UL
static bool irqModeActive() {
#if USE_IRQ_TUNING
  return irqWired && sensorBus == BUS_WIRE;
#else
  return false;
#endif
}

// Decay timers: independent of REG0x03, run on every sensor tick.
static void sensorDecay() {
  uint32_t now = millis();
  if (now - senseLastAdj > SENSE_RECOVER_INTERVAL) {
    senseLastAdj = now;
    resensitize();
  }
  if (sigOn) return;                                 // the signal check moves the noise floor itself
  if (noiseFault && noiseHoldDone(millis(), noiseMaxMs)) {
    noiseFault = false;
    uiDirty = true;
    LOG.println("[NH] noise fault cleared");
  }
  nfDecay.tick(now);
  if (now - nfLastAdj > nfDecay.wait(noiseFloor, NF_DEFAULT)) {
    nfLastAdj = now;
    lowerNoiseFloor();
  }
}

// One AS3935 interrupt into the counters and the ring (every one, muted or not). extra: more SENSEV_FL_* bits.
// INT_NH in a row share one entry, so a noisy spell does not push the strikes out of the ring.
static void sensEvNote(uint8_t reason, uint32_t e, uint8_t d, uint8_t extra = 0) {
  uint32_t now = millis();
  uint32_t sinceWake = lastWakeMs ? now - lastWakeMs : SENSEV_NONE;
  bool slept = lastWakeMs && sinceWake < 60000UL;
  uint16_t seg = (lastSegIrq && lastWakeMs && sinceWake < 50UL) ? lastSegMs : SENSEV_SEG_NONE;   // this interrupt woke the board
  if (reason == 'L') {
    sevL++;
    if (screenOn) sevLScrOn++; else sevLScrOff++;
    if (lastWakeMs) {
      if (sinceWake < 2000UL) sevLw2++;
      if (sinceWake < 10000UL) sevLw10++;
      if (sinceWake < 60000UL) sevLw60++;
    }
    if (seg != SENSEV_SEG_NONE) sevSeg[seg < 50 ? 0 : seg < 200 ? 1 : seg < 500 ? 2 : 3]++;
  } else if (reason == 'D') sevD++;
  else sevNH++;
  if (sleepCycleOn && !screenOn && !(usbSeenMs && now - usbSeenMs < SLEEP_USB_IDLE_MS)) {   // battery time only, as in sleepCycleTick
    if (reason == 'L') scL[sleepCycleMode]++; else if (reason == 'D') scD[sleepCycleMode]++; else scNH[sleepCycleMode]++;
  }
  bool again = reason == 'N' && sevTotal && sevRing[(sevTotal - 1) % SENSEV_N].reason == 'N';
  if (!again) sevTotal++;
  SensEv& r = sevRing[(sevTotal - 1) % SENSEV_N];
  uint32_t nhRun = again ? r.energy + 1 : 1;
  r.upS = (uint32_t)(uptimeMs() / 1000ULL);
  r.sinceWakeMs = sinceWake;
  r.sinceRunMs = lastWakeMs ? now - sleepRunMs : SENSEV_NONE;
  r.energy = reason == 'L' ? e : reason == 'N' ? nhRun : 0;
  r.battMv = (uint16_t)battMv;
  r.reason = reason;
  r.dist = reason == 'L' ? d : 0xFF;
  r.flags = (screenOn ? SENSEV_FL_SCREEN : 0) | (slept ? SENSEV_FL_SLEPT : 0) | (sensorMuted ? SENSEV_FL_MUTED : 0) | extra;
  r.noise = (uint8_t)((noiseFloor & 7) | (noiseFault ? 8 : 0) | (watchdog << 4));
  r.segMs = seg;
}

// One sensor strike, from readInterrupt() or the `fault strike` test: muted, held back because of noise, or used,
// confirmed or not (confirm_gate.h). Decided before anything wakes the screen.
void sensorStrike(uint32_t e, uint8_t d) {
  bool held = !sensorMuted && strikeHeld(noiseFault, PROFILES[profEff].freeze);
  bool confirmed = gateConfirms(cgate, realStats, millis());
  sensEvNote('L', e, d, held ? SENSEV_FL_HELD : !sensorMuted && !confirmed ? SENSEV_FL_UNCONF : 0);
  // d: 0 = unknown, 1 = overhead, 0x3F = out of range
  if (sensorMuted) LOG.printf("[MUTED] sensor strike ignored: %u km, energy %lu\n", d, (unsigned long)e);
  else if (held) {                                   // no alert, record, wake or MQTT strike
    heldStrikes++;
    if (blHeld < 255) blHeld++;
    LOG.printf("[HELD] too noisy, strike not used: %u km, energy %lu (NF %u WD %u SR %u)\n",
               d, (unsigned long)e, noiseFloor, watchdog, spikeRej);
  } else {
    LOG.printf("[STRIKE] sensor: NF %u WD %u SR %u %s\n", noiseFloor, watchdog, spikeRej,
               confirmed ? "confirmed" : "unconfirmed (waits for a later strike)");
    if (confirmed) onRealStrike(e, d);
    else onUnconfirmedStrike(e, d);
  }
}

static void readInterrupt() {
  uint8_t intReg;
  sensorReadMs = millis();
  if (!readRegOk(0x03, intReg)) {                    // failure counted; 0xFF must not look like an event
    reg3Ok = false;
    blindTick(blindWatch, true, sensorReadMs);       // the chip may have cleared a strike that never arrived here
    return;
  }
  reg3Last = intReg;                                 // the config check reads MASK_DIST from here
  reg3Ok = true;
  uint8_t reason = intReg & 0x0F;
  bool stale = sigStale;
  sigStale = false;

  if (reason == 0x01 && sigOn) {                     // expected during the check: not an event
    if (!stale && sig.noise(millis())) sigResult();
    sigApply();
  } else if (reason == 0x01) {
    sensEvNote('N', 0, 0xFF);
    onNoiseHigh();
  } else if (reason == 0x04) {
    sensEvNote('D', 0, 0xFF);
    onDisturber();
  } else if (reason == 0x08) {
    if (!irqModeActive()) delay(5);                  // polling: let the result registers settle; the IRQ path already waited
    uint32_t e;
    uint8_t d;
    // The INT read released the IRQ, but energy and distance stay in their registers: try again. If all fail, the
    // strike still counts, with unknown distance (no countdown of its own).
    bool ok = false;
    for (int i = 0; i < 3 && !ok; i++) {
      if (i) delay(1);
      ok = readStrikeOk(e, d);
    }
    if (!ok) {
      e = 0;
      d = DIST_UNKNOWN;
      LOG.println("[I2C] strike read failed - counted with unknown distance");
      blindTick(blindWatch, true, millis());         // it may have been close: a running countdown must not end in green
    }
    sensorStrike(e, d);
  }
}

void pollSensor() {
  if (irqModeActive()) {
    uint32_t nowUs = micros();
    bool high = digitalRead(IRQ_PIN) == HIGH;
    if (!high) irqHighSeen = false;
    else if (!irqHighSeen) { irqHighSeen = true; irqHighUs = nowUs; }
    bool irqReady = high && (uint32_t)(nowUs - irqHighUs) >= AS3935_IRQ_WAIT_US;
    if (irqReady || (!high && millis() - sensorReadMs >= IRQ_FALLBACK_MS)) {   // fallback never inside the 2 ms
      readInterrupt();
      irqHighSeen = false;                           // still HIGH next pass (e.g. noise): wait 2 ms again
    }
  } else {
    readInterrupt();
  }
  sensorDecay();
}

// -- Sensor link: lost detection, recovery, config read-back ---------------------
// Lost: SENSOR_LOST_FAILS failed transfers in a row (i2cNote). Then every SENSOR_RETRY_MS: presence
// check, then the full init on the bus found at boot. Recovered only if the whole init had no failure.
void sensorRecover() {
  if (!sensorPresent()) return;
  uint32_t errs = i2cErrTotal;
  initSensor(false);
  if (i2cErrTotal != errs) return;                   // still failing: stay lost, try again later
  sensorLost = false;
  uiDirty = true;
  i2cFails = 0;
  LOG.println("[I2C] sensor back");
}

// Not found at boot (loose plug, slow start): look again every SENSOR_RETRY_MS, on the soldered bus only. A sensor that
// answers is taken over as a lost one, so sensorRecover() sets it up. Without an antenna sweep in NVS it runs polled, at
// the default cap, until the next boot.
static void sensorFindLate(uint32_t now) {
  if (now - sensorRetryMs < SENSOR_RETRY_MS) return;
  sensorRetryMs = now;
  sensorBus = BUS_WIRE;
  if (!sensorPresent()) { sensorBus = BUS_NONE; return; }
  LOG.println("[AS3935] Found on D4/D5 (late)");
  irqWired = tunSaved != 0xFF;
  sensorOk = sensorLost = true;
  uiDirty = true;
  sensorRecover();
}

// Every CONFIG_CHECK_MS: read back what we set. A chip that reset itself (brownout, ESD) answers with
// its defaults. Re-init only on a mismatch: a blind periodic re-init would clear the storm statistics.
void checkSensorConfig() {
  uint8_t r0, r1, r2, r8;
  if (!readRegOk(0x00, r0) || !readRegOk(0x01, r1) || !readRegOk(0x02, r2) || !readRegOk(0x08, r8)) return;
  uint8_t wantMask = PROFILES[profEff].maskDist;
  bool ok = (r0 & 0x3F) == (afeValue() & 0x3E)
         && (r1 & 0x7F) == (uint8_t)((noiseFloor << 4) | (watchdog & 0x0F))
         && (r2 & 0x3F) == (uint8_t)((mnlChip << 4) | (spikeRej & 0x0F))
         && (r8 & 0xEF) == tunCap                               // also no DISP_* bit left on: the chip would put a clock on IRQ (bit 4 is not ours)
         && (!reg3Ok || ((reg3Last >> 5) & 1) == wantMask);   // REG0x03 comes from the last poll: a second read would eat an interrupt
  if (ok) {
    if (!rcoCalOk) rcoCalOk = calibrateRCO();        // about 7 ms, once a minute until it works; clears no statistics
    return;
  }
  cfgReinitN++;
  LOG.printf("[AS3935] config lost - re-init (REG0=%02X REG1=%02X REG2=%02X REG8=%02X)\n", r0, r1, r2, r8);
  initSensor(false);
}

void sensorTick(uint32_t now) {
  if (!sensorOk) { sensorFindLate(now); return; }
  static bool lostShown = false;                     // a dark screen must not hide that nothing is listening (screenTick keeps it on)
  if (sensorLost != lostShown) {
    lostShown = sensorLost;
    if (sensorLost) {
      if (demoActive) exitDemo("sensor lost");
      screenWake("sensor lost");
    }
  }
  if (sensorLost) {
    if (now - sensorRetryMs >= SENSOR_RETRY_MS) { sensorRetryMs = now; sensorRecover(); }
    return;
  }
  sigTick();
  pollSensor();
  mnlTick();
  if (!sensorLost && now - cfgCheckMs >= CONFIG_CHECK_MS) { cfgCheckMs = now; checkSensorConfig(); }
}

// -- Reset filters ---------------------------------------------------------------
// Noise floor, WD and SR back to their minimums, chip statistics cleared (REG0x02 bit 6 CL_STAT
// high-low-high, per the datasheet), but not while an alert is on: in STATION the chip would then wait for five new
// strikes, and none of them would restart the countdown. MNL stays. The 30-30 countdown and the alert stage are NOT touched:
// no filter button may pretend it is safe. The 3 s hold on Records (resetRecords) is the one deliberate way
// to clear them.
void resetFilters() {
  noiseFloor = NF_DEFAULT;
  nfDecay.reset();
  watchdog = PROFILES[profEff].wd;
  spikeRej = PROFILES[profEff].sr;
  noiseFault = false;
  if (sensorOk) {
    applyWatchdogSpike();
    if (alertCompute(realStats, millis()) == ALERT_IDLE) {
      maskWrite(0x02, 0x40, 0x40);
      maskWrite(0x02, 0x40, 0x00);
      maskWrite(0x02, 0x40, 0x40);
    }
  }
  senseLastAdj = nfLastAdj = millis();
  nfLastRaise = millis() - NF_RAISE_INTERVAL;
  filtersMsgUntil = millis() + 1500;
  LOG.println("[SET] filters reset");
}

// -- Two-stage alert ---------------------------------------------------------------
const char* alertName(AlertStage a) {
  return a == ALERT_SHELTER ? "SHELTER" : a == ALERT_ACTIVITY ? "ACTIVITY" : "IDLE";
}

void alertUpdate(uint32_t now) {
  AlertStage next = alertCompute(*st, now);
  if (next == alertStage) return;
  // Format a reason only when logging a change.
  char why[40];
  if (st->clearRunning) snprintf(why, sizeof(why), "30-30 countdown");
  else if (next == ALERT_IDLE) snprintf(why, sizeof(why), "no strikes in 15 min");
  else {
    const HistSummary &h = histSummary(*st, now);
    int n = next == ALERT_SHELTER ? h.nearN : h.anyN;
    snprintf(why, sizeof(why), "%d%s strike%s in 15 min", n, h.capped ? "+" : "", n == 1 ? "" : "s");
  }
  LOG.printf("[ALERT] %s -> %s (%s%s)\n", alertName(alertStage), alertName(next), why, demoActive ? ", demo" : "");
  bool toShelter = next == ALERT_SHELTER;
  alertStage = next;
  uiDirty = true;
  if (toShelter) screenWake("shelter");
}

// A dark screen does not show that a noise fault switched the alerts off: light it once per long spell (noise_gate.h).
// It is no touch and no strike, and it holds nothing on: the usual timeout turns the screen off again.
static void noiseWakeCheck(uint32_t now) {
  bool blocked = demoActive || sensorMuted || sensorLost || !sensorOk;
  if (!noiseWakeTick(noiseWake, strikeHeld(noiseFault, PROFILES[profEff].freeze), blocked, screenOn, curPage == PAGE_MAIN, now))
    return;
  setPage(PAGE_MAIN, "too noisy");
  screenWake("too noisy");
}

// -- Loop ----------------------------------------------------------------
void loop() {
  loopStartUs = micros();
  esp_task_wdt_reset();
  if (!blInit) blStartInterval(millis());     // include strikes and wakes on the first loop pass
  CRUMB(CS_CONSOLE);
  consolePoll();
  crumb.pass++;
  crumb.upS = (uint32_t)(uptimeMs() / 1000ULL);   // also keeps the 64-bit uptime counter across millis wraps
  heapWatch();
  CRUMB(CS_TOUCH);
  touchPoll();
  handleTouch();

  if (demoActive) { CRUMB(CS_DEMO); demoTick(); }
  CRUMB(CS_SENSOR);
  sensorTick(millis());

  CRUMB(CS_STATS);
  uint32_t now = millis();
  binsAdvance(realStats, now);
  ageCap(realStats, now);
  gateAge(cgate, now);
  // Not while a strike waits (15 min at most): confirmed later, it may still belong to this storm (recordsOnStrike decides).
  if (stormSeen && !cgate.n && now - stormLastMs >= STORM_GAP_MS) { stormSeen = false; stormCount = 0; }
  // The countdown ends in this pass: check the chip's setup now, not up to a minute after a green message.
  if (realStats.clearRunning && now - realStats.clearFromMs >= CLEAR_MS && sensorOk && !sensorLost) checkSensorConfig();
  bool deaf = sensorDeaf();
  blindTick(blindWatch, deaf || !rcoCalOk || i2cFails, now);
  bool gapHidden = deaf || demoActive || cgate.n || alertStage == ALERT_SHELTER || curPage != PAGE_MAIN;   // Main cannot show NOT CLEAR now
  if (gapClearTick(blindWatch, realStats, gapHidden, now))
    LOG.printf("[CLEAR] 30 min since the last close strike%s\n", blindWatch.endGap ? " (sensor gap: not clear)" : "");
  if (demoActive) {
    binsAdvance(demoStats, now);
    ageCap(demoStats, now);
    if (clearTick(demoStats, now)) LOG.println("[DEMO] [CLEAR] 30 min since the last close strike");
  }
  CRUMB(CS_ALERT);
  alertUpdate(now);
  CRUMB(CS_SCREEN);
  noiseWakeCheck(millis());
  screenTick(millis());          // not `now`: alertUpdate() may just have woken the screen, and then lastActMs is later
  CRUMB(CS_UITICK);
  if (resetMsgUntil && (int32_t)(now - resetMsgUntil) >= 0) resetMsgUntil = 0;
  if (filtersMsgUntil && (int32_t)(now - filtersMsgUntil) >= 0) filtersMsgUntil = 0;
  f2bTick(now);
  navTick(now);
  CRUMB(CS_BATT);
  battTick(now);
  battLogTick(now);
  sleepCycleTick(now);
  CRUMB(CS_PERSIST);
  persistTick(now);
  CRUMB(CS_NET);
  netTick(now);
  heapWatch();
  CRUMB(CS_PROFILE);
  profileTick(now);

  CRUMB(CS_DRAW);
  drawUI();
  heapWatch();
  CRUMB(CS_HEALTH);
  healthTick(millis(), micros() - loopStartUs);
  restOrSleep();                 // 50 ms of touch sampling, or one light sleep (power.ino)
}
