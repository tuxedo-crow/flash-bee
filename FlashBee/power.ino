// -- Light sleep while the screen is off ------------------------------------------------------
//
// Each loop pass ends in restOrSleep(): the normal 50 ms of touch sampling, or one light sleep of at most
// SLEEP_MAX_MS when nothing needs the CPU awake (sleepBlocker() names the first reason it does).
// Wakes: AS3935 IRQ high (D2), touch INT low (D7), or the timer, so the periodic work (sensor poll, noise
// decay, config check, battery, deferred NVS writes, countdowns) still runs about once a second.
// esp_timer (millis) is corrected for the time asleep by the IDF; the task watchdog timer is paused in sleep.
//
// IDF facts this relies on (core 3.3.10, IDF 5.5, checked in the shipped libraries):
//   - CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND isolates every pin in sleep (no output, no input, no pull).
//     gpio_wakeup_enable() exempts its pin (gpio_sleep_sel_dis), so the wake pins keep their input and the
//     touch pull-up. The display, backlight and I2C pins are exempted here too, so they keep their levels:
//     CS stays high (the panel ignores the bus) and the backlight stays driven low. The PWM does not run in light
//     sleep, so there is no screen-off glow while `sleep on` (glowTick drops it before the first sleep).
//   - Light sleep switches the USB-Serial/JTAG pad off (sleep_console_usj_pad_backup_and_disable) and back on
//     at wake: a computer sees the device unplug on every sleep. So no sleep while a host sends SOF
//     (usb_serial_jtag_is_connected(); a charger sends none), and a short awake window every 30 s lets a
//     computer plugged in meanwhile enumerate, after which the "usb host" rule keeps the device awake.

#if USE_IRQ_TUNING
static const uint8_t SLEEP_KEEP_PINS[] = { TFT_CS, TFT_DC, TFT_SCLK, TFT_MOSI, BL_PIN, D4, D5 };
#endif

// nullptr = light sleep allowed now; otherwise the first reason it is not.
const char* sleepBlocker(uint32_t now) {
#if !USE_IRQ_TUNING
  (void)now;
  return "no IRQ wire";
#else
  if (!sleepEnabled) return "off";
  if (!sensorOk || sensorBus != BUS_WIRE) return "no sensor";
  if (!irqWired) return "no IRQ wire";
  if (sensorLost) return "sensor lost";
  if (screenOn) return "screen on";
  if (otaActive || netWanted() || wifiRadioOn) return "wifi";
  if (!sleepUsb && now - usbSeenMs < SLEEP_USB_IDLE_MS) return "usb host";
  if (now - usbListenMs < SLEEP_LISTEN_MS) return "usb listen";
  if (demoActive) return "demo";
  if (burstLeft) return "burst";
  if (ts.down || evCount || digitalRead(TOUCH_PIN) == LOW) return "touch";
  if (f2b.state == F2B_TIMING) return "flash-to-bang";
  if (alertStage == ALERT_SHELTER) return "shelter";
  if (digitalRead(IRQ_PIN) == HIGH) return "irq pending";   // the next pass reads REG0x03 first
  return nullptr;
#endif
}

static const char* const SC_NAME[SC_MODES] = { "plain", "allon" };

// Keeping these domains on reduced false INT_L in a short test. They recurred during full discharges,
// so light sleep is opt-in. Each entry needs the corresponding IDF domain on this target.
static const PdEntry PD_KEEP[] = {
  { ESP_PD_DOMAIN_XTAL, "XTAL" },
#if SOC_PM_SUPPORT_RC_FAST_PD
  { ESP_PD_DOMAIN_RC_FAST, "RC_FAST" },
#endif
#if SOC_PM_SUPPORT_CPU_PD
  { ESP_PD_DOMAIN_CPU, "CPU" },
#endif
#if SOC_PM_SUPPORT_VDDSDIO_PD
  { ESP_PD_DOMAIN_VDDSDIO, "VDDSDIO" },
#endif
};

// on: the four domains stay powered in the next light sleep. off: back to AUTO (always before deep sleep, which must not
// keep the XTAL or the CPU powered, and after every wake).
void sleepDomainsKeep(bool on) {
  for (const PdEntry& e : PD_KEEP) esp_sleep_pd_config(e.dom, on ? ESP_PD_OPTION_ON : ESP_PD_OPTION_AUTO);
}

// End of the current mode period: add its battery change to the per-mode sum when both readings are valid and no USB host was seen.
static void sleepCycleEndPeriod(uint32_t now) {
  if (scStartMv && battMv && !scPeriodUsb) {
    scDvMv[sleepCycleMode] += (int32_t)battMv - (int32_t)scStartMv;
    scDvN[sleepCycleMode]++;
    scDvMs[sleepCycleMode] += now - sleepCycleSwitchMs;
  }
}

static void sleepCycleBeginPeriod(uint32_t now) {
  sleepCycleSwitchMs = now;
  scStartMv = battMv;
  scPeriodUsb = usbSeenMs && now - usbSeenMs < SLEEP_USB_IDLE_MS;
}

