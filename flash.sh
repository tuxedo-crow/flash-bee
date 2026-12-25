#!/usr/bin/env bash
# Flash Bee: compile + flash to a XIAO ESP32-C3 with arduino-cli.
# Usage: bash flash.sh [--update] [c3|c6]   (needs arduino-cli)
#   PORT=/dev/cu.usbmodemXXXX bash flash.sh   picks the board when more than one is plugged in.
#   The firmware is tested on one ESP32 core version (ESP32_CORE below). It is installed when no core is there.
#   --update (or FLASHBEE_UPDATE=1) refreshes the package index and replaces an installed core of another version;
#   without it an installed core is left alone (no network round-trips per flash) and a warning names both versions.
#   FLASHBEE_CORE=x.y.z installs and uses another version: core 4.0.0 was never run on the board.
set -euo pipefail

UPDATE="${FLASHBEE_UPDATE:-0}"
if [ "${1:-}" = "--update" ]; then UPDATE=1; shift; fi
BOARD="${1:-c3}"
case "$BOARD" in
  c3) FQBN="esp32:esp32:XIAO_ESP32C3" ;;
  c6) FQBN="esp32:esp32:XIAO_ESP32C6" ;;
  *) echo "Usage: $0 [--update] [c3|c6]"; exit 1 ;;
esac

ESP32_CORE="${FLASHBEE_CORE:-3.3.10}"
ESP32_URL="https://espressif.github.io/arduino-esp32/package_esp32_index.json"
SKETCH="$(cd "$(dirname "$0")/FlashBee" && pwd)"
export ARDUINO_LIBRARY_ENABLE_UNSAFE_INSTALL=true   # allows lib install from git URLs

command -v arduino-cli >/dev/null || brew install arduino-cli

CORE_LINE="$(arduino-cli core list 2>/dev/null | grep '^esp32:esp32 ' || true)"
CORE_HAVE="$(echo "$CORE_LINE" | awk '{print $2}')"
if [ -n "$CORE_HAVE" ] && [ "$UPDATE" != "1" ] && { [ -z "${FLASHBEE_CORE:-}" ] || [ "$CORE_HAVE" = "$ESP32_CORE" ]; }; then
  echo "== ESP32 core: installed ($CORE_HAVE)"
  if [ "$CORE_HAVE" != "$ESP32_CORE" ]; then
    echo "WARNING: the firmware is tested on ESP32 core $ESP32_CORE, not $CORE_HAVE. 'bash flash.sh --update' installs $ESP32_CORE."
  fi
else
  echo "== ESP32 core: installing $ESP32_CORE${CORE_HAVE:+ (replaces $CORE_HAVE)}"
  arduino-cli core update-index --additional-urls "$ESP32_URL"
  arduino-cli core install "esp32:esp32@$ESP32_CORE" --additional-urls "$ESP32_URL"
fi

echo "== Libraries"
LIBDIR="$(arduino-cli config get directories.user 2>/dev/null || echo "$HOME/Documents/Arduino")/libraries"
[ -d "$LIBDIR/Seeed_GFX" ] || [ -d "$LIBDIR/Seeed_GFX-master" ] || \
  arduino-cli lib install --git-url https://github.com/Seeed-Studio/Seeed_GFX.git
[ -d "$LIBDIR/Seeed_Arduino_RoundDisplay" ] || [ -d "$LIBDIR/Seeed_Arduino_Round_display" ] || \
  arduino-cli lib install --git-url https://github.com/Seeed-Studio/Seeed_Arduino_RoundDisplay.git
[ -d "$LIBDIR/PubSubClient" ] || arduino-cli lib install PubSubClient
if [ -d "$LIBDIR/TFT_eSPI" ]; then
  echo "WARNING: $LIBDIR/TFT_eSPI conflicts with Seeed_GFX. Rename or remove it if the build picks the wrong one."
fi

echo "== Build stamp"
bash "$(dirname "$0")/stamp.sh"

echo "== Compile ($FQBN)"
# FlashBee/partitions.csv gives app slots of 1.88 MB. The board's menu does not know that (the C6 has no scheme of this size),
# so the size check needs the number too.
arduino-cli compile --fqbn "$FQBN" --build-property upload.maximum_size=1966080 "$SKETCH"

echo "== Find port"
PORT="${PORT:-}"
if [ -z "$PORT" ]; then
  PORTS="$(ls /dev/cu.usbmodem* 2>/dev/null || true)"
  if [ "$(echo "$PORTS" | grep -c .)" -gt 1 ]; then
    echo "More than one board is plugged in:"
    echo "$PORTS"
    echo "Unplug the others, or name the port: PORT=/dev/cu.usbmodemXXXX bash flash.sh $BOARD"
    exit 1
  fi
  PORT="$PORTS"
fi
if [ -z "$PORT" ] || [ ! -e "$PORT" ]; then
  [ -z "$PORT" ] || echo "$PORT is not there."
  echo "No /dev/cu.usbmodem* port. Plug in the XIAO with a data cable."
  echo "If it still doesn't show: hold BOOT, tap RESET, release BOOT, then rerun."
  exit 1
fi
echo "Port: $PORT"

echo "== Upload"
arduino-cli upload -p "$PORT" --fqbn "$FQBN" "$SKETCH"

echo "== Serial monitor (Ctrl-C to exit)"
sleep 2
for _ in 1 2 3 4 5 6 7 8 9 10; do             # the port goes away while the board restarts
  [ -e "$PORT" ] && break
  sleep 1
done
if [ ! -e "$PORT" ]; then
  echo "The upload is done, but $PORT did not come back. Unplug the board and plug it in again for the serial monitor."
  exit 0
fi
arduino-cli monitor -p "$PORT" -c baudrate=115200
