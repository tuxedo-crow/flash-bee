// -- Settings and lifetime records in NVS (Preferences namespace "flashbee") ----------
// Keys: miles (u8), bright (u8 0-2), rot (u8 0-3, screen rotation), scr (u8 0-5, screen-off timeout index),
//       prof (u8, ProfileMode 0-2: AUTO/STATION/PORTABLE; STORMCHASE is never saved),
//       network (net.ino): wSsid wPass otaPass mHost mPort mUser mPass mPfx haDisc net.
//       gain and mnl are old keys: the profile decides both now, they are ignored (and left in place).
//       bootCount, crashCount (u32), lastCrash (u8): restart diagnostics, written once per boot; brownCount (u32) on a brown-out only.
//       blm (blob, BattLogMeta), bl0..bl11 (blobs of 24 BattLogEntry): the battery run log (battery.ino); kept by factoryReset and diag reset.
//       crumb (blob, struct Crumb): where the loop was at the last crash; written on a crash boot only.
//       tunCap (u8 0-15, antenna TUN_CAP; absent = never tuned), lcoHz (u32, LCO measured at that cap).
//       splash (string, max 31 chars: owner dedication line on the boot splash; kept by factoryReset like tunCap).
//       rClose (u8 km code, 0 = none), rEnergy (u32), rStormMax (u32), rTotal (u32), rStorms (u32).
// Writes are deferred: a change is written at most once per NVS_MIN_INTERVAL_MS (10 s), only the
// keys that changed. persistFlush() writes at once (leaving Settings, resetting records).

static constexpr uint8_t BRIGHT_DUTY[3] = { 160, 200, 255 };
static_assert(BRIGHT_DUTY[0] >= QUIET_DUTY_MIN, "LOW brightness is in the AS3935 noisy range");
static_assert(SCREEN_OFF_GLOW >= QUIET_DUTY_MIN, "screen-off glow is in the AS3935 noisy range");
static const char* const BRIGHT_NAME[3] = { "LOW", "MED", "HIGH" };
static const uint32_t SCR_MS[SCR_COUNT] = { 30000UL, 60000UL, 120000UL, 300000UL, 600000UL, 0 };   // 0 = never
static const char* const SCR_NAME[SCR_COUNT] = { "30 SEC", "1 MIN", "2 MIN", "5 MIN", "10 MIN", "NEVER" };

void loadPrefs() {
  prefsOk = prefs.begin("flashbee", false);
  if (!prefsOk) {
    LOG.println("[SET] NVS open failed - defaults, nothing saved");
    return;
  }
  uint8_t pm = prefs.getUChar("prof", PM_AUTO);
  profSaved = pm <= PM_PORTABLE ? (ProfileMode)pm : PM_AUTO;
  cfg.miles  = prefs.getUChar("miles", USE_MILES) ? 1 : 0;
  cfg.bright = prefs.getUChar("bright", 2);
  if (cfg.bright > 2) cfg.bright = 2;
  cfg.rot = prefs.getUChar("rot", 0);
  if (cfg.rot > 3) cfg.rot = 0;
  cfg.scr = prefs.getUChar("scr", SCR_DEFAULT);
  if (cfg.scr >= SCR_COUNT) cfg.scr = SCR_DEFAULT;
  rec.closestKm = prefs.getUChar("rClose", 0);
  rec.maxEnergy = prefs.getULong("rEnergy", 0);
  rec.stormMax  = prefs.getULong("rStormMax", 0);
  rec.total     = prefs.getULong("rTotal", 0);
  rec.storms    = prefs.getULong("rStorms", 0);
  uint8_t tc = prefs.getUChar("tunCap", 0xFF);
  if (tc <= 15) { tunSaved = tc; tunCap = tc; lcoHz = prefs.getULong("lcoHz", 0); }
  prefs.getString("splash", splashText, sizeof(splashText));   // absent = empty (buffer left untouched)
  splashText[sizeof(splashText) - 1] = '\0';
  savedCfg = cfg;
  savedRec = rec;
  LOG.printf("[SET] profile %s, units %s, brightness %s, rot %u, screen off %s\n", PMODE_NAME[profSaved],
                cfg.miles ? "mi" : "km", BRIGHT_NAME[cfg.bright], cfg.rot, SCR_NAME[cfg.scr]);
  LOG.printf("[REC] loaded: closest %u km, energy %lu, storm max %lu, total %lu, storms %lu\n",
                rec.closestKm, (unsigned long)rec.maxEnergy, (unsigned long)rec.stormMax,
                (unsigned long)rec.total, (unsigned long)rec.storms);
}

