// -- Battery: Round Display A0 divider on D0 (cell voltage / 2) ----------------------
// Percent comes from a piecewise-linear Li-ion discharge table: 100 % at 2100 mV (4.20 V), 0 % at BATT_CUT_MV
// (3.60 V, where the board switches off). The table values are a generic single-cell curve, not measured on this pack.
// Only valid with the KE switch ON.
// Outside 1500-2300 mV, or a noisy (floating) pin, means "no reading" and the screen shows "--".
// The reading is scaled by BATT_CAL_PERMILLE (calibrated so a full cell reads 100 %).

// Calibrated pin mV -> percent, linear between table points, clamped 0-100.
int battPctFromMv(uint32_t mv) {
  static_assert(BATT_CUT_MV < 1850, "the discharge table must end below its last fixed point");
  static const uint16_t MV[]  = {2100, 2050, 2000, 1950, 1900, 1850, BATT_CUT_MV};  // pin mV (battery V / 2)
  static const uint8_t  PCT[] = { 100,   90,   78,   62,   40,   15,           0};
  const int N = sizeof(MV) / sizeof(MV[0]);
  if (mv >= MV[0]) return PCT[0];
  if (mv <= MV[N - 1]) return PCT[N - 1];
  for (int i = 1; i < N; i++) {
    if (mv >= MV[i]) {
      int span = MV[i - 1] - MV[i];
      return PCT[i] + (int)(mv - MV[i]) * (PCT[i - 1] - PCT[i]) / span;
    }
  }
  return 0;
}

// One reading: BATT_SAMPLES samples averaged. raw = unscaled mV, avg = calibrated pin mV, spread = max - min.
// Returns true when it is a valid battery reading (in range, steady); false = "--" (no battery, KE switch off).
static bool battSample(uint32_t& raw, uint32_t& avg, uint32_t& spread) {
  uint32_t sum = 0, lo = UINT32_MAX, hi = 0;
  for (int i = 0; i < BATT_SAMPLES; i++) {
    uint32_t mv = analogReadMilliVolts(BATT_PIN);
    sum += mv;
    if (mv < lo) lo = mv;
    if (mv > hi) hi = mv;
  }
  raw = sum / BATT_SAMPLES;
  avg = raw * BATT_CAL_PERMILLE / 1000;
  spread = hi - lo;
  return battReadingValid(avg, spread);
}

void battTick(uint32_t now) {
  if (battEverRead && now - battLastRead < BATT_READ_MS) return;
  if (!strikeFlash.quiet(now)) return;
  battLastRead = now;
  battEverRead = true;

  uint32_t avg, spread;
  bool valid = battSample(battRawMv, avg, spread);       // battRawMv stays raw; avg is calibrated
  if (valid) {
    battMv = battMv ? (battMv * 3 + avg) / 4 : avg;      // light smoothing
    battPct = battPctFromMv(battMv);
  } else {
    battMv = 0;
    battPct = -1;
  }
  battLastCell = battCellSeen(avg, spread) ? avg : 0;
  // Cutoff: the unsmoothed average, BATT_CUT_READS cell readings in a row (battcut.h). A cell under BATT_MV_MIN shows
  // "--" but counts here; noisy samples or a steady reading under BATT_CELL_FLOOR_MV are no cell and never cut off.
  battCutRuns = battCutRunsNext(battCutRuns, avg, spread);
  if (battCutRuns >= BATT_CUT_READS) { battCutoff(); return; }   // on the board it does not return
  if (battLastLog == 0 || now - battLastLog >= BATT_LOG_MS) {
    battLastLog = now ? now : 1;
    if (valid) LOG.printf("[BATT] %lu mV (avg %lu, spread %lu) -> %d%%\n", (unsigned long)battMv,
                             (unsigned long)avg, (unsigned long)spread, battPct);
    else       LOG.printf("[BATT] no reading (avg %lu mV, spread %lu) - KE switch or battery OFF?\n",
                             (unsigned long)avg, (unsigned long)spread);
  }
}

// -- Low-battery cutoff -----------------------------------------------------------
// Below BATT_CUT_MV the AS3935 gets noisy and gives false strikes, and well below it floods strike reports and the board
// reboot-loops (battcut.h), so the firmware stops first: it closes the
// battery log, puts the sensor and the panel to sleep, holds the backlight low and the panel CS high through deep sleep, and
// wakes every BATT_CUT_CHECK_S. battResumeCheck() (the first thing in setup) reads the battery on those wakes without touching
// the screen or NVS: still low (also under BATT_MV_MIN) = sleep again, charged (or no cell seen) = the normal boot continues,
// as reset=DEEPSLEEP.
static void battCutHoldPins() {
  pinMode(BL_PIN, OUTPUT);   digitalWrite(BL_PIN, LOW);
  pinMode(TFT_CS, OUTPUT);   digitalWrite(TFT_CS, HIGH);
  gpio_hold_en((gpio_num_t)BL_PIN);
  gpio_hold_en((gpio_num_t)TFT_CS);
#if !SOC_GPIO_SUPPORT_HOLD_SINGLE_IO_IN_DSLP
  // C3 needs the global hold as well. C6 retains individual pads through deep sleep.
  gpio_deep_sleep_hold_en();
#endif
}

