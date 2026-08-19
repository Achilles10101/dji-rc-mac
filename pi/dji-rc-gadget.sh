#!/bin/bash
#
# Bring up the USB gadget the driver writes to.
#
# Builds a composite device with two functions:
#
#   hid.usb0   the gamepad itself, which is the whole point
#   ecm.usb0   usb ethernet, so the pi is reachable over the same cable
#
# ECM rather than RNDIS on purpose: macOS speaks CDC-ECM natively and does
# not speak RNDIS, which is the windows one. Getting this wrong shows up as
# the gamepad working and the network interface simply never appearing.
#
# Run with --remove to tear it down again.
#
# SPDX-License-Identifier: MIT

set -euo pipefail

GADGET=/sys/kernel/config/usb_gadget/dji_rc
DESCRIPTOR_TOOL="${DESCRIPTOR_TOOL:-/usr/local/bin/dji-rc-hid-descriptor}"

#
# A generic vendor/product id, deliberately not DJI's and deliberately not a
# real xbox or playstation one.
#
# SDL keeps a list of known console ids and assumes macOS hands those to
# GameController.framework. A virtual device carrying one of those ids lands
# in the gap between the two and gets read by neither. A generic id keeps SDL
# on its own IOKit HID path, which is the one that works.
#
# 0x1209 is pid.codes, the id range for open hardware projects; 0x0001 is
# their prototype product id.
#
VENDOR_ID=0x1209
PRODUCT_ID=0x0001

#
# Fixed MACs so the mac sees the same network interface every boot rather
# than accumulating a new one each time.
#
DEV_MAC="02:1a:11:00:00:01"
HOST_MAC="02:1a:11:00:00:02"

die() { echo "dji-rc-gadget: $*" >&2; exit 1; }

remove_gadget() {
    [ -d "$GADGET" ] || return 0

    # unbind from the controller first, or nothing below can be removed
    if [ -s "$GADGET/UDC" ]; then
        echo "" > "$GADGET/UDC" || true
    fi

    rm -f "$GADGET"/configs/c.1/hid.usb0 "$GADGET"/configs/c.1/ecm.usb0 || true
    rmdir "$GADGET"/configs/c.1/strings/0x409 2>/dev/null || true
    rmdir "$GADGET"/configs/c.1 2>/dev/null || true
    rmdir "$GADGET"/functions/hid.usb0 2>/dev/null || true
    rmdir "$GADGET"/functions/ecm.usb0 2>/dev/null || true
    rmdir "$GADGET"/strings/0x409 2>/dev/null || true
    rmdir "$GADGET" 2>/dev/null || true
}

[ "$(id -u)" -eq 0 ] || die "must run as root"

if [ "${1:-}" = "--remove" ]; then
    remove_gadget
    echo "gadget removed"
    exit 0
fi

modprobe libcomposite || die "could not load libcomposite"

if [ ! -d /sys/kernel/config/usb_gadget ]; then
    mount -t configfs none /sys/kernel/config 2>/dev/null || true
fi
[ -d /sys/kernel/config/usb_gadget ] || die "configfs is not available"

# a udc only exists if dwc2 loaded in peripheral mode
UDC="$(ls /sys/class/udc 2>/dev/null | head -n1 || true)"
[ -n "$UDC" ] || die "no USB device controller found — check that
  dtoverlay=dwc2,dr_mode=peripheral is in config.txt and
  modules-load=dwc2 is in cmdline.txt, then reboot"

[ -x "$DESCRIPTOR_TOOL" ] || die "missing $DESCRIPTOR_TOOL (run pi/install.sh)"

# start from a clean slate so re-running is safe
remove_gadget

mkdir -p "$GADGET"
cd "$GADGET"

echo "$VENDOR_ID"  > idVendor
echo "$PRODUCT_ID" > idProduct
echo 0x0100        > bcdDevice     # v1.0.0
echo 0x0200        > bcdUSB        # usb 2.0

mkdir -p strings/0x409
echo "dji-rc-joystick" > strings/0x409/serialnumber
echo "DJI"             > strings/0x409/manufacturer
echo "DJI RC RM330"    > strings/0x409/product

# the gamepad
mkdir -p functions/hid.usb0
echo 0  > functions/hid.usb0/protocol      # none, this is not a keyboard
echo 0  > functions/hid.usb0/subclass
echo 14 > functions/hid.usb0/report_length
"$DESCRIPTOR_TOOL" > functions/hid.usb0/report_desc

# usb ethernet for ssh over the same cable
mkdir -p functions/ecm.usb0
echo "$DEV_MAC"  > functions/ecm.usb0/dev_addr
echo "$HOST_MAC" > functions/ecm.usb0/host_addr

mkdir -p configs/c.1/strings/0x409
echo "DJI RC gamepad + ethernet" > configs/c.1/strings/0x409/configuration
echo 250 > configs/c.1/MaxPower

ln -s functions/hid.usb0 configs/c.1/
ln -s functions/ecm.usb0 configs/c.1/

# bind it, which is what actually makes the device appear to the host
echo "$UDC" > UDC

# /dev/hidg0 shows up a moment after the bind
for _ in $(seq 1 50); do
    [ -e /dev/hidg0 ] && break
    sleep 0.1
done
[ -e /dev/hidg0 ] || die "gadget bound but /dev/hidg0 never appeared"

echo "gadget up on $UDC, /dev/hidg0 ready"
