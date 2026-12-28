#!/bin/bash
# Sets up the Raspberry Pi side of the printer: the Wi-Fi service for the touch
# screen, the serial port, the name on the network, logs in RAM, OctoPrint, and
# the vibration check with the sensor on the print head.
#
#   sudo ./install.sh              show the changes, ask, then make them
#   sudo ./install.sh --dry-run    only show the changes
#
# Options: --country XX  --hostname NAME  --no-octoprint  --no-vibration  --yes
#          --dry-run
#
# Safe to run again: it only changes what is not right yet.
# For Raspberry Pi OS or OctoPi with NetworkManager (Debian 12 or newer).

set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=${PRINTER_WIFI_TEST_ROOT:-}       # only for tests: a folder instead of /
TARGET=/opt/printer-wifi
SHAPER_TARGET=/opt/printer-shaper
KEY_FILE=/etc/printer-wifi/octoprint.key
BEGIN="# BEGIN printer-wifi"
END="# END printer-wifi"

COUNTRY="" NEW_NAME="" YES=no DRY_RUN=no OCTOPRINT=yes VIBRATION=yes KEY=""
MODE=show           # "show" prints the plan, "do" makes the changes
CHANGES=0
RESTART_OCTOPRINT=no

say()  { printf '%s\n' "$*"; }
warn() { printf 'NOTE: %s\n' "$*"; }
stop() { printf 'STOPPED: %s\n' "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case $1 in
    --country)      COUNTRY=${2:-}; shift 2 || stop "--country needs two letters" ;;
    --hostname)     NEW_NAME=${2:-}; shift 2 || stop "--hostname needs a name" ;;
    --no-octoprint) OCTOPRINT=no; shift ;;
    --no-vibration) VIBRATION=no; shift ;;
    --yes)          YES=yes; shift ;;
    --dry-run)      DRY_RUN=yes; shift ;;
    -h|--help)      sed -n '2,15s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *)              stop "unknown option: $1" ;;
  esac
done

# --- Helpers. Each one does nothing if the state is already right. -----------

change() {      # change TEXT: count and show one change
  CHANGES=$((CHANGES + 1))
  if [ "$MODE" = show ]; then say "  - $1"; else say "  * $1"; fi
}

doing() { [ "$MODE" = do ]; }

put_text() {    # put_text FILE MODE TEXT DESCRIPTION: make a file hold exactly TEXT
  local file=$ROOT$1
  if [ -f "$file" ] && [ "$(cat "$file")" = "$3" ]; then return 0; fi
  change "$4 ($1)"
  if doing; then
    mkdir -p "$(dirname "$file")"
    printf '%s\n' "$3" > "$file.new"
    chmod "$2" "$file.new"
    mv "$file.new" "$file"
  fi
}

put_file() {    # put_file SOURCE FILE MODE: copy one of our files
  put_text "$2" "$3" "$(cat "$1")" "install"
}

backup() {      # keep the first version of a system file
  if [ -f "$ROOT$1" ] && [ ! -f "$ROOT$1.before-printer-wifi" ]; then
    cp -p "$ROOT$1" "$ROOT$1.before-printer-wifi"
  fi
}

put_block() {   # put_block FILE TEXT DESCRIPTION: our own marked part at the end
  local file=$ROOT$1 rest
  rest=$(sed "/^$BEGIN\$/,/^$END\$/d" "$file")
  local wanted="$rest
$BEGIN
$2
$END"
  if [ "$(cat "$file")" = "$wanted" ]; then return 0; fi
  if doing; then backup "$1"; fi
  put_text "$1" 0644 "$wanted" "$3"
}

unit_exists() { systemctl cat "$1" >/dev/null 2>&1; }
unit_state()  { systemctl is-enabled "$1" 2>/dev/null || true; }

mask_unit() {   # mask_unit UNIT DESCRIPTION
  if [ "$(unit_state "$1")" = masked ]; then return 0; fi
  change "$2 ($1)"
  if doing; then
    systemctl stop "$1" >/dev/null 2>&1 || true
    systemctl mask "$1" >/dev/null 2>&1 || stop "could not switch off $1"
  fi
}

