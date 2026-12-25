// -- Serial test console and health line ---------------------------------------------------
// Line commands over USB serial for automated stress tests (see README "Test console").
// Every command prints "[CON] ok <cmd>" or "[CON] err <reason>". Nothing here blocks loop()
// except `hang` (on purpose) and the `shot` dump. Events go through the same handlers as real
// input: onRealStrike, onDisturber, onNoiseHigh, dispatchTouch, setGain/setUnits/setBright.

static void conOk(const char* cmd)  { LOG.printf("[CON] ok %s\n", cmd); }
static void conErr(const char* why) { LOG.printf("[CON] err %s\n", why); }
static void conErrMqtt() { LOG.println("[CON] not allowed over MQTT"); }

// Whole-string integer parse within [lo, hi].
static bool parseInt(const char* s, long lo, long hi, long &out) {
  if (!s || !*s) return false;
  char* end;
  long v = strtol(s, &end, 10);
  if (*end != '\0' || v < lo || v > hi) return false;
  out = v;
  return true;
}

static bool validDist(long km) {
  if (km == DIST_OOR || km == DIST_UNKNOWN) return true;
  for (size_t i = 0; i < sizeof(DIST_CODES); i++) if (DIST_CODES[i] == km) return true;
  return false;
}

// -- Long dumps (`shot`, `battlog`, `mqtt dump`): USB only -------------------------------------
// They wait for the computer instead of dropping bytes. If it stops reading (a script that was closed), every write to the
// full buffer waits 20 x the timeout (core 3.3.10), so the first short write ends the dump: without that the sensor is
// not read for minutes, or the 8 s watchdog reboots the board and a live SHELTER is gone.
static void usbDumpBegin() { usbDumpOk = true; Serial.setTxTimeoutMs(20); }

static void usbDump(const char* s, size_t n) {
  if (!usbDumpOk || !n) return;
  esp_task_wdt_reset();
  usbDumpOk = Serial.write((const uint8_t*)s, n) == n;
}

