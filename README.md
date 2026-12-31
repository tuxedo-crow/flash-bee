# Flash Bee

**Flash Bee is a pocket lightning detector with a round touchscreen. It estimates how far away a storm is and shows how the readings change. It works offline.**

<img src="guide/images/device.jpg" alt="Flash Bee showing a strike more than 40 km away" width="300" align="right">

Flash Bee was designed by **gokux** and published on Instructables: [Flash Bee: Handheld Lightning Sensing and Ranging Device](https://www.instructables.com/Flash-Bee-Handheld-Lighting-Sensing-and-Ranging-De/). It pairs an AS3935 lightning sensor with a Seeed XIAO ESP32-C3 and a round touchscreen, in a case that clips to a backpack.

This version adds a storm chart, a flash-to-thunder timer, saved records and optional Home Assistant reporting. You can use the original case. An extra wire from the sensor’s IRQ pad to D2 lets the firmware tune the antenna.

**If you hear thunder, go indoors immediately.** Flash Bee can miss lightning and can report false strikes. Its green ALL CLEAR message only marks the end of a timer. The [National Weather Service](https://www.weather.gov/safety/lightning-safety-overview) advises waiting at least 30 minutes after the last lightning or thunder before going back outside.

[Quick Start (PDF)](Flash%20Bee%20Quick%20Start.pdf) · [Illustrated user and build guide (PDF)](Flash%20Bee%20Guide.pdf) · [Screen reference](docs/using.md)

<br clear="right">

## Reading the display

| Display | What it means |
|---|---|
| Waiting, with moving rings | Listening for sensor reports. The rings do not indicate direction. |
| Distance | The AS3935 estimates the near edge of a storm, up to 40 km (about 25 miles). |
| APPROACHING, MOVING AWAY or STEADY | A trend based on recent distance estimates. It needs at least three readings spanning two minutes. |
| NEEDS ANOTHER STRIKE | One strike so far, and no SHELTER. It counts once a second one comes 10 seconds to 15 minutes later. |
| ACTIVITY | A confirmed report in the past 15 minutes and no SHELTER alert. |
| SHELTER | A report within 16 km (about 10 miles) in the past 30 minutes, or at least five reports in 15 minutes. Unknown distances count toward the five. Out-of-range reports do not. One strike alone never starts it. |
| ALL CLEAR IN | Each close report restarts the 30-minute countdown. If sensing is healthy and no alert remains, ALL CLEAR can appear in green for one minute when the countdown ends. |
| NOT CLEAR: SENSOR GAP | Shown instead of the green ALL CLEAR when strikes were not counted for a part of the 30 minutes. |
| TOO NOISY: ALERTS OFF | Heavy electrical noise. Strikes are ignored, real ones too. A dark screen lights once after 10 minutes of it. |
| SENSOR LOST | The sensor stopped answering, so no lightning is detected. It lights a dark screen. |
| MUTED: ALERTS OFF | Muted from a computer for a test. Strikes are ignored. |

The dark screen keeps a faint glow on purpose, because the sensor is quieter that way. A fully dark screen means the unit is off or its battery is empty: it is not listening. The three brightness levels are 160, 200 and 255 of 255. The **Signal** page checks for noise, to help you pick a good spot.

Swipe to the **Storm chart** to see the last hour in five-minute bars. The dots show distances for up to 256 recent reports. A **+** after a 15-minute count means there may have been more. The alert keeps the five qualifying reports it needs even if the chart fills with out-of-range readings.

**Flash-to-bang** measures the time from a flash to its thunder. From indoors, tap anywhere on that page at the flash and again at the thunder. The second press may last up to a second, and a strike does not take you off the page while the screen is on. At 2.0 seconds it shows **0.40 mi**. At 2.2 seconds it shows **0.44 mi**. Miles at or above one and all kilometre estimates use one decimal. The three most recent results stay visible. The sensor and timer can disagree because they estimate different things.

**Records** survive power-off. Holding RESET on that page for three seconds clears them along with the live alert and countdown. To try a simulated storm without changing records, hold a finger still on Main for three seconds. Hold again to stop. The demo does not start during a real alert. A restart starts fresh: an alert and its countdown are gone.

## Build and run

**Version note.** The original v0.1.0 pre-release images enable light sleep and can produce repeated false alerts. Build from this branch for the current firmware and use the guides linked above.

1. Gather the Grove AS3935 sensor, [XIAO ESP32-C3](https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/), [Round Display for XIAO](https://wiki.seeedstudio.com/get_start_round_display/), battery, switch, wire, screws and printed case. The [build guide](Flash%20Bee%20Guide.pdf) covers parts, wiring, assembly and first boot.
2. On a Mac with Homebrew, connect only the intended board with a USB data cable. Run `bash flash.sh c3` from the project folder. The script stops if it finds more than one USB modem port. This version has larger app slots (1.88 MB), which one flash over USB sets up. For that, the Arduino IDE, other wiring or an existing unit, see [Building and flashing](docs/building.md#flashing).
3. Check the calibration and build with `status` in the serial monitor. Press Ctrl-C to exit. WiFi is off until configured. See the [network reference](docs/firmware.md#network) for OTA, MQTT and Home Assistant.

## Twin Bolt desk stand

The two lightning bolts cradle the **original soldered Flash Bee** at a 22° angle. Tapered side bolsters behind the bolts limit sideways rocking while leaving the switch and USB port accessible. Both versions print without supports. The deeper solderless case needs a different stand.

**Already printed the stand?** Add [just the two bolsters](enclosure/twin-bolt/exports/flash-bee-twin-bolt_bolsters.core1.stl) in about 13–14 minutes. The [illustrated instructions](enclosure/twin-bolt/README.md#add-bolsters-to-an-existing-stand) show how they fit.

| Prusa XL · one print | Single extruder · two prints |
| --- | --- |
| [![Twin Bolt mockup with solid yellow bolts](enclosure/twin-bolt/views/xl.jpg)](enclosure/twin-bolt/views/xl.jpg) | [![Twin Bolt mockup with yellow faces on dark bolts](enclosure/twin-bolt/views/faces.jpg)](enclosure/twin-bolt/views/faces.jpg) |
| [XL project](enclosure/twin-bolt/exports/flash-bee-twin-bolt-xl.3mf) · Tool 1 dark, Tool 2 yellow | [Dark stand](enclosure/twin-bolt/exports/flash-bee-twin-bolt_dark.core1.stl) + [yellow faces](enclosure/twin-bolt/exports/flash-bee-twin-bolt_faces.core1.stl) |

These mockups show a simulated reading. The new bolsters have passed CAD and slicing checks and still need a physical fit check. Try the [10-minute gauge](enclosure/twin-bolt/exports/flash-bee-twin-bolt_fit_test.core1.stl) first.

**[Download the complete print kit](enclosure/twin-bolt/Flash-Bee-Twin-Bolt.zip?raw=1)** · [Illustrated print and assembly guide](enclosure/twin-bolt/README.md)

## What has been tested

- **Firmware.** The soldered ESP32-C3 unit ran simulated strikes, a 30-minute countdown and the Flash-to-bang checks. Main draws at 30 fps and sends only the pixels that the rings change. Those bench checks ran on earlier builds. The [bench notes](docs/firmware.md#bench-checks) describe the limits of these checks. Run `bash tests/run.sh` with a C++17 compiler for the ten host test suites. The C6 has compile coverage only.
- **Power.** The screen turns off independently of processor sleep, and keeps a glow behind it. Light sleep defaults to off because it triggered false reports on battery. The unit switches itself off at 3.60 V and starts again at 3.80 V on a charger. Expect about 6 hours per charge from a 400 mAh cell with WiFi off. That is worked out from the log of one run, not a full run on this version. Earlier versions ran about 14 hours. False alerts can still occur. See [battery tests](docs/firmware.md#light-sleep) and [low-battery cutoff](docs/firmware.md#low-battery-cutoff).
- **Network.** MQTT and Home Assistant discovery have been exercised. Overnight reliability with the revised WiFi buffer limits remains unverified.
- **Enclosures.** The soldered unit uses gokux’s case. The printed [travel case](docs/building.md#travel-case) works. The [solderless enclosure](docs/building.md#solderless-enclosure) and microSD adapter are untested designs.

## In this repo

| Path | What it is |
|---|---|
| `FlashBee/` | Arduino firmware |
| `tests/` | Host tests for alerts, noise handling, timer formatting, display updates, MQTT commands and battery cutoff |
| `Flash Bee Quick Start.pdf`, `Flash Bee Guide.pdf` | Printable guides, built by `guide/make_guide.py` |
| `Flash Bee/` | gokux's case: STL, STEP and PrusaSlicer projects |
| `enclosure/` | OpenSCAD designs and prints for the [Twin Bolt stand](enclosure/twin-bolt/README.md), travel case and solderless case, plus a concept study |
| `tools/provision.py` | Sets WiFi, OTA and MQTT over USB |
| [`docs/using.md`](docs/using.md) | What every screen means |
| [`docs/building.md`](docs/building.md) | Wiring, flashing, enclosures, rebuilding the guides |
| [`docs/firmware.md`](docs/firmware.md) | Full technical reference: every change from the original, sensor details, network, MQTT topics, power, test console |

## License

Flash Bee was designed by gokux and published under [Creative Commons Attribution-NonCommercial-ShareAlike 4.0](LICENSE). This project is derived from it and uses the same license. That covers the firmware, guides, enclosure designs and print files. You may use, change and share it non-commercially if you credit gokux and this project and share your changes under the same license. The build photos in the guide are gokux's.