// The last thing on the screen. From here on it is fully dark and nothing is detected, which must not look like the
// normal screen timeout. The records are saved and the sensor is off before this runs.
static void battCutNotice() {
  if (screenOn) { screenDim = false; applyBrightness(); }
  else screenWake("battery empty");
  spr.fillSprite(C_BG);
  spr.drawCircle(CX, CY, 118, C_REDORG);
  spr.setTextDatum(MC_DATUM);
  spr.setTextSize(2);
  spr.setTextColor(C_WHITE, C_BG);
  spr.drawString("BATTERY EMPTY", CX, 84);
  spr.setTextColor(0xF800, C_BG);
  spr.drawString("NOT LISTENING", CX, 112);
  spr.setTextSize(1);
  spr.setTextColor(C_GREY, C_BG);
  spr.drawString("switching off now", CX, 140);
  spr.drawString("plug in the charger", CX, 154);
  spr.pushSprite(0, 0);
  for (int i = 0; i < 50; i++) { esp_task_wdt_reset(); delay(100); }
}

void battCutoff() {
  uint32_t mv = battLastCell ? battLastCell : battMv;
  LOG.printf("[BATT] cutoff: cell %.2f V below %.2f V - deep sleep, wakes every 10 min to check for a charger\n",
             2.0f * mv / 1000.0f, 2.0f * BATT_CUT_MV / 1000.0f);
  battLogNow(millis());
  persistFlush("cutoff");
  if (sensorOk && !sensorLost) maskWrite(0x00, 0x01, 0x01);   // AS3935 PWD = 1 (power down), the other bits stay
  battCutNotice();
  screenOn = false;
  ledcWrite(BL_PIN, 0);
  tft.writecommand(TFT_CMD_DISPOFF);
  tft.writecommand(TFT_CMD_SLPIN);
  delay(10);
  ledcDetach(BL_PIN);                                         // release the pin from the PWM before driving it
  battCutHoldPins();
  sleepDomainsKeep(false);                                    // deep sleep must not keep the XTAL or the CPU powered
  cutoffMagic = BATT_CUT_MAGIC;
  esp_sleep_enable_timer_wakeup(BATT_CUT_CHECK_S * 1000000ULL);
  esp_deep_sleep_start();
}

// First call in setup(). A cutoff wake: stay asleep while the cell is still low. Every other boot goes on.
void battResumeCheck() {
  if (esp_reset_reason() == ESP_RST_DEEPSLEEP && cutoffMagic == BATT_CUT_MAGIC) {
    analogReadResolution(12);
    uint32_t raw, avg, spread;
    battSample(raw, avg, spread);
    if (battStayCutOff(avg, spread)) {
      battCutHoldPins();                                      // the pads are still held: set the levels, then hold again
      sleepDomainsKeep(false);
      esp_sleep_enable_timer_wakeup(BATT_CUT_CHECK_S * 1000000ULL);
      esp_deep_sleep_start();
    }
  }
  cutoffMagic = 0;                                            // charged, or no cell seen (cell taken off, KE off): boot normally
  // On every boot, not only after a cutoff: a brown-out during a 10 min check resets the chip but keeps the pad holds,
  // and the board would then run with a dark screen. Harmless on a pad that is not held.
  gpio_hold_dis((gpio_num_t)BL_PIN);
  gpio_hold_dis((gpio_num_t)TFT_CS);
#if !SOC_GPIO_SUPPORT_HOLD_SINGLE_IO_IN_DSLP
  gpio_deep_sleep_hold_dis();
#endif
}

void battCutStatus() {
  char c[8] = "--";
  if (battLastCell) snprintf(c, sizeof(c), "%.2f", 2.0f * battLastCell / 1000.0f);
  LOG.printf("[BATT] cutoff at %.2f V, resume at %.2f V, low readings in a row=%u/%u, last cell=%s%s\n",
             2.0f * BATT_CUT_MV / 1000.0f, 2.0f * BATT_RESUME_MV / 1000.0f, battCutRuns, BATT_CUT_READS, c, battLastCell ? " V" : "");
}

// -- Battery run log (NVS ring, see FlashBee.h) ---------------------------------------
static void blKey(char* k, int chunk) { snprintf(k, 8, "bl%d", chunk & 0xFF); }  // k holds 8 bytes