# --- Check that this is the right kind of machine. ---------------------------

if [ -z "$ROOT" ] && [ "$(id -u)" -ne 0 ]; then stop "please run it with sudo"; fi

MODEL=$(tr -d '\0' < "$ROOT/proc/device-tree/model" 2>/dev/null || true)
case $MODEL in
  *"Raspberry Pi 3"*) ;;
  *) stop "this is made for a Raspberry Pi 3A+. Found: ${MODEL:-no Raspberry Pi}" ;;
esac

OS_VERSION=$(sed -n 's/^VERSION_ID="\{0,1\}\([0-9]*\).*/\1/p' "$ROOT/etc/os-release")
[ "${OS_VERSION:-0}" -ge 12 ] || stop "Debian 12 (bookworm) or newer is needed"
systemctl is-active --quiet NetworkManager || stop "NetworkManager is not running. Use OctoPi 1.1.0 or newer."
command -v raspi-config >/dev/null || stop "raspi-config is missing"

BOOT=/boot/firmware
[ -f "$ROOT$BOOT/config.txt" ] || BOOT=/boot
[ -f "$ROOT$BOOT/config.txt" ] || stop "config.txt not found"
[ -f "$ROOT$BOOT/cmdline.txt" ] || stop "cmdline.txt not found"

say "Board: $MODEL"

# --- Questions. --------------------------------------------------------------

ask() {         # ask TEXT DEFAULT: sets REPLY
  if [ "$YES" = yes ] || [ "$DRY_RUN" = yes ]; then REPLY=$2; return 0; fi
  read -r -p "$1 [${2:-none}]: " REPLY || REPLY=""
  REPLY=${REPLY:-$2}
}

NOW_COUNTRY=$(raspi-config nonint get_wifi_country 2>/dev/null || true)
if [ -z "$COUNTRY" ]; then
  ask "Country where the printer is used, two letters, for example US or DE" "$NOW_COUNTRY"
  COUNTRY=$REPLY
fi
COUNTRY=$(printf '%s' "$COUNTRY" | tr '[:lower:]' '[:upper:]')
if [ -z "$COUNTRY" ] && [ "$DRY_RUN" = yes ]; then
  warn "the Wi-Fi country is not set yet. You will be asked for it."
else
  [[ $COUNTRY =~ ^[A-Z][A-Z]$ ]] || stop "a Wi-Fi country with two letters is needed, for example US"
  grep -q "^$COUNTRY[[:space:]]" "$ROOT/usr/share/zoneinfo/iso3166.tab" || stop "unknown country: $COUNTRY"
fi

NOW_NAME=$(cat "$ROOT/etc/hostname")
if [ -z "$NEW_NAME" ]; then
  case $NOW_NAME in octopi|raspberrypi) SUGGESTED=ender5 ;; *) SUGGESTED=$NOW_NAME ;; esac
  ask "Name of the printer on the network" "$SUGGESTED"
  NEW_NAME=$REPLY
fi
[[ $NEW_NAME =~ ^[a-z0-9]([a-z0-9-]{0,40}[a-z0-9])?$ ]] ||
  stop "the name may only have small letters, digits and '-'"

if [ "$OCTOPRINT" = yes ] && [ "$YES" = no ] && [ "$DRY_RUN" = no ]; then
  if [ -s "$ROOT$KEY_FILE" ]; then
    say "An OctoPrint API key is already stored. Press Enter to keep it."
  else
    say "OctoPrint API key (README, step 7). Press Enter to do this later."
  fi
  read -r -s -p "Paste the key, it is not shown: " KEY || KEY=""
  say ""
  if [ -n "$KEY" ] && ! [[ $KEY =~ ^[A-Za-z0-9_-]{8,200}$ ]]; then stop "that is not an API key"; fi
fi