// Antenna tuning result: written at once (rare, and a reboot must find it).
void saveTune() {
  tunSaved = tunCap;
  if (!prefsOk) { LOG.println("[ANT] NVS not open - tuning not saved"); return; }
  prefs.putUChar("tunCap", tunCap);
  prefs.putULong("lcoHz", lcoHz);
  LOG.printf("[ANT] saved cap %u (%lu Hz) to NVS\n", tunCap, (unsigned long)lcoHz);
}

bool cfgDirty() {
  return cfg.miles != savedCfg.miles || cfg.bright != savedCfg.bright    // indoor and mnl are live profile values: never saved
      || cfg.rot != savedCfg.rot || cfg.scr != savedCfg.scr;
}

bool recDirty() {
  return rec.closestKm != savedRec.closestKm || rec.maxEnergy != savedRec.maxEnergy
      || rec.stormMax != savedRec.stormMax || rec.total != savedRec.total || rec.storms != savedRec.storms;
}

void persistWrite(const char* why) {
  bool c = cfgDirty(), r = recDirty();
  if (!c && !r) return;
  CRUMB(CS_PERSIST);
  CRUMB_EVT(CE_NVS);
  nvsLastWrite = millis();
  if (!prefsOk) return;
  // Remember only successful writes. A failed key stays dirty for the next deferred flush.
  auto saveByte = [](const char* key, uint8_t value, uint8_t &saved) {
    if (value != saved && prefs.putUChar(key, value) == sizeof(value)) saved = value;
  };
  auto saveCount = [](const char* key, uint32_t value, uint32_t &saved) {
    if (value != saved && prefs.putULong(key, value) == sizeof(value)) saved = value;
  };
  if (c) {
    saveByte("miles", cfg.miles, savedCfg.miles);
    saveByte("bright", cfg.bright, savedCfg.bright);
    saveByte("rot", cfg.rot, savedCfg.rot);
    saveByte("scr", cfg.scr, savedCfg.scr);
    LOG.printf("[SET] %s (%s)\n", cfgDirty() ? "save failed" : "saved", why);
  }
  if (r) {
    saveByte("rClose", rec.closestKm, savedRec.closestKm);
    saveCount("rEnergy", rec.maxEnergy, savedRec.maxEnergy);
    saveCount("rStormMax", rec.stormMax, savedRec.stormMax);
    saveCount("rTotal", rec.total, savedRec.total);
    saveCount("rStorms", rec.storms, savedRec.storms);
    LOG.printf("[REC] %s (%s)\n", recDirty() ? "save failed" : "saved", why);
  }
}

void persistTick(uint32_t now) {
  if (!prefsOk || now - nvsLastWrite < NVS_MIN_INTERVAL_MS) return;
  persistWrite("deferred");
}

void persistFlush(const char* why) { persistWrite(why); }

// Real strikes only (called from onRealStrike: the sensor or the console, never the demo).
void recordsOnStrike(uint32_t e, uint8_t d, uint32_t now) {
  rec.total++;
  if (!stormSeen || now - stormLastMs >= STORM_GAP_MS) {
    rec.storms++;
    stormCount = 0;
    LOG.printf("[REC] new storm (#%lu lifetime)\n", (unsigned long)rec.storms);
  }
  stormSeen = true;
  stormLastMs = now;
  stormCount++;
  if (stormCount > rec.stormMax) {
    rec.stormMax = stormCount;
    if (stormCount > 1) LOG.printf("[REC] biggest storm: %lu strikes\n", (unsigned long)stormCount);
  }
  if (d != DIST_OOR && d != DIST_UNKNOWN && (rec.closestKm == 0 || d < rec.closestKm)) {
    rec.closestKm = d;
    LOG.printf("[REC] closest strike: %u km\n", d);
  }
  if (e > rec.maxEnergy) {
    rec.maxEnergy = e;
    LOG.printf("[REC] strongest strike: %lu\n", (unsigned long)e);
  }
}

