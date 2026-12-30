#!/bin/sh
# Blank the device's settings over USB, so it starts at the first setup screen.
# The firmware stays. Run it as `make erase`.
#
# This writes 0xFF over the NVS partition instead of using esptool's
# erase_region, which needs the flasher stub that doesn't work on this board
# (see scripts/no_stub.py). The offset and size are the nvs row of
# default_16MB.csv, the partition table platformio.ini names.
#
# It clears all of NVS. The factory reset on the device clears only the
# settings, and keeps the extra-usage capture described in src/api.cpp.
NVS_OFFSET=0x9000
NVS_SIZE=20480

PIO="${PIO:-$HOME/.local/bin/pio}"
ESPTOOL="$HOME/.platformio/packages/tool-esptoolpy/esptool.py"
# pio's own Python has the serial library esptool needs.
PYTHON=$("$PIO" system info --json-output | sed -n 's/.*"python_exe": {[^}]*"value": "\([^"]*\)".*/\1/p')
if [ ! -x "$PYTHON" ]; then
  echo "Couldn't find PlatformIO's Python. Nothing was erased."
  exit 1
fi

set -- /dev/cu.usbmodem*
if [ "$#" -ne 1 ] || [ ! -e "$1" ]; then
  echo "Expected one device on USB and found: $*"
  exit 1
fi
PORT=$1

run_esptool() {
  "$PYTHON" "$ESPTOOL" --chip esp32s3 --port "$PORT" --baud 115200 \
    --before default_reset --after hard_reset --no-stub "$@"
}

if [ "$CHECK_ONLY" = 1 ]; then
  run_esptool read_mac > /dev/null && echo "The device answers on $PORT. Nothing was erased."
  exit
fi

echo "This erases the token, PIN, WiFi details, and brightness from the device on $PORT."
echo "The firmware stays. You'll need a token to set it up again."
printf 'Type erase to go ahead: '
read -r answer
if [ "$answer" != erase ]; then
  echo "Nothing was erased."
  exit 1
fi

BLANK=$(mktemp) || exit 1
trap 'rm -f "$BLANK"' EXIT
head -c "$NVS_SIZE" /dev/zero | LC_ALL=C tr '\0' '\377' > "$BLANK"
if run_esptool write_flash "$NVS_OFFSET" "$BLANK"; then
  echo "Erased. The device is restarting into setup."
else
  echo "The erase didn't finish. Check the message above, then run it again."
  exit 1
fi
