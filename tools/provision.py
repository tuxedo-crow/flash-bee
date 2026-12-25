#!/usr/bin/env python3
"""Flash Bee provisioning: set WiFi, OTA and MQTT settings over the USB serial console.

    python3 tools/provision.py [port]
    uv run --with pyserial tools/provision.py [port]

Checks that a Flash Bee answers on the port. Then asks for the WiFi SSID, WiFi password, OTA password, MQTT host,
MQTT user and MQTT password (Enter skips a field; every password is read with getpass, so it is not echoed).
Sends the matching console lines and prints the board's replies, which never contain a password. Stops at the first
line that the board does not confirm (exit code 1).
The port is opened without resetting the board (RTS low first, then DTR low;
setting DTR first resets the C3 on macOS).
Nothing is written to disk. Only pyserial is needed.
"""
import getpass
import glob
import sys
import termios
import time

try:
    import serial
except ImportError:
    sys.exit("pyserial is missing. Run: uv run --with pyserial tools/provision.py")

PROBE_S = 10           # a board that has just restarted needs about 5 s before it answers
REPLY_S = 3            # the board can be busy with WiFi for a moment
LINE_MAX = 80          # CON_LINE_MAX in FlashBee.h: longer console lines are discarded


def open_port(path):
    s = serial.Serial(path, 115200, timeout=0.1)
    s.rts = False      # RTS first, then DTR: the other order, or a plain open with DTR set, resets the board
    s.dtr = False
    return s


def read_for(s, seconds):
    end = time.time() + seconds
    buf = b""
    while time.time() < end:
        buf += s.read(4096)
    return buf.decode(errors="replace")


def send(s, line):
    """Send one console line, print the board's reply lines. Returns True if the board confirmed this line."""
    if len(line) >= LINE_MAX:
        print(f"  skipped: the line is {len(line)} characters, the console takes {LINE_MAX - 1}")
        return False
    s.reset_input_buffer()
    s.write((line + "\n").encode())
    reply, end = "", time.time() + REPLY_S
    while time.time() < end and "[CON] ok " + line.split()[0] not in reply and "[CON] err" not in reply:
        reply += read_for(s, 0.2)
    reply += read_for(s, 0.4)            # the rest of the answer
    ok = False
    for ln in reply.splitlines():
        ln = ln.strip()
        if ln.startswith("[CON]") or ln.startswith("[WIFI]") or ln.startswith("[MQTT]") or ln.startswith("[OTA]"):
            print("  " + ln)
        if ln.startswith("[CON] ok " + line.split()[0]):
            ok = True
    if not ok:
        print("  no 'ok' from the board")
    return ok


def is_flash_bee(s):
    """True when the firmware answers `wifi`, so that no password goes to another board."""
    end = time.time() + PROBE_S
    while time.time() < end:
        s.reset_input_buffer()
        s.write(b"\nwifi\n")             # the empty line ends whatever half line was there
        if "[CON] ok wifi" in read_for(s, 0.8):
            return True
    return False


def pick_port():
    if len(sys.argv) > 1:
        return sys.argv[1]
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    if not ports:
        sys.exit("No /dev/cu.usbmodem* port. Plug the board in, or pass the port as an argument.")
    if len(ports) > 1:
        sys.exit("More than one board is plugged in. Pass the port as an argument:\n  " + "\n  ".join(ports))
    return ports[0]


def main():
    port = pick_port()
    try:
        s = open_port(port)
        found = is_flash_bee(s)
    except (OSError, termios.error) as e:            # SerialException is an OSError
        sys.exit(f"Cannot use {port}: {e}")
    if not found:
        sys.exit(f"No Flash Bee answers on {port}. Wake its screen, close other serial monitors, and try again.")
    print(f"Port {port}. Enter skips a field. Passwords are not shown.")

    fields = [
        ("WiFi SSID", "wifi ssid", False),
        ("WiFi password", "wifi pass", True),
        ("OTA password", "ota pass", True),
        ("MQTT host (IP or name)", "mqtt host", False),
        ("MQTT user", "mqtt user", False),
        ("MQTT password", "mqtt pass", True),
    ]
    todo = []
    for label, cmd, secret in fields:
        value = getpass.getpass(f"{label}: ") if secret else input(f"{label}: ")
        if value:
            todo.append((cmd, value, secret))
    if not todo:
        print("Nothing to send.")
        return

    for i, (cmd, value, secret) in enumerate(todo):
        print(f"> {cmd} {'********' if secret else value}")
        try:
            ok = send(s, f"{cmd} {value}")
        except (OSError, termios.error) as e:
            print(f"  the port is gone: {e}")
            ok = False
        if not ok:
            left = ", ".join(c for c, _, _ in todo[i:])
            sys.exit(f"Stopped. Not confirmed: {left}. Run the script again for these (Enter skips the others).")
    print("> checking the result")
    for cmd in ("wifi", "ota", "mqtt"):
        send(s, cmd)
    s.close()
    todo.clear()


if __name__ == "__main__":
    main()