void resetRecords() {
  burstLeft = 0;                 // a running test burst would fill them again
  rec = Records{};
  stormSeen = false;
  stormCount = 0;
  // Also drop the live real-strike session (history, bins, ticker, 30-30 countdown, ALL CLEAR banner), as a
  // reboot would. The demo's Stats are not touched. alertUpdate() logs the SHELTER/ACTIVITY -> IDLE change.
  memset(&realStats, 0, sizeof(realStats));
  histInvalidate(realStats);
  gateReset(cgate);
  blindWatch.endGap = false;
  LOG.println("[REC] reset (records, strike history and 30-30 countdown cleared)");
  alertUpdate(millis());
  persistFlush("reset");
  resetMsgUntil = millis() + 2500;
}

void applyBrightness() {
  ledcWrite(BL_PIN, screenOn ? BRIGHT_DUTY[screenDim ? 0 : cfg.bright] : blGlow);   // never the saved level behind a sleeping panel
}

const char* brightName() { return BRIGHT_NAME[cfg.bright]; }

// -- Screen power ----------------------------------------------------------------
// Off = backlight duty 0, then DISPOFF and SLPIN to the panel; the backlight then comes back at SCREEN_OFF_GLOW,
// because the AS3935 gives false strikes with it off or low (not while light sleep is allowed: the PWM stops there
// and the pin could freeze high). Wake = backlight 0, SLPOUT, 120 ms, DISPON, one frame pushed, then the backlight.
// drawUI() does nothing while the screen is off.
const char* scrName() { return SCR_NAME[cfg.scr]; }

static uint8_t glowWanted() { return sleepEnabled ? 0 : SCREEN_OFF_GLOW; }

void screenOff() {
  if (!screenOn) return;
  CRUMB(CS_SCREEN);
  CRUMB_EVT(CE_SCR_OFF);
  screenOn = false;
  ledcWrite(BL_PIN, 0);
  tft.writecommand(TFT_CMD_DISPOFF);
  tft.writecommand(TFT_CMD_SLPIN);
  blGlow = glowWanted();
  if (blGlow) {
    delay(120);                                    // light nothing until the panel is asleep
    applyBrightness();
  }
  LOG.printf("[SCREEN] off (no touch or strike for %s)%s\n", scrName(), blGlow ? ", glow on" : "");
}

// Every pass, before restOrSleep() can sleep (so `sleep on` takes the glow away first): follow `sleep on|off`.
void glowTick() {
  uint8_t duty = screenOn ? 0 : glowWanted();
  if (duty == blGlow) return;
  blGlow = duty;
  if (screenOn) return;
  applyBrightness();
  if (!duty) delay(1);                                    // the PWM takes a new duty at its next period (200 us)
  LOG.printf("[SCREEN] glow %u (%s)\n", duty, duty ? "light sleep off" : "light sleep on");
}

// Any activity (strike, touch, console draw command, SHELTER) lands here. Cheap when already on.
void screenWake(const char* why) {
  lastActMs = millis();
  if (screenOn) return;
  CRUMB(CS_SCREEN);
  CRUMB_EVT(CE_SCR_ON);
  blGlow = 0;
  ledcWrite(BL_PIN, 0);                            // dark until the fresh frame is on the panel
  tft.writecommand(TFT_CMD_SLPOUT);
  delay(120);                                      // the panel needs 120 ms after SLPOUT
  tft.writecommand(TFT_CMD_DISPON);
  screenOn = true;
  screenDim = false;
  if (blWakes < 255) blWakes++;
  if (!strcmp(why, "touch") && blTouch < 255) blTouch++;
  uiDirty = true;
  drawUI();                                        // a fresh frame before the light comes on
  applyBrightness();
  LOG.printf("[SCREEN] on (%s)\n", why);
}