void usbDumpf(const char* fmt, ...) {
  char b[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(b, sizeof(b), fmt, ap);
  va_end(ap);
  if (n > 0) usbDump(b, min((size_t)n, sizeof(b) - 1));
}

static void usbDumpEnd() {
  Serial.setTxTimeoutMs(1);
  if (!usbDumpOk) LOG.println("[CON] dump stopped: nobody reads the port");
}

// The text after the first `skip` words of the raw line (spaces kept): wifi / ota / mqtt values may contain spaces.
static const char* conRest(const char* raw, int skip) {
  const char* p = raw;
  for (int i = 0; i < skip; i++) {
    while (*p == ' ' || *p == '\t') p++;
    while (*p && *p != ' ' && *p != '\t') p++;
  }
  while (*p == ' ' || *p == '\t') p++;
  return p;
}

static void conHelp() {
  LOG.println("[CON] commands: help status strike <km> <energy> | burst <n> <ms>|stop | dist noise | mute on|off");
  LOG.println("[CON] page <0-6> next prev | tap <x> <y> | swipe l|r | hold <x> <y> | demo on|off");
  LOG.println("[CON] set gain in|out | set units mi|km | set bright 0|1|2 | set rot 0-3 | records resetrec");
  LOG.println("[CON] set mnl 0-3 | set scr 0-5 (30s 1m 2m 5m 10m never) | resetfilters  (set gain / set mnl: live override, not saved)");
  LOG.println("[CON] profile [auto|station|portable|stormchase]  (stormchase is never saved)");
  LOG.println("[CON] wifi [ssid <name>|pass <pw>|on|off|forget] | ota [pass <pw>|forget] | ha [on|off]");
  LOG.println("[CON] mqtt [host|port|user|pass|prefix <value>|forget|dump] | mqttcmd <line> (test: run a line as if from MQTT)");
  LOG.println("[CON] splash | splash <text up to 31 chars> | splash off | splash show  (boot dedication line, saved; show = draw it for 5 s)");
  LOG.println("[CON] tune  (sweep the antenna cap on the IRQ wire, save it, ~4 s)");
  LOG.println("[CON] sleep | sleep on|off | sleep usb on|off | sleep cycle on|off  (cycle = test, needs sleep on: 10 min each of plain light sleep and allon (the normal sleep), counts INT_L with the screen off on battery; light sleep while the screen is off; usb on = test: sleep with a USB host; not saved)");
  LOG.println("[CON] fault i2c on|off | fault nh | fault cfg | fault netstall <s>");
  LOG.println("[CON] fault strike <km> <energy>  (test: a sensor strike: muted, held in noise, or used and recorded)");
  LOG.println("[CON] heaplow | heaplow reset  (minimum-free-heap lows: when, which stage, what the net task did)");
  LOG.println("[CON] battlog | battlog now | battlog reset  (battery run log in NVS, one entry per 10 min, 48 h; now = save the open interval; reset = erase)");
  LOG.println("[CON] sensev | sensev reset  (AS3935 interrupt counters and the last 16 events, timed against light-sleep wakes; RAM only)");
  LOG.println("[CON] battcut | battcut test  (low-battery cutoff state; test = run the cutoff now: deep sleep, wakes every 10 min, resumes above 3.80 V)");
  LOG.println("[CON] diag reset | factory (then restarts) flush hang shot rst");
  LOG.println("[CON] km codes: 0 (unknown) 1 5 6 8 10 12 14 17 20 24 27 31 34 37 40 63 (out of range); energy 0..2097151");
}

// `sensev`: the counters, then the ring oldest first (one line each).
static void sensEvPrint() {
  LOG.printf("[SENSEV] intL=%lu (after wake <2s=%lu <10s=%lu <60s=%lu) intD=%lu intNH=%lu intL screenOn=%lu screenOff=%lu events=%lu\n",
             (unsigned long)sevL, (unsigned long)sevLw2, (unsigned long)sevLw10, (unsigned long)sevLw60, (unsigned long)sevD,
             (unsigned long)sevNH, (unsigned long)sevLScrOn, (unsigned long)sevLScrOff, (unsigned long)sevTotal);
  LOG.printf("[SENSEV] intL that woke the board, by ms into that sleep: <50=%lu <200=%lu <500=%lu >=500=%lu\n",
             (unsigned long)sevSeg[0], (unsigned long)sevSeg[1], (unsigned long)sevSeg[2], (unsigned long)sevSeg[3]);
  sleepCyclePrint("[SENSEV]");
  uint32_t most = conFromMqtt ? 10 : SENSEV_N;      // over MQTT only the newest: the whole ring would push other lines out of the log queue
  uint32_t n = sevTotal < most ? sevTotal : most;
  for (uint32_t i = 0; i < n; i++) {
    const SensEv& r = sevRing[(sevTotal - n + i) % SENSEV_N];
    char wk[14] = "never", run[14] = "never", ex[24] = "", sg[8] = "-";
    if (r.segMs != SENSEV_SEG_NONE) snprintf(sg, sizeof(sg), "%u", r.segMs);
    if (r.sinceWakeMs != SENSEV_NONE) snprintf(wk, sizeof(wk), "%lu", (unsigned long)r.sinceWakeMs);
    if (r.sinceRunMs != SENSEV_NONE) snprintf(run, sizeof(run), "%lu", (unsigned long)r.sinceRunMs);
    if (r.reason == 'L') snprintf(ex, sizeof(ex), " e=%lu d=%u", (unsigned long)r.energy, r.dist);
    if (r.reason == 'N') snprintf(ex, sizeof(ex), " n=%lu", (unsigned long)r.energy);
    LOG.printf("[SENSEV] %lu up=%lus %c sinceWake=%sms sinceRun=%sms seg=%sms%s nf=%u wd=%u%s screen=%s slept60=%d%s%s%s cell=%lumV\n",
               (unsigned long)(sevTotal - n + i), (unsigned long)r.upS, (char)r.reason, wk, run, sg, ex,
               r.noise & 7, r.noise >> 4, (r.noise & 8) ? " noisy" : "",
               (r.flags & SENSEV_FL_SCREEN) ? "on" : "off", (r.flags & SENSEV_FL_SLEPT) ? 1 : 0,
               (r.flags & SENSEV_FL_MUTED) ? " muted" : "", (r.flags & SENSEV_FL_HELD) ? " held" : "",
               (r.flags & SENSEV_FL_UNCONF) ? " unconfirmed" : "",
               (unsigned long)r.battMv * 2);
  }
}

static void sensEvReset() {
  sevL = sevD = sevNH = sevLw2 = sevLw10 = sevLw60 = sevLScrOn = sevLScrOff = sevTotal = 0;
  memset(sevSeg, 0, sizeof(sevSeg));
  memset(sevRing, 0, sizeof(sevRing));
}

static void conRecords() {
  LOG.printf("[REC] closest %u km, energy %lu, storm max %lu, total %lu, storms %lu\n", rec.closestKm,
                (unsigned long)rec.maxEnergy, (unsigned long)rec.stormMax, (unsigned long)rec.total,
                (unsigned long)rec.storms);
}

static void conStatus() {
  uint32_t now = millis();
  LOG.printf("[STATUS] profile=%s(%s) wifi=%s mqtt=%s\n", PMODE_NAME[profMode], PROFILES[profEff].name,
                !netWanted() ? "off" : WIFI_NAME[wifiState], mqttState == MQTT_ST_UP ? "up" : "down");
  LOG.printf("[STATUS] page=%u(%s) demo=%d sensorOk=%d bus=%s gain=%s units=%s bright=%u rot=%u NF=%u WD=%u SR=%u\n",
                (unsigned)curPage, pageName(curPage), demoActive, sensorOk,
                sensorBus == BUS_SD ? "SD" : sensorBus == BUS_WIRE ? "D4D5" : "none", cfg.indoor ? "in" : "out",
                cfg.miles ? "mi" : "km", cfg.bright, cfg.rot, noiseFloor, watchdog, spikeRej);
  LOG.printf("[STATUS] alert=%s mnl=%u scr=%u(%s) screen=%s glow=%u sensorLost=%d i2cFails=%u noiseFault=%d held=%lu faultI2c=%d\n",
                alertName(alertStage), mnlNow(), cfg.scr, scrName(), screenOn ? "on" : "off", blGlow, sensorLost, i2cFails,
                noiseFault, (unsigned long)heldStrikes, faultI2c);
  const HistSummary &hs = histSummary(realStats, now);
  int n = hs.rangeN;
  bool capped = hs.capped;
  Trend tr = hs.trend;
  LOG.printf("[STATUS] real strikes=%d lastDist=%u lastEnergy=%lu hist=%d in15m=%d%s trend=%s\n",
                realStats.strikeCount, realStats.lastDist, (unsigned long)realStats.lastEnergy,
                realStats.histCount, n, capped ? "+" : "", tr == TREND_NONE ? "none" : trendText(tr));
  long left = 0;
  if (realStats.clearRunning) { uint32_t el = now - realStats.clearFromMs; left = el >= CLEAR_MS ? 0L : (long)((CLEAR_MS - el) / 1000UL); }
  LOG.printf("[STATUS] allclear running=%d show=%d remaining=%lds muted=%d unconfirmed=%u\n", realStats.clearRunning,
                realStats.clearDoneShow, left, sensorMuted, cgate.n);
  LOG.printf("[STATUS] antenna tunCap=%u lcoHz=%lu saved=%s cal=%s i2cErr=%lu lostN=%u reinitN=%u\n", tunCap, (unsigned long)lcoHz,
                tunSaved == 0xFF ? "no" : "yes", rcoCalOk ? "ok" : "fail", (unsigned long)i2cErrTotal, sensorLostN, cfgReinitN);
  LOG.printf("[STATUS] records closest=%u energy=%lu stormMax=%lu total=%lu storms=%lu\n", rec.closestKm,
                (unsigned long)rec.maxEnergy, (unsigned long)rec.stormMax, (unsigned long)rec.total,
                (unsigned long)rec.storms);
  sleepStatus("[STATUS]");
  LOG.printf("[STATUS] build %s %s\n", BUILD_GIT, BUILD_DATE);
  LOG.printf("[STATUS] diag boot=%lu reset=%s crash=%lu lastCrash=%u(%s) brownout=%lu heap=%lu burstLeft=%lu\n",
                (unsigned long)bootCount, resetName(bootReason), (unsigned long)crashCount, lastCrash,
                lastCrash ? resetName(lastCrash) : "none", (unsigned long)brownCount, (unsigned long)ESP.getFreeHeap(),
                (unsigned long)burstLeft);
  if (crumbSaved.magic == CRUMB_MAGIC) { char cb[96]; crumbText(crumbSaved, cb, sizeof(cb)); LOG.printf("[STATUS] crumb %s\n", cb); }
  else LOG.println("[STATUS] crumb none");
  battLogStatus("[STATUS]");
  heapLowPrint("[STATUS]", !conFromMqtt);          // the entries would push the alert lines out of the 16-line MQTT ring (`heaplow` shows them)
}

// Screenshot: redraw the current page into the sprite like the next frame, dump it as RGB565 hex.
static void conShot() {
  static char row[240 * 4 + 1];
  CRUMB(CS_SHOT);
  drawUIFrame(millis());                                   // same renderer as the loop, without the push
  usbDumpBegin();
  usbDumpf("[SHOT] begin 240 240\n");
  for (int y = 0; y < 240 && usbDumpOk; y++) {
    for (int x = 0; x < 240; x++) {
      snprintf(row + x * 4, 5, "%04X", y < (int)sprH ? (unsigned)spr.readPixel(x, y) : 0u);   // rows the sprite lacks are black on the panel
    }
    usbDumpf("[SHOT] %d ", y);
    usbDump(row, 240 * 4);
    usbDump("\n", 1);
  }
  usbDumpf("[SHOT] end\n");
  usbDumpEnd();
}

static void injectStrike(uint32_t e, uint8_t d) {
  LOG.printf("[CON] strike dist=%u energy=%lu%s\n", d, (unsigned long)e, d == DIST_UNKNOWN ? " (unknown distance)" : "");
  onRealStrike(e, d);
}

static void conRestart() { Serial.flush(); delay(100); ESP.restart(); }

static void conGesture(TouchEvt type, int x, int y) {
  screenWake("console");                           // a gesture draws: wake first
  TouchEvent ev = { type, (int16_t)x, (int16_t)y, millis() };
  lastTouchMs = ev.ms;                             // a real touch resets the 2-min idle timer too
  dispatchTouch(ev);
}

static void conExecInner(char* line) {
  char* save = nullptr;
  char* tok[5];
  int n = 0;
  for (char* t = strtok_r(line, " \t", &save); t && n < 5; t = strtok_r(nullptr, " \t", &save)) tok[n++] = t;
  if (n == 0) return;
  const char* c = tok[0];
  long a = 0, b = 0;
  #define IS(s) (strcasecmp(c, s) == 0)

  if (IS("help")) { conHelp(); conOk("help"); }
  else if (IS("status")) { conStatus(); conOk("status"); }
  else if (IS("heaplow")) {
    if (n == 1) { heapLowPrint("[CON]", true); conOk("heaplow"); }
    else if (n == 2 && strcasecmp(tok[1], "reset") == 0) {
      heapRecClear();
      memset(&heapFail, 0, sizeof(heapFail));
      heapFail.magic = HEAPLOW_MAGIC;
      heapFailSeen = 0;
      conOk("heaplow reset");
    }
    else conErr("heaplow [reset]");
  }
  else if (IS("strike")) {
    if (n != 3 || !parseInt(tok[1], 0, 63, a) || !validDist(a)) { conErr("strike <km code> <energy 0..2097151>"); return; }
    if (!parseInt(tok[2], 0, 2097151, b)) { conErr("energy out of range 0..2097151"); return; }
    injectStrike((uint32_t)b, (uint8_t)a);
    conOk("strike");
  }
  else if (IS("burst")) {
    if (n == 2 && strcasecmp(tok[1], "stop") == 0) {
      burstLeft = 0;
      conOk("burst stop");
    } else if (n == 3 && parseInt(tok[1], 1, BURST_MAX_N, a) && parseInt(tok[2], BURST_MIN_MS, 3600000, b)) {
      burstLeft = (uint32_t)a;
      burstIntervalMs = (uint32_t)b;
      burstNextMs = millis();
      conOk("burst");
    } else conErr("burst <n 1..100000> <interval_ms >=50> | burst stop");
  }
  else if (IS("dist")) {
    if (!sensorOk) { conErr("no sensor"); return; }
    onDisturber(); conOk("dist");
  }
  else if (IS("mute")) {
    if (n == 2 && !strcmp(tok[1], "on"))       sensorMuted = true;
    else if (n == 2 && !strcmp(tok[1], "off")) sensorMuted = false;
    else { conErr("mute on|off"); return; }
    uiDirty = mqttStateDirty = true;               // both show it
    conOk("mute");
  }
  else if (IS("splash")) {
    const char* rest = conRest(conRaw, 1);
    char txt[40];
    strlcpy(txt, rest, sizeof(txt));
    for (int i = (int)strlen(txt) - 1; i >= 0 && (txt[i] == ' ' || txt[i] == '\t' || txt[i] == '\r'); i--) txt[i] = '\0';
    if (!*txt) {
      if (splashText[0]) LOG.printf("[SPLASH] text=\"%s\"\n", splashText); else LOG.println("[SPLASH] none");
    } else if (!strcasecmp(txt, "show")) {
      screenWake("console");
      lastTouchMs = millis();                       // keep the 2-min idle return from jumping pages under it
      splashUntil = millis() + 5000;
      uiDirty = true;
    } else if (!strcasecmp(txt, "off")) {
      splashText[0] = '\0';
      if (prefsOk) prefs.remove("splash");
    } else if (strlen(rest) > 31 || strlen(txt) > 31) {
      conErr("splash text is at most 31 chars"); return;
    } else {
      strlcpy(splashText, txt, sizeof(splashText));
      if (prefsOk) prefs.putString("splash", splashText);
    }
    conOk("splash");
  }
  else if (IS("tune")) {
#if USE_IRQ_TUNING
    if (!sensorOk || sensorLost) { conErr("no sensor"); return; }
    initSensor(true);                              // preset, gain, sweep + save, RCO calibration, thresholds
    if (!tuneOk) { conErr("no pulses on IRQ, kept cap"); return; }
    LOG.printf("[CON] tune cap %u, %lu Hz (%.1f%%), saved\n", tunCap, (unsigned long)lcoHz,
                  100.0 * ((double)lcoHz - 500000.0) / 500000.0);
    conOk("tune");
#else
    conErr("tuning off (USE_IRQ_TUNING 0)");
#endif
  }
  else if (IS("sleep")) {
    bool on2 = n == 2 && !strcasecmp(tok[1], "on"), off2 = n == 2 && !strcasecmp(tok[1], "off");
    bool usb = n == 3 && !strcasecmp(tok[1], "usb") && (!strcasecmp(tok[2], "on") || !strcasecmp(tok[2], "off"));
    bool cyc = n == 3 && !strcasecmp(tok[1], "cycle") && (!strcasecmp(tok[2], "on") || !strcasecmp(tok[2], "off"));
    if (n == 1) sleepStatus("[SLEEP]");
    else if (cyc && !strcasecmp(tok[2], "on") && !sleepEnabled) {   // it would compare two modes in which the board never slept
      conErr("light sleep is off: send `sleep on` first"); return;
    }
    else if (cyc) {
      sleepCycleStart(!strcasecmp(tok[2], "on"));
      LOG.println(sleepCycleOn ? "[SLEEP] cycle on: plain, allon, 10 min each (not saved)" : "[SLEEP] cycle off");
    }
    else if (on2 || off2) { sleepEnabled = on2; LOG.printf("[SLEEP] %s (not saved)\n", on2 ? "on" : "off"); }
    else if (usb) {
      sleepUsb = !strcasecmp(tok[2], "on");
      LOG.println(sleepUsb ? "[SLEEP] usb override on: sleeps with a USB host too, serial is unreliable until `sleep usb off` (not saved)"
                           : "[SLEEP] usb override off");
    }
    else { conErr("sleep | sleep on|off | sleep usb on|off | sleep cycle on|off"); return; }
    conOk("sleep");
  }
  else if (IS("sensev")) {
    if (n == 1) sensEvPrint();
    else if (n == 2 && !strcasecmp(tok[1], "reset")) { sensEvReset(); LOG.println("[SENSEV] reset"); }
    else { conErr("sensev | sensev reset"); return; }
    conOk("sensev");
  }
  else if (IS("battcut")) {
    if (n == 1) battCutStatus();
    else if (n == 2 && !strcasecmp(tok[1], "test")) { conOk("battcut test"); battCutoff(); return; }   // does not return on the board
    else { conErr("battcut | battcut test"); return; }
    conOk("battcut");
  }
  else if (IS("battlog")) {
    if (n == 1) { battLogDump(); conOk("battlog"); }
    else if (n == 2 && !strcasecmp(tok[1], "now")) { battLogNow(millis()); conOk("battlog now"); }
    else if (n == 2 && !strcasecmp(tok[1], "reset")) { battLogReset(millis()); conOk("battlog reset"); }
    else { conErr("battlog | battlog now | battlog reset"); return; }
  }
  else if (IS("noise")) {
    if (!sensorOk) { conErr("no sensor"); return; }
    onNoiseHigh(); conOk("noise");
  }
  else if (IS("page")) {
    if (n != 2 || !parseInt(tok[1], 0, PAGE_COUNT - 1, a)) { conErr("page <0-6>"); return; }
    screenWake("console"); lastTouchMs = millis(); setPage((Page)a, "console"); conOk("page");
  }
  else if (IS("next")) { conGesture(EV_SWIPE_LEFT, 200, 120); conOk("next"); }
  else if (IS("prev")) { conGesture(EV_SWIPE_RIGHT, 40, 120); conOk("prev"); }
  else if (IS("tap")) {
    if (n != 3 || !parseInt(tok[1], 0, 239, a) || !parseInt(tok[2], 0, 239, b)) { conErr("tap <x 0-239> <y 0-239>"); return; }
    conGesture(EV_TAP, a, b); conOk("tap");
  }
  else if (IS("swipe")) {
    if (n == 2 && strcasecmp(tok[1], "l") == 0) conGesture(EV_SWIPE_LEFT, 200, 120);
    else if (n == 2 && strcasecmp(tok[1], "r") == 0) conGesture(EV_SWIPE_RIGHT, 40, 120);
    else { conErr("swipe l|r"); return; }
    conOk("swipe");
  }
  else if (IS("hold")) {
    if (n != 3 || !parseInt(tok[1], 0, 239, a) || !parseInt(tok[2], 0, 239, b)) { conErr("hold <x 0-239> <y 0-239>"); return; }
    bool reset = holdKindAt(a, b) == HOLD_RESET;
    if (reset && conFromMqtt) { conErrMqtt(); return; }  // same restriction as resetrec
    conGesture(reset ? EV_RESET_HOLD : EV_LONG_PRESS, a, b);
    conOk("hold");
  }
  else if (IS("demo")) {
    bool want;
    if (n == 2 && strcasecmp(tok[1], "on") == 0) want = true;
    else if (n == 2 && strcasecmp(tok[1], "off") == 0) want = false;
    else { conErr("demo on|off"); return; }
    if (want != demoActive) conGesture(EV_LONG_PRESS, 120, 120);   // the long-press handler toggles demo
    if (want != demoActive) { conErr("demo not started: a real alert is on, or the sensor is lost"); return; }
    conOk("demo");
  }
  else if (IS("set")) {
    if (n == 3 && strcasecmp(tok[1], "gain") == 0 && (!strcasecmp(tok[2], "in") || !strcasecmp(tok[2], "out"))) setGain(!strcasecmp(tok[2], "in"));
    else if (n == 3 && strcasecmp(tok[1], "units") == 0 && (!strcasecmp(tok[2], "mi") || !strcasecmp(tok[2], "km"))) setUnits(!strcasecmp(tok[2], "mi"));
    else if (n == 3 && strcasecmp(tok[1], "bright") == 0 && parseInt(tok[2], 0, 2, a)) setBright((uint8_t)a);
    else if (n == 3 && strcasecmp(tok[1], "rot") == 0 && parseInt(tok[2], 0, 3, a)) setRot((uint8_t)a);
    else if (n == 3 && strcasecmp(tok[1], "mnl") == 0 && parseInt(tok[2], 0, 3, a)) setMnl((uint8_t)a);
    else if (n == 3 && strcasecmp(tok[1], "scr") == 0 && parseInt(tok[2], 0, SCR_COUNT - 1, a)) setScr((uint8_t)a);
    else { conErr("set gain in|out | set units mi|km | set bright 0|1|2 | set rot 0-3 | set mnl 0-3 | set scr 0-5"); return; }
    conOk("set");
  }
  else if (IS("profile")) { if (conProfile(n, tok)) conOk("profile"); }
  else if (IS("wifi")) { if (conWifi(n, tok)) conOk("wifi"); }
  else if (IS("ota")) { if (conOta(n, tok)) conOk("ota"); }
  else if (IS("mqtt")) { if (conMqtt(n, tok)) conOk("mqtt"); }
  else if (IS("ha")) { if (conHa(n, tok)) conOk("ha"); }
  else if (IS("mqttcmd")) {                        // test: queue the rest of the line exactly as an MQTT message
    const char* rest = conRest(conRaw, 1);
    if (!*rest) { conErr("mqttcmd <console line>"); return; }
    mqttEnqueueCmd(rest);
    conOk("mqttcmd");
  }
  else if (IS("resetfilters")) { resetFilters(); conOk("resetfilters"); }
  else if (IS("fault")) {
    if (n == 3 && strcasecmp(tok[1], "i2c") == 0 && (!strcasecmp(tok[2], "on") || !strcasecmp(tok[2], "off"))) {
      faultI2c = !strcasecmp(tok[2], "on");
      LOG.printf("[CON] fault i2c %s%s\n", faultI2c ? "on" : "off", sensorOk ? "" : " (no sensor: nothing to fail)");
    }
    else if (n == 3 && strcasecmp(tok[1], "netstall") == 0 && parseInt(tok[2], 1, 120, a)) {
      netTaskEnsure();                             // test: the net task blocks this long, as a wedged socket write would
      netStallS = (uint32_t)a;
      LOG.printf("[CON] fault netstall %ld s: the loop must keep running\n", a);
    }
    else if (n == 2 && strcasecmp(tok[1], "nh") == 0) {
      onNoiseHigh();                               // same handler as a real INT_NH, rate limit included
      LOG.printf("[CON] fault nh: NF=%u noiseFault=%d\n", noiseFloor, noiseFault);
    }
    else if (n == 2 && strcasecmp(tok[1], "cfg") == 0) {
      if (!sensorOk || sensorLost) { conErr("no working sensor"); return; }
      writeRegOk(0x01, 0x77);                      // NF 7 / WD 7 behind the firmware's back, as after a chip reset
      cfgCheckMs = millis() - CONFIG_CHECK_MS;     // check on the next pass
      LOG.println("[CON] fault cfg: REG0x01 corrupted, config check due now");
    }
    else if (n == 4 && strcasecmp(tok[1], "strike") == 0) {
      if (!parseInt(tok[2], 0, 63, a) || !validDist(a) || !parseInt(tok[3], 0, 2097151, b)) {
        conErr("fault strike <km code> <energy 0..2097151>"); return;
      }
      sensorStrike((uint32_t)b, (uint8_t)a);       // same decision as a real INT_L, unlike `strike`
    }
    else { conErr("fault i2c on|off | fault nh | fault cfg | fault netstall <s> | fault strike <km> <energy>"); return; }
    conOk("fault");
  }
  else if (IS("records")) { conRecords(); conOk("records"); }
  else if (IS("resetrec")) { resetRecords(); conOk("resetrec"); }
  else if (IS("diag")) {
    if (n == 2 && strcasecmp(tok[1], "reset") == 0) { diagReset(); conOk("diag reset"); }
    else conErr("diag reset");
  }
  else if (IS("factory")) { factoryReset(); LOG.println("[CON] factory done, restarting"); conOk("factory"); conRestart(); }
  else if (IS("flush")) { persistFlush("console"); conOk("flush"); }
  else if (IS("hang")) {
    conOk("hang");
    Serial.flush();
    while (true) {}                                // no esp_task_wdt_reset(): the task watchdog must reboot us
  }
  else if (IS("shot")) { screenWake("console"); conShot(); conOk("shot"); }
  else if (IS("rst")) { persistFlush("rst"); conOk("rst"); conRestart(); }
  else conErr("unknown command (try help)");
  #undef IS
}

// Every line goes through here, from the serial port or from <pfx>/cmd (conFromMqtt).
// The raw copy keeps the spaces of wifi / ota / mqtt values and is wiped afterwards (it may hold a password).
static void conExec(char* line) {
  CRUMB(CS_CONSOLE);
  CRUMB_EVT(CE_CMD);
  strlcpy(conRaw, line, sizeof(conRaw));
  if (conFromMqtt && !conMqttAllowed(conRaw)) conErrMqtt();
  else conExecInner(line);
  memset(conRaw, 0, sizeof(conRaw));
}

// Called once per loop(): accumulate input, run complete lines, step a running burst.
void consolePoll() {
  int budget = 256;                                // bytes per loop, so a flood cannot starve the UI
  while (budget-- > 0 && Serial.available() > 0) {
    int ch = Serial.read();
    if (ch < 0) break;
    if (ch == '\r') continue;
    if (ch == '\n') {
      if (conOverflow) conErr("line too long");
      else if (conLen > 0) { conBuf[conLen] = '\0'; conExec(conBuf); }
      memset(conBuf, 0, sizeof(conBuf));  // an overlong line may also have contained a password
      conLen = 0;
      conOverflow = false;
      continue;
    }
    if (conOverflow) continue;
    if (conLen >= CON_LINE_MAX) { conOverflow = true; continue; }
    conBuf[conLen++] = (char)ch;
  }

  if (burstLeft > 0 && (int32_t)(millis() - burstNextMs) >= 0) {
    uint8_t d = (random(10) == 0) ? DIST_OOR : DIST_CODES[random(sizeof(DIST_CODES))];
    uint32_t e = (uint32_t)random(2097152);
    burstLeft--;
    burstNextMs = millis() + burstIntervalMs;
    injectStrike(e, d);
    if (burstLeft == 0) LOG.println("[CON] burst done");
  }
}

// ---------------------------------------------------------------------------------------------------------
// Heap low-water diagnostics: when and what ran each time the minimum free heap falls (ring in RTC memory)
// ---------------------------------------------------------------------------------------------------------
static const char* const NETOP_NAME[NOP_COUNT] = { "none", "stall", "stop", "reset", "mqtt.loop", "publish", "connect", "hello" };

static uint32_t heapRecSum() {
  const uint8_t* p = (const uint8_t*)&heapRec + 8;
  uint32_t s = 0;
  for (size_t i = 0; i < sizeof(HeapRec) - 8; i++) s = s * 31 + p[i];
  return s;
}

// True when the RTC record holds usable data (magic, checksum, sane index).
bool heapRecValid() {
  return heapRec.magic == HEAPLOW_MAGIC && heapRec.head < HEAPLOW_N && heapRec.sum == heapRecSum();
}

void heapRecClear() {
  memset(&heapRec, 0, sizeof(heapRec));
  heapRec.magic = HEAPLOW_MAGIC;
  heapRec.sum = heapRecSum();
}

// Failed-alloc hook: plain stores only (it can run from any task, with the heap lock held).
void heapFailCb(size_t size, uint32_t caps, const char* fn) {
  (void)fn;
  heapFail.count++;
  heapFail.lastSize = (uint32_t)size;
  heapFail.lastCaps = caps;
  heapFail.lastUpS = (uint32_t)(esp_timer_get_time() / 1000000LL);
}

// One entry as text, for [BOOT] heaplow, `heaplow` and `status`.
static void heapLowText(const HeapLow& h, char* b, size_t n) {
  snprintf(b, n, "boot=%u up=%lus min=%lu free=%lu maxblk=%lu stage=%s prev=%s net=%s/%s wifi=%s rssi=%d mqtt=%u logq=%u outq=%u drop=%lu",
           h.boot, (unsigned long)h.upS, (unsigned long)h.minFree, (unsigned long)h.freeNow, (unsigned long)h.maxBlk,
           h.stage < CS_COUNT ? crumbStageName(h.stage) : "?", h.prevStage < CS_COUNT ? crumbStageName(h.prevStage) : "?",
           h.netBusy ? "busy" : "idle", h.netOp < NOP_COUNT ? NETOP_NAME[h.netOp] : "?",
           h.wifi < 4 ? WIFI_NAME[h.wifi] : "?", h.rssi, h.mqtt, h.logq, h.outq, (unsigned long)h.drop);
}

// Print the ring, oldest first (entries = false: only the totals). tag is "[STATUS]", "[BOOT]" or "[CON]".
void heapLowPrint(const char* tag, bool entries) {
  if (!heapRecValid()) { LOG.printf("%s heaplow none\n", tag); return; }
  bool fo = heapFail.magic == HEAPLOW_MAGIC;
  LOG.printf("%s heaplow count=%lu fails=%lu lastfail=%lu@%lus\n", tag, (unsigned long)heapRec.count,
             (unsigned long)(fo ? heapFail.count : 0), (unsigned long)(fo ? heapFail.lastSize : 0),
             (unsigned long)(fo ? heapFail.lastUpS : 0));
  if (!entries) return;
  uint32_t n = heapRec.count < HEAPLOW_N ? heapRec.count : HEAPLOW_N;
  for (uint32_t i = 0; i < n; i++) {
    const HeapLow& h = heapRec.e[(heapRec.head + HEAPLOW_N - n + i) % HEAPLOW_N];
    char b[220];
    heapLowText(h, b, sizeof(b));
    LOG.printf("%s heaplow[%lu] %s\n", tag, (unsigned long)i, b);
  }
}

// Called three times per loop() pass (start, after the net tick, after the draw): one call and a compare unless a new
// low was reached. The stage the crumb holds now and at the previous call bracket the code that took the memory.
// Prints only from here (the loop task), never from the callback or the net task.
void heapWatch() {
  uint8_t stage = crumb.stage, prev = heapPrevStage;
  heapPrevStage = stage;
  uint32_t m = (uint32_t)esp_get_minimum_free_heap_size();
  if (m < heapLastMin && heapLastMin - m >= HEAPLOW_STEP) {
    heapLastMin = m;
    if (!heapRecValid()) heapRecClear();
    HeapLow& h = heapRec.e[heapRec.head];
    h.upS = (uint32_t)(uptimeMs() / 1000ULL);
    h.minFree = m;
    h.freeNow = (uint32_t)esp_get_free_heap_size();
    h.maxBlk = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    h.drop = LOG.dropped;
    h.boot = (uint16_t)bootCount;
    h.stage = stage;
    h.prevStage = prev;
    h.netBusy = netBusySince != 0;
    h.netOp = netOp < NOP_COUNT ? netOp : 0;
    h.wifi = (uint8_t)wifiState;
    h.mqtt = mqttState == MQTT_ST_UP;
    h.logq = LOG.count;
    h.outq = netOutQ ? (uint8_t)uxQueueMessagesWaiting(netOutQ) : 0;
    h.rssi = wifiState == WIFI_ST_UP ? (int8_t)WiFi.RSSI() : 0;
    h.pad = 0;
    heapRec.head = (heapRec.head + 1) % HEAPLOW_N;
    heapRec.count++;
    heapRec.sum = heapRecSum();
    LOG.printf("[HEAP] low %lu free=%lu maxblk=%lu up=%lu stage=%s prev=%s net=%s/%s wifi=%s rssi=%d mqtt=%u logq=%u outq=%u drop=%lu\n",
               (unsigned long)m, (unsigned long)h.freeNow, (unsigned long)h.maxBlk, (unsigned long)h.upS,
               crumbStageName(h.stage), crumbStageName(h.prevStage), h.netBusy ? "busy" : "idle", NETOP_NAME[h.netOp],
               WIFI_NAME[h.wifi], h.rssi, h.mqtt, h.logq, h.outq, (unsigned long)h.drop);
  }
  if (heapFail.count != heapFailSeen) {
    heapFailSeen = heapFail.count;
    LOG.printf("[HEAP] alloc failed size=%lu caps=0x%lx count=%lu up=%lu\n", (unsigned long)heapFail.lastSize,
               (unsigned long)heapFail.lastCaps, (unsigned long)heapFail.count, (unsigned long)heapFail.lastUpS);
  }
}

// Called at the end of every loop() pass with that pass's duration (microseconds).
void healthTick(uint32_t nowMs, uint32_t loopUs) {
  healthLoops++;
  healthSumUs += loopUs;
  if (loopUs > healthMaxUs) healthMaxUs = loopUs;
  if (nowMs - healthLastMs < HEALTH_MS) return;
  uint32_t winStartMs = healthLastMs;
  uint32_t frames = healthFull + healthBox;
  healthLastMs = nowMs;
  LOG.printf("[HEALTH] up=%lu heap=%lu minheap=%lu maxblk=%lu loops=%lu maxloop=%lu avgloop=%.1f wifi=%s mqtt=%s stack=%u nstack=%u fps=%.1f full=%lu box=%lu draw=%.1fms push=%.1fms maxframe=%.1fms\n",
                (unsigned long)(uptimeMs() / 1000ULL), (unsigned long)ESP.getFreeHeap(),
                (unsigned long)ESP.getMinFreeHeap(), (unsigned long)ESP.getMaxAllocHeap(),
                (unsigned long)healthLoops, (unsigned long)(healthMaxUs / 1000UL),
                healthLoops ? (double)healthSumUs / healthLoops / 1000.0 : 0.0,
                !netWanted() ? "off" : WIFI_NAME[wifiState], mqttState == MQTT_ST_UP ? "up" : "down", (unsigned)uxTaskGetStackHighWaterMark(NULL),
                netTaskH ? (unsigned)uxTaskGetStackHighWaterMark(netTaskH) : 0u,
                (double)frames * 1000.0 / (double)(nowMs - winStartMs ? nowMs - winStartMs : 1),
                (unsigned long)healthFull, (unsigned long)healthBox,
                frames ? (double)healthDrawUs / frames / 1000.0 : 0.0,
                frames ? (double)healthPushUs / frames / 1000.0 : 0.0, healthMaxFrameUs / 1000.0);
  healthLoops = 0; healthMaxUs = 0; healthSumUs = 0;
  healthFull = 0; healthBox = 0; healthDrawUs = 0; healthPushUs = 0; healthMaxFrameUs = 0;
}