# OctoPrint's folder, for the logs in RAM and for the plugin
OCTO_FOLDER="" OCTO_OWNER="" LOG_FOLDER="" LOG_OWNER=""
OCTO_USER=$(systemctl show -p User --value octoprint.service 2>/dev/null || true)
if [ -n "$OCTO_USER" ]; then
  LINE=$(getent passwd "$OCTO_USER" || true)
  if [ -n "$LINE" ]; then
    OCTO_USER=$(printf '%s' "$LINE" | cut -d: -f1)
    OCTO_FOLDER=$(printf '%s' "$LINE" | cut -d: -f6)/.octoprint
    OCTO_OWNER=$(printf '%s' "$LINE" | cut -d: -f3,4)
    LOG_FOLDER=$OCTO_FOLDER/logs
    LOG_OWNER="uid=${OCTO_OWNER%:*},gid=${OCTO_OWNER#*:}"
  fi
fi

# "scp -r pi ...:printer-pi" puts the folder INTO printer-pi if that is already there. Then this file is the old one
if [ -f "$HERE/pi/install.sh" ]; then
  stop "there is a second installer in $HERE/pi. Nothing was changed." \
    "Delete the whole folder $HERE and copy both folders again (README, 'Update')"
fi

# The vibration check needs the folder "shaper" and OctoPrint
if [ "$VIBRATION" = yes ]; then
  SHAPER=$HERE/shaper                               # as the README copies it
  [ -d "$SHAPER" ] || SHAPER=$HERE/../shaper        # as in the project
  [ -f "$SHAPER/listener.py" ] ||
    stop "the folder 'shaper' is missing. Copy it too (README, step 3), or add --no-vibration"
  if [ -z "$OCTO_FOLDER" ] || [ ! -d "$ROOT$OCTO_FOLDER" ]; then
    warn "OctoPrint was not found, so the vibration check is left out."
    VIBRATION=no
  fi
fi

# --- The changes. Runs twice: first to show them, then to make them. ---------