void battLogLoad() {
  blMeta = { 0, 0, BLOG_MAGIC };
  if (!prefsOk || prefs.getBytesLength("blm") != sizeof(BattLogMeta)) return;
  BattLogMeta m;
  prefs.getBytes("blm", &m, sizeof(m));
  if (m.magic == BLOG_MAGIC && m.head < BLOG_N && m.count <= BLOG_N) blMeta = m;
}

// Read one chunk blob into buf (zeros when absent or the wrong size).
static void blReadChunk(int chunk, BattLogEntry* buf) {
  char k[8];
  blKey(k, chunk);
  memset(buf, 0, BLOG_CHUNK * sizeof(BattLogEntry));
  if (prefsOk && prefs.getBytesLength(k) == BLOG_CHUNK * sizeof(BattLogEntry))
    prefs.getBytes(k, buf, BLOG_CHUNK * sizeof(BattLogEntry));
}

static void blStartInterval(uint32_t now) {
  blStartMs = now; blLastMs = now; blScrMs = 0; blSlp0 = slpUs;
  blStrikes = blWakes = blTouch = 0; blFlags = 0; blHeld = blNoise = 0;
  blInit = true;
}

// Highest noise floor and WD, and any noise fault, in the open interval (BattLogEntry.noise).
static void blNoteNoise() {
  uint8_t nf = blNoise & 7, wd = blNoise >> 4;
  if (!sigOn && noiseFloor > nf) nf = noiseFloor;    // the signal check's scan is not the noise floor
  if (watchdog > wd) wd = watchdog;
  blNoise = (uint8_t)(nf | (blNoise & 8) | (noiseFault ? 8 : 0) | (wd << 4));
}

// Close the open interval as one entry (percentages relative to its real length) and start the next.
static void blWrite(uint32_t now) {
  uint32_t len = now - blStartMs;
  if (len == 0) { return; }
  BattLogEntry e;
  e.boot = (uint8_t)(bootCount & 0xFF);
  e.mv = battMv ? (uint8_t)constrain(((int)battMv - 1500) / 4, 0, 254) : 0xFF;
  uint64_t scr = (uint64_t)blScrMs * 100 / len;
  uint64_t slp = (slpUs - blSlp0) / 1000ULL * 100 / len;
  e.scrPct = scr > 100 ? 100 : (uint8_t)scr;
  e.slpPct = slp > 100 ? 100 : (uint8_t)slp;
  e.strikes = blStrikes > 255 ? 255 : (uint8_t)blStrikes;
  e.wakes = blWakes > 255 ? 255 : (uint8_t)blWakes;
  e.flags = (uint8_t)(blFlags | (cfg.bright & 3) << 6);
  if (!blFirstDone) { e.flags |= BLOG_FL_FIRST; e.extra = bootReason; }
  else e.extra = blTouch > 255 ? 255 : (uint8_t)blTouch;
  e.held = blHeld;
  blNoteNoise();
  e.noise = blNoise;
  blFirstDone = true;
  if (prefsOk) {
    BattLogEntry buf[BLOG_CHUNK];
    int slot = blMeta.head, chunk = slot / BLOG_CHUNK;
    char k[8];
    blKey(k, chunk);
    blReadChunk(chunk, buf);
    buf[slot % BLOG_CHUNK] = e;
    BattLogMeta m = blMeta;
    m.head = (uint16_t)((slot + 1) % BLOG_N);
    if (m.count < BLOG_N) m.count++;
    m.magic = BLOG_MAGIC;
    if (prefs.putBytes(k, buf, sizeof(buf)) != sizeof(buf) || prefs.putBytes("blm", &m, sizeof(m)) != sizeof(m))
      LOG.println("[BLOG] write failed");
    else blMeta = m;
  }
  blStartInterval(now);
}

void battLogTick(uint32_t now) {
  if (!blInit) { blStartInterval(now); return; }
  if (screenOn) blScrMs += now - blLastMs;
  blLastMs = now;
  if (wifiState == WIFI_ST_UP) blFlags |= BLOG_FL_WIFI;
  if (usbSeenMs && now - usbSeenMs < SLEEP_USB_IDLE_MS) blFlags |= BLOG_FL_USB;
  if (alertStage == ALERT_SHELTER) blFlags |= BLOG_FL_SHELTER;
  if (alertStage == ALERT_ACTIVITY) blFlags |= BLOG_FL_ACTIVITY;
  if (demoActive) blFlags |= BLOG_FL_DEMO;
  blNoteNoise();
  if (now - blStartMs >= BLOG_INTERVAL_MS && !otaActive) blWrite(now);
}

void battLogNow(uint32_t now) {
  if (!blInit) blStartInterval(now);
  if (screenOn) blScrMs += now - blLastMs;
  blLastMs = now;
  blWrite(now);
}