// The minute after a countdown has ended (clear_gate.h).
static bool clearMsgDue() { return alertStage == ALERT_IDLE && curPage == PAGE_MAIN; }

// Green ALL CLEAR: the sensor works now, and worked for the whole countdown.
bool showClearBanner() {
  if (demoActive) return clearMsgDue() && demoStats.clearDoneShow;
  return clearMsgDue() && clearGreen(blindWatch, realStats) && !sensorDeaf() && !noiseFault && rcoCalOk;
}

// Orange instead: strikes were not used for a part of the countdown, so nobody knows. Also in ACTIVITY: far strikes are
// common when a storm moves away.
static bool clearGapDue() { return alertStage != ALERT_SHELTER && !demoActive && clearOrange(blindWatch, realStats); }
bool showClearGap() { return clearGapDue() && curPage == PAGE_MAIN; }

void screenTick(uint32_t now) {
  if (!screenOn) return;
  uint32_t idle = min(now - lastTouchMs, now - lastActMs);
  bool shelter = alertStage == ALERT_SHELTER;
  bool held = screenHeld(shelter, !demoActive && (cgate.n || sensorLost || !sensorOk));   // the demo behaves as without the waiting real strikes
  // The ordinary screen timeout has usually elapsed by the time a 30-minute countdown ends.
  // On another page the screen stays on until Main comes back and shows the orange message.
  bool clearMsg = showClearBanner() || (clearGapDue() && clearOrangeHolds(blindWatch, realStats, sensorDeaf(), now));
  if (!clearMsg && !ts.down && f2b.state != F2B_TIMING && screenTimedOut(SCR_MS[cfg.scr], idle, held)) {
    screenOff();
    return;
  }
  bool dim = shelterDim(held, SCR_MS[cfg.scr] == 0, idle);
  if (dim != screenDim) {                          // back to full in the same pass as the touch or strike, before the draw
    screenDim = dim;
    applyBrightness();
    if (dim) LOG.printf("[SCREEN] dimmed (%s, no touch or strike for 3 min)\n", shelter ? "SHELTER" : cgate.n ? "strike not yet confirmed" : sensorOk ? "sensor lost" : "no sensor");
    else LOG.println("[SCREEN] full brightness");
  }
}

// -- Restart diagnostics and watchdog ---------------------------------------------------
const char* resetName(uint8_t r) {
  switch (r) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_SW:        return "SW";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_USB:       return "USB";
    case ESP_RST_EXT:       return "EXT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    default:                return "UNKNOWN";
  }
}

static const char* const CRUMB_STAGE[CS_COUNT] = { "boot", "console", "touch", "demo", "sensor", "stats", "alert", "screen",
  "uitick", "battery", "persist", "net", "ota", "profile", "draw", "push", "health", "rest", "sleep", "shot" };
static const char* const CRUMB_EVTN[CE_COUNT] = { "none", "strike", "touch", "page", "scr-on", "scr-off", "wake", "nvs", "cmd", "ota" };

const char* crumbStageName(uint8_t s) { return s < CS_COUNT ? CRUMB_STAGE[s] : "?"; }

// "stage=... page=n up=Ns evt=... pass=n net=busy|idle" for a valid crumb.
void crumbText(const Crumb& c, char* b, size_t n) {
  snprintf(b, n, "stage=%s page=%u up=%lus evt=%s pass=%lu net=%s",
           c.stage < CS_COUNT ? CRUMB_STAGE[c.stage] : "?", c.page, (unsigned long)c.upS,
           c.evt < CE_COUNT ? CRUMB_EVTN[c.evt] : "?", (unsigned long)c.pass, c.net ? "busy" : "idle");
}

