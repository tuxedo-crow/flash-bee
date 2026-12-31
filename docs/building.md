# Building and flashing

Parts, wiring, the enclosures, flashing the firmware and rebuilding the PDF guides. The full illustrated build is the "Build your own" chapter of `Flash Bee Guide.pdf`.

## Documentation

- `Flash Bee Quick Start.pdf`: two pages for the first five minutes (switching on, the Main page, pages, alerts, charging, demo, safety).
- `Flash Bee Guide.pdf`: the full user guide, plus a "Build your own Flash Bee" chapter (parts, printing, wiring, flashing, first test).

Both are built from `guide/make_guide.py` (reportlab; photos in `guide/images`, gokux's build photos are CC BY-NC-SA 4.0). Rebuild them after UI or hardware changes:

```
python3 guide/make_guide.py guide/images "Flash Bee Guide.pdf"
python3 guide/make_guide.py --quick guide/images "Flash Bee Quick Start.pdf"
```

Without reportlab installed, prefix each with `uv run --with reportlab --with pillow`.

## Flashing

The standard build targets a XIAO ESP32-C3 with the sensor on D4/D5 and its IRQ wire on D2. The C6 has compile coverage only. For a microSD adapter, first follow [Solderless wiring](#solderless-wiring-microsd-slot).

On macOS with Homebrew, connect the board with a USB data cable and close other serial monitors. Run `bash flash.sh c3` from the project folder. If more than one `/dev/cu.usbmodem*` device is plugged in, the script stops and lists them: unplug the others, or name the port with `PORT=/dev/cu.usbmodemXXXX bash flash.sh c3`. Check the build and sensor status at 115200 baud with `status`. Exit the monitor with Ctrl-C.

**Flash layout.** `FlashBee/partitions.csv` gives two app slots of 1,966,080 bytes instead of the default 1,310,720, taken from a file system that this firmware does not use. The core picks the file up by itself, in `flash.sh` and in the IDE, on the C3 and the C6. The settings, records and the core dump stay at the same addresses, so the first USB flash with it keeps them. An update over WiFi cannot change the layout.

**A unit with the old layout** (last flashed over USB with slots of 1.25 MB) can take this version over WiFi as it is: the image has about 1,243,000 bytes and the old slot 1,310,720. To give it the new layout, flash it once over USB, with `flash.sh` or by writing the partition table at `0x8000`, `boot_app0.bin` at `0xe000` and the app at `0x10000`. The settings stay.

For an existing unit, use a normal sketch upload with flash erasure disabled. Writing a merged image at address `0x0` can overwrite NVS, including WiFi settings, antenna tuning, strike records and battery history.

The script installs missing tools and libraries. The firmware is tested on ESP32 core **3.3.10**, and that is the version it installs. An installed core is left alone, with a warning when it is another version; `bash flash.sh --update [c3|c6]` (or `FLASHBEE_UPDATE=1`) replaces it with 3.3.10. Core 4.0.0 was never run on the board. Its builds are larger; they did not fit the 1.25 MB slots of the old partition table on the C6, and were not built again for the 1.88 MB slots.

To use the Arduino IDE instead, follow these steps.

1. In Boards Manager, install **esp32 by Espressif**, version **3.3.10** (the tested one; 4.0.0 is too large for the C6).
2. Install libraries via Sketch > Include Library > Add .ZIP Library:
   - https://github.com/Seeed-Studio/Seeed_Arduino_RoundDisplay
   - https://github.com/Seeed-Studio/Seeed_GFX
   - PubSubClient (Library Manager, or `arduino-cli lib install PubSubClient`; `flash.sh` installs it)
   - Remove or rename any stock TFT_eSPI library first. Seeed_GFX is a fork of it and they conflict.
3. Open `FlashBee/FlashBee.ino`.
4. Board: **XIAO_ESP32C3** (or XIAO_ESP32C6). `driver.h` uses D-pin names, so no board edit is needed. Leave Tools > Partition Scheme as it is: the sketch brings its own (the IDE goes on counting against 1.3 MB; on the C3 "Minimal SPIFFS" shows the right number).
5. Round Display's onboard switch: ON.
6. Upload. Serial monitor at 115200.

## Hardware notes

- AS3935 Grove board: remove the JST socket and bridge 0-3V, REG, CS, SI1 (I2C mode, 3.3 V). I2C address 3.
- Connect D4 to SDA, D5 to SCL, 3V3 to VCC and GND to GND. Connect D2 to IRQ for antenna tuning and interrupt detection. If the IRQ wire is absent, set `USE_IRQ_TUNING` to `0` in `FlashBee/FlashBee.h` before compiling.
- Battery: on the Round Display's JST 1.25 socket. Only + goes through the slide switch. The switch is in series, so the device must be on to charge.
- The display charges at about 485 mA. Use a cell of at least 500 mAh, or confirm a 400 mAh cell allows a 0.5 A charge.
- Battery reading: the Round Display's KE switch (a 2-toggle DIP between the microSD slot and the XIAO header; set both toggles ON) must be ON. ON connects the battery divider to A0/D0 and the backlight control to D6; the digital side frees both pins. It connects a divider (cell voltage / 2) to D0. The percentage comes from a Li-ion discharge table (`battPctFromMv` in `battery.ino`): 100 % at 2100 mV at D0 (4.20 V), 15 % at 1850 mV (3.70 V), 0 % at 1800 mV (3.60 V, where the low-battery cutoff switches the device off), linear between the points, after the reading is scaled by `BATT_CAL_PERMILLE` (1031: this C3 read a full cell as 2039 mV). The table is a generic single-cell curve, not measured on this pack. Below 1500 mV or above 2300 mV, or with noisy samples, the screen shows "--".
- For a screen check, hold a finger still on Main for three seconds. Hold again to stop the demo. Run `status` to check the sensor, calibration and tuning separately.

### Solderless wiring (microSD slot)

**Leave IRQ disconnected and set `USE_IRQ_TUNING` to `0` in `FlashBee/FlashBee.h` before compiling.** The default build reserves D2 for IRQ and skips the slot probe.

- Instead of soldering to D4/D5, plug a microSD "sniffer" adapter into the Round Display's microSD slot and wire the sensor to it. The firmware never uses the SD card.
- CS/DAT3 (card pin 2, XIAO D2) to SDA. DO/DAT0 (card pin 7, XIAO D9) to SCL. VCC to VCC. GND to GND. The display already has 4.7k pull-ups on both lines.
- The sensor keeps I2C address 3. Remove the SD card. Do not use both wirings at once.
- At boot the firmware tries D4/D5 first, then the microSD slot, and logs `[AS3935] Found on D4/D5` or `[AS3935] Found on microSD slot (D2/D9)`. The console `status` line shows `bus=D4D5` or `bus=SD`.
- This bus is bit-banged in software at about 100 kHz, because the C3 has one I2C controller and the touch panel uses it. Not tested on hardware yet.

## Solderless enclosure

A possible direction, not printed yet: nothing in this section has been checked on hardware.

`enclosure/flashbee_case.scad` (OpenSCAD, `part` = front, back, lever, fit_test, assembly, exploded). Sliced STL and bgcode for the Core One+ (PETG, 0.20 mm BALANCED) are in `enclosure/exports/`. Outside size 58 x 84.5 x 30 mm. The only soldering left is the four AS3935 bridges (0-3V, REG, CS, SI1). Every JST socket stays on.

Parts:

- XIAO ESP32-C3 with pre-soldered headers, Round Display for XIAO, Grove AS3935 (Grove socket kept).
- microSD sniffer adapter with the 8-pin header already fitted, pins on the side without the gold fingers (SparkFun TOL-09419 size: 47 x 28 mm, 24 mm tongue).
- Grove to 4-pin female jumper cable (20 cm).
- 1S LiPo with a JST 1.25 (PicoBlade) plug, up to 26 x 26 x 12 mm (902025 or 102525). Check the polarity against the display's BAT socket before plugging in.
- 2 x M3 x 10 screws.

Print: front (face down, 58 min), back (46 min), lever (2 min). Print `fit_test` first (10 min): the display must drop into the ring and sit flat under the lip.

Assembly:

1. Bridge the four pads on the AS3935. Set the Round Display's KE switch to ON.
2. Put the display face down into the front. The FPC fold goes to the gap in the ring (right side), the XIAO USB-C points to the top opening.
3. Push the sniffer tongue fully into the display's microSD slot (gold fingers toward the display). Its header lands on the left.
4. Wire the Grove cable to the sniffer: yellow SCL to DO/DAT0, white SDA to CS/CD/DAT3, red VCC to VCC, black GND to GND. Plug the Grove end into the sensor.
5. Put the lever in from the inside: tab out through the slot in the right wall, then lift the hub onto the pin; the fork goes over the display switch knob.
6. Snap the sensor into the lid cradle (components and Grove socket toward the lid, socket on the left). Put the battery in the bay and plug it into the display's JST socket. Coil the spare cable in the chin, left of the sniffer.
7. Hook the lid's top tongue into the groove, close it, and fit the two M3 screws.

The thumb tab works the display's power switch. Leave the switch on while charging.

Not checked on hardware: the knob travel and the lever fork (from the footprint drawing), the sensor board size (42 x 23 mm estimate), the sniffer outline (SparkFun drawing), and which screen rotation is upright. The display is turned 90 degrees from the original build, so if the picture is sideways, send `set rot 1` (or `set rot 3`) on the serial console.

## Twin Bolt desk stand

All three versions have side bolsters built into the stand. They hold the original soldered case at a 22° tilt and leave room for the bottom switch and a charging cable. Try the [fit gauge](../enclosure/twin-bolt/exports/flash-bee-twin-bolt_fit_test.core1.stl) first to check the width and depth.

If you already printed the original stand, you can [add just the two bolsters](../enclosure/twin-bolt/README.md#add-bolsters-to-an-existing-stand). Dry-fit them behind the lightning bolts before gluing.

On a Prusa XL, use the two-color project with dark PETG on Tool 1 and yellow PETG on Tool 2. On a single extruder, print the socketed stand upright and the two yellow faces flat with their pegs up. Dry-fit the pegs before gluing. For one color throughout, use the plain stand without sockets.

[![Exploded CAD view of the two yellow faces and the diamond sockets](../enclosure/twin-bolt/views/attachment.jpg)](../enclosure/twin-bolt/views/attachment.jpg)

[Download the print kit](../enclosure/twin-bolt/Flash-Bee-Twin-Bolt.zip?raw=1) and open `Print Guide.html` for the instructions or `views/rotate.html` to inspect the assembly offline.

## Travel case

`enclosure/flashbee_travel_case.scad` is a protective clamshell for the assembled device (gokux's case). It prints open and flat in one piece with no supports: two 12 mm deep trays joined by a five-knuckle print-in-place hinge, closed by two 10 x 5 x 3 mm block magnets glued into bosses on the front walls. Inside 54.6 x 99.9 x 24.0 mm; as printed 141.4 x 104.4 x 16.7 mm.

Sliced files for the Prusa Core One HF 0.4 are in `enclosure/exports/` (`flashbee_travel_case_*`), made for a semi-rigid flexible PETG with the Generic PLA Silk profile. Print `fit_test` first: it has one hinge pair and both magnet wells.

Printed and in use: the hinge, the fit around the device and the magnet clasp all work. Open the case gently the first time to break any stringing in the hinge.

## Enclosure concept (v3)

`enclosure/concepts/v3/` is a looks-only study (not printable) of how the solderless case could get back the shape of gokux's original. See its README.
