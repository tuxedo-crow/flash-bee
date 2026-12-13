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
| ACTIVITY | At least one report in the past 15 minutes and no SHELTER alert. |
| SHELTER | A report within 16 km (about 10 miles) in the past 30 minutes, or at least five reports in 15 minutes. Unknown distances count toward the five. Out-of-range reports do not. |
| ALL CLEAR IN | Each close report restarts the 30-minute countdown. If sensing is healthy and no alert remains, ALL CLEAR can appear in green for one minute when the countdown ends. |

Swipe to the **Storm chart** to see the last hour in five-minute bars. The dots show distances for up to 256 recent reports. A **+** after a 15-minute count means there may have been more. The alert keeps the five qualifying reports it needs even if the chart fills with out-of-range readings.

**Flash-to-bang** measures the time from a flash to its thunder. From indoors, tap anywhere on that page at the flash and again at the thunder. At 2.0 seconds it shows **0.40 mi**. At 2.2 seconds it shows **0.44 mi**. Miles at or above one and all kilometre estimates use one decimal. The three most recent results stay visible. The sensor and timer can disagree because they estimate different things.

**Records** survive power-off. Holding RESET on that page for three seconds clears them along with the live alert and countdown. To try a simulated storm without changing records, hold a finger still on Main for three seconds. Hold again to stop.

## Build and run

**Version note.** The original v0.1.0 pre-release images enable light sleep and can produce repeated false alerts. Build from this branch for the current firmware and use the guides linked above.

1. Gather the Grove AS3935 sensor, [XIAO ESP32-C3](https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/), [Round Display for XIAO](https://wiki.seeedstudio.com/get_start_round_display/), battery, switch, wire, screws and printed case. The [build guide](Flash%20Bee%20Guide.pdf) covers parts, wiring, assembly and first boot.
2. On a Mac with Homebrew, connect only the intended board with a USB data cable. Run `bash flash.sh c3` from the project folder. The script uses the first USB modem port. For the Arduino IDE, other wiring or an existing unit, see [Building and flashing](docs/building.md#flashing).
3. Check the calibration and build with `status` in the serial monitor. Press Ctrl-C to exit. WiFi is off until configured. See the [network reference](docs/firmware.md#network) for OTA, MQTT and Home Assistant.

## What has been tested

- **Firmware.** The soldered ESP32-C3 unit ran simulated strikes, a 30-minute countdown and the Flash-to-bang checks. Main held 30.3 fps while average display transfer time fell from 16.8 to 12.0 ms. The [bench notes](docs/firmware.md#bench-checks) describe the limits of these checks. Run `bash tests/run.sh` with a C++17 compiler for the four host test suites. The C6 has compile coverage only.
- **Power.** The screen turns off independently of processor sleep. Light sleep defaults to off because it triggered false reports on battery. False alerts can still occur late in a charge. An earlier build ran about 13 h 50 min on a 400 mAh cell with WiFi off. Runtime on the current build is unmeasured. See [battery tests](docs/firmware.md#light-sleep) and [low-battery cutoff](docs/firmware.md#low-battery-cutoff).
- **Network.** MQTT and Home Assistant discovery have been exercised. Overnight reliability with the revised WiFi buffer limits remains unverified.
- **Enclosures.** The soldered unit uses gokux’s case. The printed [travel case](docs/building.md#travel-case) works. The [solderless enclosure](docs/building.md#solderless-enclosure) and microSD adapter are untested designs.

## In this repo

| Path | What it is |
|---|---|
| `FlashBee/` | Arduino firmware |
| `tests/` | Host tests for alerts, timer formatting, display updates and battery cutoff |
| `Flash Bee Quick Start.pdf`, `Flash Bee Guide.pdf` | Printable guides, built by `guide/make_guide.py` |
| `Flash Bee/` | gokux's case: STL, STEP and PrusaSlicer projects |
| `enclosure/` | OpenSCAD designs: the travel case, the solderless case (not printed) and a concept; sliced files in `exports/` |
| `tools/provision.py` | Sets WiFi, OTA and MQTT over USB |
| [`docs/using.md`](docs/using.md) | What every screen means |
| [`docs/building.md`](docs/building.md) | Wiring, flashing, enclosures, rebuilding the guides |
| [`docs/firmware.md`](docs/firmware.md) | Full technical reference: every change from the original, sensor details, network, MQTT topics, power, test console |

## License

Flash Bee was designed by gokux and published under [Creative Commons Attribution-NonCommercial-ShareAlike 4.0](LICENSE). This project is derived from it and uses the same license. That covers the firmware, guides, enclosure designs and print files. You may use, change and share it non-commercially if you credit gokux and this project and share your changes under the same license. The build photos in the guide are gokux's.