// Once per boot: log the reset reason and keep the counters in NVS.
void bootDiag() {
  esp_reset_reason_t r = esp_reset_reason();
  bootReason = (uint8_t)r;
  LOG.printf("[BOOT] build %s %s\n", BUILD_GIT, BUILD_DATE);
  LOG.printf("[BOOT] reset reason: %s\n", resetName((uint8_t)r));
  bool crash = (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT);
  // The RTC crumb is only trusted after a crash reset with the magic intact; on power-on RTC_NOINIT is garbage.
  bool crumbOk = crash && crumb.magic == CRUMB_MAGIC && crumb.stage < CS_COUNT && crumb.evt < CE_COUNT;
  Crumb last = crumb;
  memset(&crumb, 0, sizeof(crumb));                   // fresh crumb for this boot
  crumb.magic = CRUMB_MAGIC;
  if (crumbOk) {
    char cb[96];
    crumbText(last, cb, sizeof(cb));
    LOG.printf("[BOOT] last crumb: %s\n", cb);
  }
  // The heap ring survives every reset except power loss (RTC_NOINIT is garbage then); a crash boot prints it.
  bool heapOk = r != ESP_RST_POWERON && r != ESP_RST_BROWNOUT && heapRecValid();
  if (!heapOk) { heapRecClear(); memset(&heapFail, 0, sizeof(heapFail)); heapFail.magic = HEAPLOW_MAGIC; }
  else if (heapFail.magic != HEAPLOW_MAGIC) { memset(&heapFail, 0, sizeof(heapFail)); heapFail.magic = HEAPLOW_MAGIC; }
  heapFailSeen = heapFail.count;
  if (crash && heapOk) heapLowPrint("[BOOT]", true);
  if (!prefsOk) { if (crumbOk) crumbSaved = last; return; }
  if (prefs.getBytesLength("crumb") == sizeof(Crumb)) prefs.getBytes("crumb", &crumbSaved, sizeof(Crumb));
  if (crumbOk) { crumbSaved = last; prefs.putBytes("crumb", &last, sizeof(Crumb)); }
  bootCount = prefs.getULong("bootCount", 0) + 1;
  crashCount = prefs.getULong("crashCount", 0);
  lastCrash = prefs.getUChar("lastCrash", 0);
  brownCount = prefs.getULong("brownCount", 0);
  if (r == ESP_RST_BROWNOUT) prefs.putULong("brownCount", ++brownCount);
  if (crash) { crashCount++; lastCrash = (uint8_t)r; }
  prefs.putULong("bootCount", bootCount);
  if (crash) { prefs.putULong("crashCount", crashCount); prefs.putUChar("lastCrash", lastCrash); }
}

// Backstop: any hang longer than WDT_TIMEOUT_MS reboots the device (the task watchdog panics).
void startWatchdog() {
  esp_task_wdt_config_t wcfg = { .timeout_ms = WDT_TIMEOUT_MS, .idle_core_mask = 0, .trigger_panic = true };
  if (esp_task_wdt_reconfigure(&wcfg) == ESP_ERR_INVALID_STATE) esp_task_wdt_init(&wcfg);
  esp_task_wdt_add(NULL);   // the loop task
}

// Test console: zero the restart diagnostics (RAM and NVS).
void diagReset() {
  bootCount = 0; crashCount = 0; lastCrash = 0; brownCount = 0;
  memset(&crumbSaved, 0, sizeof(crumbSaved));
  if (prefsOk) {
    prefs.remove("crumb");
    prefs.putULong("bootCount", 0);
    prefs.putULong("crashCount", 0);
    prefs.putUChar("lastCrash", 0);
    prefs.remove("brownCount");
  }
  LOG.println("[DIAG] reset");
}

// Test console: first-boot state (records, settings, profile AUTO, diagnostics), written to NVS at once. Network settings stay (wifi forget),
// and so do the antenna tuning and the splash text (an owner label: `splash off` clears it). The console command restarts
// the board afterwards, which also ends the RAM-only test states (mute, burst, fault, sleep on, demo).
void factoryReset() {
  resetRecords();
  cfg.miles = USE_MILES;
  cfg.bright = 2;
  cfg.rot = 0;
  cfg.scr = SCR_DEFAULT;
  tft.setRotation(0);
  tft.fillScreen(C_BG);
  profileSetMode(PM_AUTO, "factory");               // gain, MNL and the chip knobs follow the profile
  applyBrightness();
  diagReset();
  persistFlush("factory");
}