// `sleep cycle on` test: count the screen-off time per mode, rotate the mode every SLEEP_CYCLE_MS.
void sleepCycleTick(uint32_t now) {
  if (!sleepCycleOn) return;
  bool usbHost = usbSeenMs && now - usbSeenMs < SLEEP_USB_IDLE_MS;   // on a computer the board cannot sleep: that time does not count
  if (usbHost) scPeriodUsb = true;
  if (!screenOn && !usbHost) scOffMs[sleepCycleMode] += now - sleepCycleTickMs;
  sleepCycleTickMs = now;
  if (now - sleepCycleSwitchMs >= SLEEP_CYCLE_MS) {
    sleepCycleEndPeriod(now);
    sleepCycleMode = (sleepCycleMode + 1) % SC_MODES;
    sleepCycleBeginPeriod(now);
    LOG.printf("[SLEEP] cycle -> %s\n", SC_NAME[sleepCycleMode]);
  }
}

void sleepCycleStart(bool on) {
  uint32_t now = millis();
  if (on) {
    memset(scOffMs, 0, sizeof(scOffMs)); memset(scL, 0, sizeof(scL)); memset(scNH, 0, sizeof(scNH)); memset(scD, 0, sizeof(scD));
    memset(scDvMv, 0, sizeof(scDvMv)); memset(scDvN, 0, sizeof(scDvN)); memset(scDvMs, 0, sizeof(scDvMs));
    sleepCycleMode = 0; sleepCycleTickMs = now;
    sleepCycleBeginPeriod(now);
    sleepCycleRan = true;
    LOG.print("[SLEEP] mode allon sets ON:");
    for (const PdEntry& e : PD_KEEP) LOG.printf(" %s", e.name);
    LOG.println();
  } else if (sleepCycleOn) {
    sleepCycleEndPeriod(now);
  }
  sleepCycleOn = on;
}

// One line: state, then per mode the screen-off minutes, the interrupts counted in them and the cell drift.
void sleepCyclePrint(const char* tag) {
  if (!sleepCycleRan) return;
  LOG.printf("%s cycle %s mode=%s", tag, sleepCycleOn ? "on" : "off", SC_NAME[sleepCycleMode]);
  for (uint8_t m = 0; m < SC_MODES; m++) {
    double h = scOffMs[m] / 3600000.0;
    LOG.printf(" | %c %s: %.1f min screen-off, intL=%lu (%.1f/h) intNH=%lu intD=%lu", 'A' + m, SC_NAME[m],
               scOffMs[m] / 60000.0, (unsigned long)scL[m], h > 0 ? scL[m] / h : 0.0,
               (unsigned long)scNH[m], (unsigned long)scD[m]);
    if (scDvN[m] && scDvMs[m]) LOG.printf(" dV=%.1f mV/h (%lu periods)", 2.0 * scDvMv[m] / (scDvMs[m] / 3600000.0), (unsigned long)scDvN[m]);
    else LOG.print(" dV=n/a");
  }
  LOG.println();
}

static double slpPct(uint64_t asleepUs, uint64_t spanMs) {
  return spanMs ? 100.0 * (double)asleepUs / ((double)spanMs * 1000.0) : 0.0;
}

// `status` and `sleep`: switch, override, the rule that blocks sleep now, counters since boot.
void sleepStatus(const char* tag) {
  const char* why = sleepBlocker(millis());
  LOG.printf("%s sleep enabled=%d usbOverride=%d now=%s%s%s sleeps=%lu asleep=%lus (%.1f%% of uptime) wakes timer=%lu irq=%lu touch=%lu other=%lu\n",
             tag, sleepEnabled, sleepUsb, why ? "blocked(" : "allowed", why ? why : "", why ? ")" : "",
             (unsigned long)slpCount, (unsigned long)(slpUs / 1000000ULL), slpPct(slpUs, uptimeMs()),
             (unsigned long)slpWTimer, (unsigned long)slpWIrq, (unsigned long)slpWTouch, (unsigned long)slpWOther);
  LOG.printf("%s intL=%lu (after wake <2s=%lu <10s=%lu <60s=%lu) intD=%lu intNH=%lu screenOff intL=%lu\n", tag,
             (unsigned long)sevL, (unsigned long)sevLw2, (unsigned long)sevLw10, (unsigned long)sevLw60,
             (unsigned long)sevD, (unsigned long)sevNH, (unsigned long)sevLScrOff);
  sleepCyclePrint(tag);
}

