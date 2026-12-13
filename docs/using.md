# Using Flash Bee

What the screens mean and what to do when it warns you. The same material, with pictures, is in [Flash Bee Quick Start](../Flash%20Bee%20Quick%20Start.pdf) and [Flash Bee Guide](../Flash%20Bee%20Guide.pdf).

**Turning it on and off.** Slide the switch on the bottom of the case. The screen shows the FLASH BEE splash (with the owner’s line if set) and the device starts listening for lightning. Slide it back to switch off.

**Pages.** Swipe left or right across the screen to change pages. The dots at the bottom show where you are. If you leave it on another page for 2 minutes, it goes back to the main page by itself. A real strike also brings you back to Main. Both shortcuts pause while you are timing thunder.

1. **Main.** Until lightning is detected, it shows "--" and "waiting..." while green rings move in toward the centre. That means it is listening, not stuck. The rings turn red during SHELTER. They do not point anywhere: the sensor cannot tell the direction of a strike. It can show that for days between storms. After a strike:
   - The big number estimates the distance to the near edge of the storm. The [AS3935 datasheet](https://www.sciosense.com/wp-content/uploads/2026/09/SC-003226-DS-1-AS3935-Lightning-Sensor-Datasheet.pdf#page=13) explains how the sensor uses several strikes to estimate that distance. "OVERHEAD" means less than 1 mile. ">25 mi" means too far to measure.
   - "STRIKES" counts strikes since it was switched on. "ENERGY" is how strong the last one was.
   - "12s ago" tells you how long ago the last strike was. After 15 minutes without a strike the distance turns dim grey: it is an old reading then.
   - APPROACHING, MOVING AWAY and STEADY describe the trend in recent distance estimates. A + after the 15-minute count means there may have been more reports.
   - The small battery shows how full the battery is. It turns red-orange under 15 %. "--" means no reading: the battery is not connected (switch the device on), or the small KE switch on the screen board is not ON.
   - `STAT`, `PORT` or `CHAS` at the top shows the sensor profile (see Settings). A small WiFi symbol right of the battery shows when WiFi is on (filled = connected).
2. **Storm chart.** Dots show distances from the most recent 256 reports in the last hour. Distance increases from bottom to top and time runs left to right. The dashed line marks 10 miles. The five-minute bars also count unknown and out-of-range reports.
3. **Flash-to-bang.** From indoors, tap anywhere at the flash and again at the thunder. The timer divides seconds by 5 for miles or 3 for km. Below one mile, 2.0 seconds shows **0.40 mi** and 2.2 seconds shows **0.44 mi**. At one mile or more and in km it shows one decimal. The last three results stay on screen. A sensor report from the past minute may appear beside your result. It estimates the storm edge and may refer to a different flash. After 60 seconds the timer shows “TOO FAR TO HEAR”. Tap once to get ready, then tap at the next flash.
4. **Records.** All-time records: closest strike, strongest strike, biggest storm, all strikes, number of storms. They stay when you switch off. Only real strikes count. To clear them, hold your finger on RESET for 3 seconds until the bar is full. This also clears the alert and the 30-minute countdown. A tap does nothing, so you cannot do it by accident.
5. **Settings.** Tap a button to change it:
   - **Profile.** Tap to step through AUTO, STATION, PORTABLE and STORMCHASE. Leave it on **AUTO**: it picks STATION at home (while the WiFi is connected) and PORTABLE away from home. STORMCHASE (red) is for watching a storm yourself: it reports every flicker, so it gives false strikes if you leave it on, and it forgets itself when you switch off. The main page shows the profile at the top (`STAT`, `PORT`, `CHAS`).
   - **Units.** Miles or km.
   - **Brightness.** Three levels. Lower saves battery.
   - **Screen off after.** How long the screen stays on without a touch or a strike (30 seconds to 10 minutes, or never). A touch or a strike lights it again; the first touch only wakes it. It stays on while the alert says SHELTER.
6. **Nerd stats.** Sensor numbers, battery voltage, how long it has been on. RESET FILTERS puts the sensor's noise settings back to normal (use it if the sensor stays deaf after a noisy spell). It does not change the alert.

**Alert.** A flashing **SHELTER** means go indoors. It appears for 30 minutes after a report within 10 miles (16 km), or while at least five reports fall within 15 minutes. The five include unknown distances and exclude out-of-range reports. Otherwise, any report in the last 15 minutes shows **ACTIVITY**. “ENV TOO NOISY” warns that the sensor is overwhelmed. “SENSOR LOST” means it stopped answering and the device is trying to reconnect.

**All clear.** Each close report restarts “ALL CLEAR IN 30:00”. When the timer expires, Main can show green “ALL CLEAR” for one minute if sensing is healthy, unmuted and no other alert is active. This message only means the timer ended. Flash Bee can miss lightning and cannot hear thunder.

**Demo.** To see how it looks without a storm, hold a finger still on Main for 3 seconds. A bar fills up. The words "DEMO - NOT REAL" and a magenta ring show that the strikes are fake. Hold 3 seconds again to stop. The demo also stops by itself after 10 minutes, if a real strike is detected, or when you switch off. Demo strikes never go into your records.

**Network.** Optional. Without a WiFi name set the radio is never started. See the [network reference](firmware.md#network) for setup. The WIFI row on Nerd stats shows the address and signal.

**Charging.** Plug in the USB-C cable. The device must be switched on to charge. While it is plugged in, the percentage reads high and reaches 100 % before the pack is really full, so leave it on the charger a while longer. On battery the percentage is an estimate.

**Battery.** Charge when the battery icon turns red-orange (under 15%). Nerd stats shows the cell voltage. Three consecutive low readings below 3.45 V trigger deep sleep. The unit checks every 10 minutes and resumes at 3.75 V. Earlier tests with a 400 mAh cell reached about 13 h 50 min with WiFi off and the screen mostly dark. With WiFi on it was still running after 9.3 hours. Runtime on this version is unmeasured. False alerts can occur even with light sleep off, especially late in a charge.

**Safety.** Go indoors as soon as you hear thunder. The [National Weather Service](https://www.weather.gov/safety/lightning-safety-overview) advises waiting at least 30 minutes after the last lightning or thunder before going back outside. Never rely on the display to decide when it is safe to leave shelter.
