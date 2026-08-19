# dji-rc-linux

<p align="center">
  <img src="dji-rc-rm330.png" alt="DJI RC (RM330)" width="400">
</p>

Joystick driver for DJI RC smart controllers. Connects to the controller over WiFi and exposes it as a standard virtual joystick — via uinput on Linux, and via a virtual HID device on macOS.

## Supported Hardware

**Confirmed working:**
- DJI RC (RM330)

**Likely compatible** (same Android/DUML platform — untested):
- DJI RC 2
- DJI RC Pro (RM510)
- DJI Smart Controller (RM500)
- DJI RC Pro Enterprise

If you test with a different model, please open an issue to let us know!

## Supported Platforms

| Platform | Virtual joystick backend | Notes |
|---|---|---|
| Linux | uinput | needs root or uinput permissions |
| Linux on a Pi | USB gadget | presents a real USB gamepad to whatever it is plugged into — [see below](#running-the-joystick-off-a-pi) |
| macOS 10.15+ | IOHIDUserDevice | Apple Silicon and Intel, blocked by a signing entitlement — [see below](#macos-and-the-virtual-joystick) |

macOS gets a real virtual HID device in the kernel, so any application that reads HID joysticks picks it up with no extra setup. No kernel extension and no DriverKit driver is involved. Apple does gate the device creation itself, though, and that is worth reading about before you start.

## Features

- Auto-discovers the RC on your local network (no IP needed)
- 4 stick axes, 2 back wheel axes, 6 buttons, flight mode switch
- Persistent TCP connection with adaptive DUML keepalive pacing
- Works with any game, simulator, or application that supports joysticks
- Shared protocol code, one small backend per platform

## Input Mapping

| Input | Linux (uinput) | macOS (HID) |
|---|---|---|
| Left stick horizontal | ABS_X | X |
| Left stick vertical | ABS_Y | Y |
| Right stick horizontal | ABS_RX | Rx |
| Right stick vertical | ABS_RY | Ry |
| Left back wheel | ABS_Z | Z |
| Right back wheel | ABS_RZ | Rz |
| Flight mode (S/N/C) | ABS_MISC (0/1/2) | Slider (0/1/2) |
| RTH / Flight Pause | Button 0 | Button 1 |
| Record | Button 1 | Button 2 |
| Camera (half-press) | Button 2 | Button 3 |
| Camera (full-press) | Button 3 | Button 4 |
| C1 (left back) | Button 4 | Button 5 |
| C2 (right back) | Button 5 | Button 6 |

HID numbers buttons from 1, so the macOS column is offset by one. Applications that count from zero will show the Linux numbering.

Axes are signed and centred at zero on both platforms, full scale ±32767.

## Dependencies

### Linux

- **libncurses-dev** — for the `--visual` mode

```bash
# Debian/Ubuntu
sudo apt install libncurses-dev

# Fedora/RHEL
sudo dnf install ncurses-devel

# Arch
sudo pacman -S ncurses
```

### macOS

- **Xcode Command Line Tools** — `xcode-select --install`
- **CMake** — `brew install cmake`

ncurses ships with macOS, so there is nothing else to install. IOKit and CoreFoundation come from the system.

## Building

```bash
mkdir build && cd build
cmake ..
cmake --build .
```

The build picks the backend for whichever platform you are on. On macOS it targets your native architecture; to produce a universal binary that also runs on Intel Macs:

```bash
cmake -DDJI_RC_UNIVERSAL=ON ..
cmake --build .
```

Linux has two backends, so there it can be chosen explicitly. `pi/install.sh` does this for you and there is no need to set it by hand:

| Option | Default | What it does |
|---|---|---|
| `DJI_RC_BACKEND` | `auto` | `auto`, `uinput`, `usbgadget`, or `machid`. `auto` is uinput on Linux and IOHIDUserDevice on macOS |
| `DJI_RC_VISUAL` | `ON` | build the ncurses display. `OFF` drops the only dependency past libc, which is what a headless Pi wants |
| `DJI_RC_UNIVERSAL` | `OFF` | macOS only, build a fat arm64 + x86_64 binary |
| `DJI_RC_SIGN_HID` | `OFF` | macOS only, ad-hoc sign with the virtual HID entitlement. Only useful on a machine where AMFI has been disabled, which [does not currently work](#macos-and-the-virtual-joystick) |

## Usage

Make sure the RC is powered on and connected to the same WiFi network as your computer.

```bash
# Auto-detect the RC and create a virtual joystick
sudo ./dji-rc-joystick

# Specify the IP manually
sudo ./dji-rc-joystick 192.168.7.251

# Visual mode — ncurses controller display
sudo ./dji-rc-joystick -V

# Debug mode — print live values
sudo ./dji-rc-joystick -d

# Test mode — print values without creating a joystick
sudo ./dji-rc-joystick -t

# Raw mode — show all channel values (for debugging)
sudo ./dji-rc-joystick -R
```

Root is required to create the virtual joystick device — `/dev/uinput` on Linux, the HID resource on macOS. The test, debug, raw and visual modes do not create a device, so they run fine as a normal user.

On macOS root alone is not enough; see [macOS and the virtual joystick](#macos-and-the-virtual-joystick).

The virtual joystick lives only as long as the process does. Leave it running while you fly, and Ctrl+C when you are done.

### macOS notes

On macOS 15 and later the first run will ask for permission to find devices on your local network. The prompt is attributed to whichever terminal you launched from, so allow it there, otherwise discovery finds nothing and the connection times out.

### Options

```
-p, --port PORT    TCP port [default: 40007]
-d, --debug        Print live axis values
-t, --test         Test mode: print values without creating joystick
-R, --raw          Raw mode: show ALL channel values
-V, --visual       Visual mode: ncurses controller display
-h, --help         Show this help
```

## macOS and the virtual joystick

Everything up to the virtual device works on a stock Mac as a normal user — discovery, the connection, decoding, and the `-t`, `-d`, `-R` and `-V` modes. Publishing the joystick is the part Apple gates, and as of macOS 26 that gate is shut.

`IOHIDUserDeviceCreateWithProperties` requires the [`com.apple.developer.hid.virtual.device`](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.developer.hid.virtual.device) entitlement. It is a *managed capability*: Apple has to grant it to your account before a provisioning profile can carry it. Root is not a substitute, and a binary that self-signs it is killed by AMFI at launch. Confirmed on macOS 26.5.1 (Apple Silicon, SIP enabled) — as root, every property variant and both creation entry points are refused.

`CoreHID`'s `HIDVirtualDevice`, new in macOS 15, is the modern replacement for this API but sits behind the same entitlement, so it changes nothing here.

Check your own machine:

```bash
cmake --build build --target hid-check
sudo ./build/hid-check
```

If every line reads `null`, that is the entitlement gate. There is no supported way around it — an Apple frameworks engineer, [asked directly](https://developer.apple.com/forums/thread/812774) whether apps can create virtual controllers, answered "not really", and noted that the OS game controller support carries *deliberate checks to ignore virtual HID devices*. Worth knowing: that filter lives in `GameController.framework`. Games that enumerate raw HID through IOKit — which is how Liftoff picks up transmitters — are not subject to it, so a device created with the entitlement should still be usable.

Two ways forward.

**Request the entitlement.** Apply through Apple's [system extension request form](https://developer.apple.com/contact/request/system-extension/) with a paid developer account. Once granted, enable the capability on your App ID, then sign with it:

```bash
codesign --force --sign "Developer ID Application: YOUR NAME (TEAMID)" \
    --entitlements macos/dji-rc.entitlements build/dji-rc-joystick
sudo ./build/dji-rc-joystick
```

This is the only route that works on an untouched Mac, and it is what a distributed build would do.

**Turn off AMFI's entitlement check.** This was the remaining hope, and on macOS 26 it is a dead end. Recorded here because the failure is not obvious and the instructions circulating elsewhere still describe it as working.

The theory is sound: with `amfi_get_out_of_my_way=1` an unapproved entitlement should be honoured rather than fatal. Setting a boot argument needs the security policy relaxed first, from Recovery:

```bash
csrutil disable                                     # Recovery, then reboot
sudo nvram boot-args="amfi_get_out_of_my_way=1"     # reboot again
```

Tested on macOS 26.5.1, Apple Silicon M4, with the boot argument confirmed live in `nvram`. It does not work. AMFI keeps validating, and refuses at two separate gates depending on how the binary is signed:

```
adhoc signature      amfid: -424 "The file is adhoc signed but
                             contains restricted entitlements"

self-signed cert     amfid: -413 "No matching profile found"
```

Both end with the kernel logging `code signature validation failed fatally` and killing the process at `exec`, before `main()` runs — so it dies even on `--help`. Ad-hoc signing is rejected for carrying a restricted entitlement at all. Signing with a real certificate clears that gate and lands on the next one: a provisioning profile authorising the entitlement, which only Apple can issue. The two failures are the same wall from either side.

The boot argument does not suppress any of it. That matches what [Lumen hit on Tahoe](https://github.com/trollzem/Lumen/issues/3) — on newer Apple Silicon firmware the AMFI boot arguments appear to be blocked outright, in their case to the point of not being settable.

So there is nothing to trade. Lowering the machine's security posture buys no working device, which makes the decision easier than it looked.

Once the device exists it shows up as a generic HID joystick named **DJI RC RM330**.

### What about foohid, or a driver that already has the entitlement?

Reasonable instinct — borrow permission from something that already has it — but neither branch of it works out.

[**foohid**](https://github.com/unbit/foohid) is a kernel extension, and it was [archived in September 2024](https://github.com/unbit/foohid). Its own README warns it "is currently unsupported and lacks proper thread-safety (leading to security problems)". On Apple Silicon third-party kexts only load under [Reduced Security](https://eclecticlight.co/2024/07/24/how-macos-is-moving-away-from-kernel-extensions/), which is a *larger* concession than the AMFI boot argument, not a smaller one — and it is the mechanism Apple is actively retiring. It predates Apple Silicon entirely. Every axis that matters here is worse.

[**Karabiner-DriverKit-VirtualHIDDevice**](https://github.com/pqrs-org/Karabiner-DriverKit-VirtualHIDDevice) is the shape of the idea that does work: a notarized driver carrying Apple's entitlement, with a mediating daemon so that unentitled clients can drive it, needing only root. But it "implements a virtual keyboard and virtual mouse" — fixed device types, no gamepad and no custom report descriptors. There is nothing in it to hang a joystick on.

No general-purpose entitled virtual HID provider appears to exist for macOS. The nearest confirmation comes from [Lumen](https://github.com/trollzem/Lumen), an actively developed macOS game-streaming host that needs exactly this. It reaches for `IOHIDUserDeviceCreateWithProperties()` with a generic joystick descriptor — the same API and the same shape of descriptor used here, chosen for the same reason, so that SDL and friends pick the device up through their IOKit HID backends. Its documented requirement is the AMFI boot argument plus ad-hoc signing with this entitlement, re-applied after every rebuild, and without that "gamepad support remains unavailable". Independent arrival at the same design and the same wall.

If none of that is palatable, the durable answer is to stop asking macOS to invent the device. See [Running the joystick off a Pi](#running-the-joystick-off-a-pi).

### Help wanted

The macOS backend is written, compiles, and produces a report that has been checked byte for byte against the Linux mapping. It has never successfully created a device, because this machine cannot get past the entitlement.

If you have a paid Apple Developer account, two things would unblock it and both would be very welcome:

- Request `com.apple.developer.hid.virtual.device` through Apple's [system extension request form](https://developer.apple.com/contact/request/system-extension/), choosing **Virtual HID**. If it is granted, `src/joystick_machid.c` should work as written — sign with the profile and report back.
- Or try the DriverKit route. `com.apple.developer.driverkit.family.hid.virtual.device` has a [development variant that is self-service](https://developer.apple.com/documentation/driverkit/requesting-entitlements-for-driverkit-development) on any paid account with no approval needed. That is a larger job — it means a driver extension rather than the current userspace backend — but it is a legitimate path that needs nobody's permission.

Either result is worth knowing, including a negative one. Until then the Pi below is the answer that does not depend on Apple.

## Running the joystick off a Pi

Every macOS option above depends on Apple permitting something it has said it does not support, and [as measured](#macos-and-the-virtual-joystick), it currently does not. The way out is to stop asking macOS to invent a device and hand it a real one.

A Raspberry Pi Zero 2 W, 4 or 5 has a USB device controller, so through the Linux USB gadget subsystem it presents itself as a genuine USB HID gamepad. The Pi does everything the desktop build does — joins the wifi, finds the RC, speaks DUML, decodes — and writes the reports to `/dev/hidg0`. The host enumerates ordinary USB hardware: no entitlement, no boot arguments, no signing, nothing for an update to take away. Liftoff sees it the way it sees any transmitter, and the same Pi works against Windows or a console without changes.

There is no protocol between the Pi and the host, because there does not need to be one — the USB HID interrupt endpoint *is* the link:

| Hop | Cost |
|---|---|
| RC → Pi, DUML over wifi | ~110 ms — [the RC saturates around 9 Hz](#update-rate) |
| Pi → host, USB HID | one poll interval, roughly 1–8 ms |

So the USB hop adds under 8 ms to a 110 ms pipeline. A network relay was considered and rejected: it would add a hop, a wire format and a process on the host, in exchange for nothing.

### Setting it up

On a stock Raspberry Pi OS Lite, with the Pi on the same wifi as the RC:

```bash
git clone <this repo> dji-rc && cd dji-rc
sudo bash pi/install.sh
sudo reboot
```

That installs the build dependencies, builds with the gadget backend, enables `dwc2`, and installs two services. It is safe to re-run, so it doubles as the upgrade path.

Then connect the Pi's **USB-C port** to the host. Gadget mode only works on that port, and the one cable carries the gamepad, the network and the Pi's power.

```bash
systemctl status dji-rc      # should be running
journalctl -u dji-rc -f      # should find the RC and settle around 9 Hz
```

The host should show a `DJI RC RM330` HID device and a USB Ethernet interface. There is no address to configure: the driver scans every local subnet for the RC by itself, and both ends of the USB network pick link-local addresses, so `ssh <hostname>.local` reaches the Pi over the same cable.

### Notes

The gadget advertises a generic vendor and product id (pid.codes `0x1209`), deliberately not DJI's and deliberately not a real Xbox or PlayStation pair. SDL keeps a list of known console ids and assumes macOS hands those to GameController.framework, which does not handle virtual devices — a device carrying one of those ids falls between the two and gets read by neither. A generic id keeps SDL on its IOKit HID path, which is the one that works.

The USB Ethernet function is CDC-ECM rather than RNDIS, because macOS speaks ECM natively and does not speak RNDIS. Getting that backwards looks like the gamepad working while the network interface never appears.

A Pi 4 drawing power from a host USB-C port can brown out under wifi load. If the Pi is unstable, power it from its own supply through the GPIO 5 V pins and let the USB-C cable carry data only.

## Related Projects

- Windows port by [@jdenicola](https://github.com/jdenicola): [dji-rc-windows](https://github.com/jdenicola/dji-rc-windows)

## How It Works

The DJI RC smart controllers run Android internally and expose an undocumented TCP service on port 40007. When a client connects, the controller streams DJI DUML protocol packets containing real-time stick and button values.

This driver:
1. Discovers the RC by scanning the local network for port 40007, then sending a DUML keepalive to every open port and watching for a DUML reply — the RC can sit silent until something asks it a question, so a passive listen is not enough
2. Maintains a persistent TCP connection, sending DUML keepalive commands to sustain data flow — the RC streams only as fast as it is asked to, so the pacing adapts (see [Update rate](#update-rate))
3. Parses DUML packets (cmd_set=0x06, cmd_id=0xAE) to extract signed 16-bit channel values
4. Decodes the byte-interleaved axis encoding into proper stick/wheel positions
5. Hands the result to the platform backend, which publishes it as a virtual joystick

Steps 1 through 4 are identical everywhere; only step 5 differs. On Linux the backend creates a uinput device and writes input events. On macOS it creates a virtual HID device with `IOHIDUserDevice` and pushes a 14 byte input report per update. On a Pi in gadget mode it writes that same 14 byte report to `/dev/hidg0`, and the host sees real USB hardware. The two HID backends share one descriptor and one packing routine, in `src/hid_report.c`.

## Update rate

The RC does not push data on its own schedule; it streams about as fast as it is prodded, which makes the keepalive interval the throttle. Measured against an RM330 over wifi, once on a poor link and once on a good one:

| interval | rate | disconnects (poor / good) |
|---|---|---|
| none | 0.0 / 2.0 Hz | 3 / 3 |
| 200 ms | 0.8 / 5.5 Hz | 41 / 35 |
| 100 ms | 6.2 / 5.1 Hz | 27 / 57 |
| 50 ms | 7.6 / 7.5 Hz | 34 / 52 |
| 20 ms | 8.6 / 4.8 Hz | 11 / 149 |
| 10 ms | 9.1 / 8.2 Hz | 2 / 51 |
| 5 ms | 9.1 / 8.4 Hz | 3 / 37 |

Two things fall out of that, and both are the opposite of what a normal congestion controller assumes.

**The RC saturates around 9 Hz.** Halving the interval from 10 ms to 5 ms doubles the keepalive traffic and returns not one extra packet, so 10 ms is the floor worth having. No amount of prodding gets more than about 9 Hz out of this hardware — that is the RC's ceiling, not the driver's.

**Prodding harder buys stability rather than costing it.** Correlation between keepalive rate and disconnects came out negative, -0.65 on the poor link: at 200 ms the RC hung up 41 times, at 10 ms twice. It is a keep-alive in the literal sense — leave the link idle and the RC drops it.

So the pacing opens at the 10 ms knee and chases the packet rate, never backing off because of errors. Each second it compares the packets received against a fixed figure this hardware is known to manage: short of it, prod harder immediately; at or above it, hold. Ground is only given back after five good seconds in a row, and one bad window takes it straight back.

Two details there are deliberate, and both were bugs first. Judging against a *fixed* target rather than a running best matters, because a decaying "best of recent windows" converges onto whatever rate you are currently getting — a link stuck at half speed then looks like it is already at peak and never gets prodded harder. And the interval survives reconnects: re-deriving it each time means a link that drops often never adapts at all.

At 21 bytes per keepalive even the floor costs under 2 KB/s, so there is nothing worth saving by easing off eagerly — and since 10 ms and 20 ms were worth 8.2 Hz and 4.8 Hz on the same link, an interval that hunts between them is felt as stutter.

Debug mode shows where it landed:

```
LH: +0 LV: +0 ...  M:1  9Hz ka:10ms rc:0 err:0
```

`ka` is the current interval, `rc` counts reconnects, `err` counts genuine errors. The RC closes its side from time to time, which is a reconnect rather than a fault, so the two are counted separately.

On the output side only values that actually changed are published. The sticks move on nearly every packet and the buttons hardly ever, so buttons cost one write on the packet where they change and nothing in between — they never compete with the axis updates. Note that on the wire there is nothing to divide up: a single DUML packet (`0x06`/`0xAE`) carries buttons, mode and all six axes together, so buttons have never cost any bandwidth.

## Source Layout

```
src/dji_protocol.c   DUML framing, CRCs, channel and axis decoding
src/dji_net.c        TCP transport and network auto-discovery
src/joystick.h       backend interface
src/hid_report.c     HID descriptor and report packing, shared by both HID backends
src/joystick_uinput.c     Linux backend, uinput
src/joystick_usbgadget.c  Linux backend, USB gadget on a Pi
src/joystick_machid.c     macOS backend, IOHIDUserDevice
src/visual.c         ncurses controller display
src/visual_stub.c    no-op stand-in for headless builds
src/main.c           CLI and main loop
pi/install.sh        one-command Pi setup
pi/dji-rc-gadget.sh  builds the USB gadget in configfs
macos/hid_check.c    reports whether this Mac allows a virtual HID device
macos/dji-rc.entitlements   the entitlement the macOS backend needs
```

Adding another platform means writing one more file against `joystick.h`; nothing above that line is platform specific.

## Contributing

If you test this with a different DJI RC model, please open an issue with your results — even if it doesn't work. Bug reports and pull requests are welcome.

If you find this useful, a star helps others discover the project.

## License

MIT — see [LICENSE](LICENSE).