set_packages() {
  local package missing=()
  for package in python3-serial python3-jeepney avahi-daemon; do
    dpkg -s "$package" 2>/dev/null | grep -q '^Status: install ok installed' || missing+=("$package")
  done
  [ ${#missing[@]} -gt 0 ] || return 0
  change "install packages: ${missing[*]}"
  if doing; then
    apt-get update -q || stop "no package list. Is the Pi online?"
    DEBIAN_FRONTEND=noninteractive apt-get install -q -y "${missing[@]}" || stop "packages could not be installed"
  fi
}

set_country() {
  [ -n "$COUNTRY" ] && [ "$NOW_COUNTRY" != "$COUNTRY" ] || return 0
  change "set the Wi-Fi country to $COUNTRY"
  if doing; then raspi-config nonint do_wifi_country "$COUNTRY" || stop "could not set the country"; fi
}

set_name() {
  [ "$NOW_NAME" != "$NEW_NAME" ] || return 0
  change "change the name from $NOW_NAME to $NEW_NAME (http://$NEW_NAME.local)"
  if doing; then raspi-config nonint do_hostname "$NEW_NAME" || stop "could not set the name"; fi
}

set_serial() {
  # The good serial port (ttyAMA0) goes to pins 8 and 10 instead of Bluetooth.
  put_block "$BOOT/config.txt" "[all]
enable_uart=1
dtoverlay=disable-bt" "serial port on pins 8 and 10, Bluetooth off"

  # Linux must not print start-up text to the screen or listen there.
  local old new
  old=$(tr -d '\r\n' < "$ROOT$BOOT/cmdline.txt")
  new=$(printf '%s' "$old" | sed -E 's/(^| +)(console|kgdboc)=(serial0|ttyAMA0|ttyS0)(,[^ ]*)?//g; s/^ +//')
  if [ "$old" != "$new" ]; then
    [ -n "$new" ] || stop "cmdline.txt looks wrong, not touched"
    if doing; then backup "$BOOT/cmdline.txt"; fi
    put_text "$BOOT/cmdline.txt" 0644 "$new" "no Linux console on the serial port"
  fi
  mask_unit serial-getty@ttyAMA0.service "no login on the serial port"
  mask_unit serial-getty@ttyS0.service "no login on the serial port"
  if unit_exists hciuart.service; then
    mask_unit hciuart.service "no Bluetooth on the serial port"
  fi
}

set_wifi_leftovers() {
  # OctoPi copies wifi.nmconnection from the boot partition over the saved
  # network at every start. "Forget" on the screen would then not last.
  local unit=copy-network-manager-config@wlan0.service file=$BOOT/wifi.nmconnection
  local copy=/etc/NetworkManager/system-connections/wifi.nmconnection
  local readable=no
  if [ -f "$ROOT$file" ] && grep -Eq '^[[:space:]]*(ssid|psk)[[:space:]]*=' "$ROOT$file"; then
    readable=yes
  fi
  if [ $readable = yes ] && [ ! -f "$ROOT$copy" ] &&
     unit_exists "$unit" && [ "$(unit_state "$unit")" != masked ]; then
    # Leave the copying on, or the next start could not save this network.
    warn "$file holds a network that is not saved yet. Restart the Pi, then run this again."
  else
    if unit_exists "$unit"; then
      mask_unit "$unit" "stop copying Wi-Fi settings from the boot partition"
    fi
    if [ $readable = yes ]; then
      put_text "$file" 0644 "# Not used any more. Set up Wi-Fi on the printer's touch screen." \
        "remove the readable Wi-Fi password from the boot partition"
    fi
  fi
  if [ -f "$ROOT$BOOT/network-config" ] && grep -q 'wifis:' "$ROOT$BOOT/network-config"; then
    warn "$BOOT/network-config also holds a Wi-Fi network. See the README, 'Saved networks'."
  fi
}

set_logs() {
  put_text /etc/systemd/journald.conf.d/90-printer-wifi.conf 0644 "# Logs in RAM: less wear on the SD card. They are gone after a restart.
[Journal]
Storage=volatile
RuntimeMaxUse=16M" "keep system logs in RAM"
  if [ -n "$LOG_FOLDER" ] && [ -d "$ROOT$LOG_FOLDER" ]; then
    put_block /etc/fstab "tmpfs $LOG_FOLDER tmpfs rw,nosuid,nodev,noexec,size=32m,mode=0755,$LOG_OWNER,nofail 0 0" \
      "keep OctoPrint's logs in RAM"
  fi
}

set_service() {
  local name
  put_file "$HERE/printer_wifi.py" "$TARGET/printer_wifi.py" 0755
  put_file "$HERE/picture.py" "$TARGET/picture.py" 0644
  put_file "$HERE/README.md" "$TARGET/README.md" 0644
  for name in load_settings.py settings.json printer_profile.json \
              scripts/beforePrintStarted scripts/afterPrintPaused \
              scripts/beforePrintResumed scripts/afterPrintCancelled \
              scripts/afterPrintDone; do
    put_file "$HERE/octoprint/$name" "$TARGET/octoprint/$name" 0644
  done
  if [ -n "$KEY" ]; then
    change "store the OctoPrint API key, readable for root only ($KEY_FILE)"
    if doing; then
      mkdir -p "$ROOT$(dirname "$KEY_FILE")"
      chmod 0700 "$ROOT$(dirname "$KEY_FILE")"
      (umask 077; printf '%s\n' "$KEY" > "$ROOT$KEY_FILE")
      chmod 0600 "$ROOT$KEY_FILE"
    fi
  fi
  put_file "$HERE/printer-wifi.service" /etc/systemd/system/printer-wifi.service 0644
  if [ "$(unit_state printer-wifi.service)" != enabled ]; then
    change "start the Wi-Fi service at every start"
    if doing; then
      systemctl daemon-reload
      systemctl enable printer-wifi.service >/dev/null 2>&1 || stop "could not enable the service"
    fi
  fi
}

set_vibration() {
  # The sensor (ADXL345) is on the SPI pins. "0" means on.
  if [ "$(raspi-config nonint get_spi 2>/dev/null || true)" != 0 ]; then
    change "switch SPI on, for the vibration sensor"
    if doing; then raspi-config nonint do_spi 0 || stop "could not switch SPI on"; fi
  fi

  local before=$CHANGES file plugin=$OCTO_FOLDER/plugins/vibration_check
  if [[ " $(id -nG "$OCTO_USER" 2>/dev/null || true) " != *" spi "* ]]; then
    change "let OctoPrint's user ($OCTO_USER) use the sensor (group spi)"
    if doing; then usermod -aG spi "$OCTO_USER" || stop "could not add $OCTO_USER to the group spi"; fi
  fi
  # Recording must not wait for other programs, or samples get lost.
  put_text /etc/systemd/system/octoprint.service.d/90-vibration-check.conf 0644 "# The vibration check may ask to be served first (real-time priority) while it records.
[Service]
LimitRTPRIO=10" "let the vibration check be served first"
  for file in "$SHAPER"/*.py; do
    put_file "$file" "$SHAPER_TARGET/$(basename "$file")" 0644
  done
  for file in "$HERE"/octoprint/plugins/vibration_check/*.py; do
    put_file "$file" "$plugin/$(basename "$file")" 0644
  done
  if [ "$CHANGES" -ne "$before" ]; then
    RESTART_OCTOPRINT=yes
    if doing; then chown -R "$OCTO_OWNER" "$ROOT$OCTO_FOLDER/plugins"; fi
  fi
}

all_changes() {
  CHANGES=0
  set_packages
  set_country
  set_name
  if [ "$VIBRATION" = yes ]; then set_vibration; fi    # first, so our own part stays last in config.txt
  set_serial
  set_wifi_leftovers
  set_logs
  set_service
}

say ""
say "These changes are needed:"
all_changes
if [ "$CHANGES" -eq 0 ]; then say "  none, everything is already set up"; fi
if [ "$DRY_RUN" = yes ]; then say "Dry run: nothing was changed."; exit 0; fi

if [ "$CHANGES" -gt 0 ]; then
  if [ "$YES" = no ]; then
    read -r -p "Make these changes? [y/N] " REPLY || REPLY=""
    case $REPLY in y|Y|yes) ;; *) stop "nothing was changed" ;; esac
  fi
  say ""
  say "Working:"
  MODE=do
  all_changes
  systemctl daemon-reload
fi
unset KEY

# --- OctoPrint and the final check. ------------------------------------------

if [ "$OCTOPRINT" = yes ]; then
  say ""
  if [ -s "$ROOT$KEY_FILE" ]; then
    say "OctoPrint settings:"
    ARGS=(--key-file "$ROOT$KEY_FILE")
    if [ "$YES" = yes ]; then ARGS+=(--yes); fi
    python3 "$ROOT$TARGET/octoprint/load_settings.py" "${ARGS[@]}" ||
      warn "OctoPrint is not finished yet. Follow the hint above and run this script again."
  else
    warn "no OctoPrint API key yet. Without it the screen cannot hold OctoPrint back or turn the Pi off."
  fi
fi

say ""
PORT_NOW=$(readlink -f "$ROOT/dev/serial0" 2>/dev/null || true)
if [[ $PORT_NOW == *ttyAMA0 ]] && ! grep -Eq 'console=(serial0|ttyAMA0)' "$ROOT/proc/cmdline"; then
  systemctl restart printer-wifi.service || warn "the service did not start. See: journalctl -u printer-wifi"
  say "Self-test:"
  python3 "$ROOT$TARGET/printer_wifi.py" --check || warn "see the lines marked BAD above"
  if [ $RESTART_OCTOPRINT = yes ]; then
    say "When nobody prints, restart OctoPrint once. Only then the vibration check works:"
    say "  sudo systemctl restart octoprint"
  fi
  say "Done."
else
  say "Done. Restart the Pi now:  sudo reboot"
  say "Only then connect the wires to the screen. Then run this script once more for the self-test."
fi