#if USE_IRQ_TUNING
static void lightSleepOnce() {
  const gpio_num_t irq = (gpio_num_t)IRQ_PIN, tp = (gpio_num_t)TOUCH_PIN;
  if (slpWinN == 0) slpWinMs = millis();             // a new [SLEEP] log window starts with its first sleep
  esp_task_wdt_reset();
  for (uint8_t p : SLEEP_KEEP_PINS) gpio_sleep_sel_dis((gpio_num_t)p);
  gpio_wakeup_enable(irq, GPIO_INTR_HIGH_LEVEL);     // also keeps the pin's own config in sleep
  gpio_wakeup_enable(tp, GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(SLEEP_MAX_MS * 1000ULL);
  uint32_t enterMs = millis();
  if (!lastWakeMs || enterMs - lastWakeMs > 3000UL) sleepRunMs = enterMs;   // a new run of sleeps (the board was awake before)
  bool keep = !(sleepCycleOn && sleepCycleMode == 0);   // normal: domains ON; only the `plain` control of the cycle test leaves them AUTO
  if (keep) sleepDomainsKeep(true);
  int64_t t0 = esp_timer_get_time();
  esp_err_t err = esp_light_sleep_start();           // ESP_ERR_SLEEP_REJECT: a wake source was already active
  if (keep) sleepDomainsKeep(false);                 // AUTO again after every wake
  uint64_t us = (uint64_t)(esp_timer_get_time() - t0);
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  gpio_wakeup_disable(irq);                          // back to plain inputs: no level interrupt type left behind
  gpio_wakeup_disable(tp);
  gpio_set_intr_type(irq, GPIO_INTR_DISABLE);
  gpio_set_intr_type(tp, GPIO_INTR_DISABLE);
  bool irqHigh = gpio_get_level(irq) == 1;
  bool touchLow = gpio_get_level(tp) == 0;

  CRUMB_EVT(CE_WAKE);
  slpCount++; slpUs += us;
  slpWinN++; slpWinUs += us;
  if (err != ESP_OK)                         slpWOther++;
  else if (cause == ESP_SLEEP_WAKEUP_TIMER)  slpWTimer++;
  else if (cause == ESP_SLEEP_WAKEUP_GPIO) {
    if (irqHigh) { slpWIrq++; slpWinIrq++; }
    else         { slpWTouch++; slpWinTouch++; }
  }
  else                                       slpWOther++;

  // A GPIO wake that is not the IRQ is a touch, even if the finger is already up: mark INT as seen low now,
  // so the next touchPoll() starts a press and wakes the screen (that press does nothing else).
  bool gpioWake = err == ESP_OK && cause == ESP_SLEEP_WAKEUP_GPIO;
  if (gpioWake && (touchLow || !irqHigh)) { ts.lastLowMs = millis(); ts.seen = true; }
  // IRQ: the next pass reads REG0x03 at once; give the chip its 2 ms first and tell pollSensor it is done.
  if (irqHigh) {
    delayMicroseconds(AS3935_IRQ_WAIT_US);
    irqHighSeen = true;                              // pollSensor sees the wait as done and reads REG0x03 at once
    irqHighUs = micros() - AS3935_IRQ_WAIT_US;
  }

  uint32_t now = millis();
  if (now - slpWinMs >= SLEEP_LOG_MS) {
    LOG.printf("[SLEEP] last %lu s: %lu sleeps, %.1f%% asleep, wakes irq %lu touch %lu | since boot: %lu sleeps, %.1f%% asleep\n",
               (unsigned long)((now - slpWinMs) / 1000UL), (unsigned long)slpWinN, slpPct(slpWinUs, now - slpWinMs),
               (unsigned long)slpWinIrq, (unsigned long)slpWinTouch, (unsigned long)slpCount, slpPct(slpUs, uptimeMs()));
    slpWinN = 0; slpWinUs = 0; slpWinIrq = 0; slpWinTouch = 0;
  }
  lastSegMs = us / 1000ULL > 0xFFFEULL ? (uint16_t)0xFFFE : (uint16_t)(us / 1000ULL);
  lastSegIrq = gpioWake && irqHigh;
  lastWakeMs = millis() ? millis() : 1;              // 0 means "never slept"; sensEvNote times INT_L against this
}
#endif

// End of every loop pass: the normal rest, or one light sleep.
void restOrSleep() {
  uint32_t now = millis();
  if (now - usbListenMs >= SLEEP_LISTEN_EVERY_MS) usbListenMs = now;
  if (usb_serial_jtag_is_connected()) usbSeenMs = now;
  glowTick();
  if (sleepBlocker(now)) {
    CRUMB(CS_REST);
    uint32_t restMs = 50;
    if (screenOn && (strikeFlash.active() || uiAnimating())) {  // wake for the next panel update
      int32_t left = (int32_t)(uiNextFrameMs - now);
      restMs = left < 1 ? 1 : (left > 50 ? 50 : (uint32_t)left);
    }
    // A pending edge needs only the remainder of the sensor's 2 ms wait, not another frame.
    if (irqHighSeen && !sensorLost && irqModeActive()) {
      uint32_t elapsedUs = micros() - irqHighUs;
      if (elapsedUs >= AS3935_IRQ_WAIT_US) return;
      restMs = min(restMs, (uint32_t)((AS3935_IRQ_WAIT_US - elapsedUs + 999) / 1000));
    }
    waitSampling(restMs);
    return;
  }
#if USE_IRQ_TUNING
  CRUMB(CS_SLEEP);
  lightSleepOnce();
#endif
}