void battLogReset(uint32_t now) {
  if (prefsOk) {
    prefs.remove("blm");
    for (int c = 0; c < BLOG_N / BLOG_CHUNK; c++) { char k[8]; blKey(k, c); prefs.remove(k); }
  }
  blMeta = { 0, 0, BLOG_MAGIC };
  blStartInterval(now);
}

void battLogStatus(const char* tag) {
  uint32_t now = millis();
  uint32_t el = blInit ? now - blStartMs : 0;
  LOG.printf("%s battlog entries=%u/%u interval=%lum next in %lus\n", tag, blMeta.count, BLOG_N,
             (unsigned long)(BLOG_INTERVAL_MS / 60000UL), (unsigned long)(el >= BLOG_INTERVAL_MS ? 0 : (BLOG_INTERVAL_MS - el) / 1000UL));
}

// Every stored entry, oldest first, then one summary per boot. Serial only (a long dump; not for the MQTT log queue).
void battLogDump() {
  usbDumpBegin();
  BattLogEntry buf[BLOG_CHUNK];
  int loaded = -1;
  uint32_t tMin = 0, n = 0, sumScr = 0, sumSlp = 0, sumStr = 0, sumHeld = 0;
  int startMv = -1, endMv = -1, curBoot = -1;
  auto cellV = [](int mv) { return 2.0f * (1500 + 4 * mv) / 1000.0f; };
  auto summary = [&]() {
    if (n == 0) return;
    char a[10] = "--", b[10] = "--";
    if (startMv >= 0) snprintf(a, sizeof(a), "%.2f", cellV(startMv));
    if (endMv >= 0) snprintf(b, sizeof(b), "%.2f", cellV(endMv));
    uint32_t mins = n * (BLOG_INTERVAL_MS / 60000UL);
    usbDumpf("[BLOG] boot %d: %lu entries = %luh%02lu, cell %sV -> %sV, screen on %lu%%, asleep %lu%%, strikes %lu, held %lu\n",
                  curBoot, (unsigned long)n, (unsigned long)(mins / 60), (unsigned long)(mins % 60), a, b,
                  (unsigned long)(sumScr / n), (unsigned long)(sumSlp / n), (unsigned long)sumStr, (unsigned long)sumHeld);
  };
  int oldest = (blMeta.head - blMeta.count + BLOG_N) % BLOG_N;
  if (blMeta.count == 0) usbDumpf("[BLOG] empty\n");
  for (int i = 0; i < blMeta.count && usbDumpOk; i++) {
    int slot = (oldest + i) % BLOG_N;
    if (slot / BLOG_CHUNK != loaded) { loaded = slot / BLOG_CHUNK; blReadChunk(loaded, buf); }
    const BattLogEntry& e = buf[slot % BLOG_CHUNK];
    bool first = e.flags & BLOG_FL_FIRST;
    if (first || e.boot != curBoot) {
      if (first || curBoot >= 0) summary();
      n = sumScr = sumSlp = sumStr = sumHeld = 0; startMv = endMv = -1; curBoot = e.boot; tMin = 0;
    }
    tMin += BLOG_INTERVAL_MS / 60000UL;
    n++; sumScr += e.scrPct; sumSlp += e.slpPct; sumStr += e.strikes; sumHeld += e.held;
    if (e.mv != 0xFF) { if (startMv < 0) startMv = e.mv; endMv = e.mv; }
    char cell[10] = "--", tail[40];
    if (e.mv != 0xFF) snprintf(cell, sizeof(cell), "%.2fV", cellV(e.mv)); else strcpy(cell, "--");
    if (first) snprintf(tail, sizeof(tail), "NEW BOOT reset=%s", resetName(e.extra));
    else snprintf(tail, sizeof(tail), "touch=%u", e.extra);
    usbDumpf("[BLOG] %d boot=%u t=+%lum cell=%s scr=%u%% sleep=%u%% strikes=%u held=%u nf=%u wd=%u wakes=%u %s%s%s%s%s%s%s bright=%u\n",
                  i, e.boot, (unsigned long)tMin, cell, e.scrPct, e.slpPct, e.strikes,
                  e.held, e.noise & 7, e.noise >> 4, e.wakes, tail,
                  (e.flags & BLOG_FL_WIFI) ? " wifi" : "", (e.flags & BLOG_FL_USB) ? " usb" : "",
                  (e.flags & BLOG_FL_SHELTER) ? " shelter" : "", (e.flags & BLOG_FL_ACTIVITY) ? " activity" : "",
                  (e.flags & BLOG_FL_DEMO) ? " demo" : "", (e.noise & 8) ? " noisy" : "", e.flags >> 6);
  }
  summary();
  usbDumpEnd();
}
