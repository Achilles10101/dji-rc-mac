#!/bin/bash
#
# Set up a Raspberry Pi to present the RC as a USB gamepad.
#
# Run it from a checkout, as root:
#
#     sudo bash pi/install.sh
#
# Safe to run again — every step checks before it changes anything, so this
# doubles as the upgrade path once the sources have been pulled.
#
# SPDX-License-Identifier: MIT

set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LIBDIR=/usr/local/lib/dji-rc
BINDIR=/usr/local/bin
UNITDIR=/etc/systemd/system

say()  { echo "==> $*"; }
warn() { echo "    warning: $*" >&2; }
die()  { echo "install: $*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "must run as root — try: sudo bash pi/install.sh"
[ "$(uname -s)" = "Linux" ] || die "this installs on the Pi, not on the machine
  that will use the gamepad"
[ -f "$REPO/CMakeLists.txt" ] || die "run this from inside the checkout"

# ── boot configuration ─────────────────────────────────────────────
#
# dwc2 in peripheral mode is what gives the pi a usb device controller.
# Bookworm moved the boot partition, so look in both places.
#
if   [ -f /boot/firmware/config.txt ]; then BOOT=/boot/firmware
elif [ -f /boot/config.txt ];          then BOOT=/boot
else die "cannot find config.txt in /boot/firmware or /boot — is this a Pi?"
fi
say "boot config in $BOOT"

REBOOT_NEEDED=0

if grep -q "^dtoverlay=dwc2" "$BOOT/config.txt"; then
    say "config.txt already has the dwc2 overlay"
else
    say "adding the dwc2 overlay to config.txt"
    printf '\n# usb gadget mode, for dji-rc-joystick\ndtoverlay=dwc2,dr_mode=peripheral\n' \
        >> "$BOOT/config.txt"
    REBOOT_NEEDED=1
fi

# cmdline.txt is a single line, so this appends rather than adding a line
if grep -q "modules-load=dwc2" "$BOOT/cmdline.txt"; then
    say "cmdline.txt already loads dwc2"
else
    say "adding modules-load=dwc2 to cmdline.txt"
    cp "$BOOT/cmdline.txt" "$BOOT/cmdline.txt.dji-rc.bak"
    sed -i '1 s/$/ modules-load=dwc2/' "$BOOT/cmdline.txt"
    REBOOT_NEEDED=1
fi

# ── build ──────────────────────────────────────────────────────────
say "installing build dependencies"
apt-get update -qq
apt-get install -y -qq build-essential cmake >/dev/null

say "building (usbgadget backend, no ncurses)"
cmake -S "$REPO" -B "$REPO/build-pi" \
      -DDJI_RC_BACKEND=usbgadget \
      -DDJI_RC_VISUAL=OFF >/dev/null
cmake --build "$REPO/build-pi" -j"$(nproc)" >/dev/null

# ── install ────────────────────────────────────────────────────────
say "installing to $BINDIR and $LIBDIR"
install -d "$LIBDIR"
install -m 0755 "$REPO/build-pi/dji-rc-joystick"      "$BINDIR/"
install -m 0755 "$REPO/build-pi/dji-rc-hid-descriptor" "$BINDIR/"
install -m 0755 "$REPO/pi/dji-rc-gadget.sh"           "$LIBDIR/"

say "installing services"
install -m 0644 "$REPO/pi/dji-rc-gadget.service" "$UNITDIR/"
install -m 0644 "$REPO/pi/dji-rc.service"        "$UNITDIR/"
systemctl daemon-reload
systemctl enable dji-rc-gadget.service dji-rc.service >/dev/null

# ── usb network ────────────────────────────────────────────────────
#
# Both ends pick a link-local address and find each other by mdns, which
# means nothing has to be configured on the host. Best effort: if this does
# not take, the gamepad still works, only ssh over the cable does not.
#
if command -v nmcli >/dev/null 2>&1; then
    if nmcli -t -f NAME connection show 2>/dev/null | grep -qx "dji-rc-usb0"; then
        say "usb network profile already present"
    else
        say "adding a link-local profile for usb0"
        nmcli connection add type ethernet ifname usb0 con-name dji-rc-usb0 \
              ipv4.method link-local ipv6.method link-local \
              connection.autoconnect yes >/dev/null 2>&1 \
            || warn "could not add the usb0 profile; ssh-over-usb may not come up"
    fi
else
    warn "NetworkManager not found — configure usb0 yourself if you want ssh over the cable"
fi

if ! systemctl is-active --quiet avahi-daemon 2>/dev/null; then
    warn "avahi-daemon is not running, so <hostname>.local will not resolve.
    install it with: apt-get install -y avahi-daemon"
fi

# ── done ───────────────────────────────────────────────────────────
echo
say "installed"
echo
echo "    The Pi must be on the same wifi as the RC. The driver scans every"
echo "    local subnet itself, so there is no address to configure."
echo
echo "    Connect the Pi's USB-C port to the host. That one cable carries the"
echo "    gamepad, the network, and the Pi's power."
echo

if [ "$REBOOT_NEEDED" -eq 1 ]; then
    echo "    Boot settings changed — reboot to load dwc2:"
    echo
    echo "        sudo reboot"
else
    echo "    Nothing needs a reboot. Start it now with:"
    echo
    echo "        sudo systemctl start dji-rc-gadget dji-rc"
fi
echo
echo "    Then check it with:"
echo
echo "        systemctl status dji-rc"
echo "        journalctl -u dji-rc -f"
echo
