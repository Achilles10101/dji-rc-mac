# dji-rc

<p align="center">
  <img src="dji-rc-rm330.png" alt="DJI RC (RM330)" width="400">
</p>

Turns a DJI RC smart controller into a regular joystick your computer already knows how to use. It connects to the controller over WiFi and exposes the sticks/buttons as a virtual joystick — uinput on Linux, a virtual HID device on macOS, or a real USB gamepad if you run it on a Raspberry Pi.

## Supported hardware

**Confirmed:**
- DJI RC (RM330)

**Probably works** (same platform, untested):
- DJI RC 2
- DJI RC Pro (RM510)
- DJI Smart Controller (RM500)
- DJI RC Pro Enterprise

Tried it on something else? Open an issue and let us know either way.

## Platforms

| Platform | Backend | Notes |
|---|---|---|
| Linux | uinput | needs root, or uinput permissions |
| Linux on a Raspberry Pi | USB gadget | shows up as a real USB gamepad — [details](#raspberry-pi) |
| macOS 10.15+ | IOHIDUserDevice | currently blocked by Apple — [details](#macos) |

## Features

- Finds the RC on your network automatically, no IP needed
- 4 stick axes, 2 back-wheel axes, 6 buttons, flight mode switch
- Reconnects on its own, adapts its polling rate to the link quality
- Works with anything that reads a standard joystick/gamepad

## Getting binaries

Prebuilt binaries for macOS and Linux are attached to each [release](../../releases) — grab the tarball for your platform, unzip, and run. If you're setting this up on a Raspberry Pi, use `pi/install.sh` from the same release instead (see [Raspberry Pi](#raspberry-pi)).

Building from source works the same everywhere:

```bash
mkdir build && cd build
cmake ..
cmake --build .
```

macOS builds for your native arch by default. For a binary that also runs on Intel:

```bash
cmake -DDJI_RC_UNIVERSAL=ON ..
```

Other build flags, mostly relevant on Linux:

| Flag | Default | What it does |
|---|---|---|
| `DJI_RC_BACKEND` | `auto` | force `uinput`, `usbgadget`, or `machid` instead of guessing |
| `DJI_RC_VISUAL` | `ON` | build the ncurses display; turn off to drop the ncurses dependency |
| `DJI_RC_UNIVERSAL` | `OFF` | macOS: build arm64 + x86_64 |

### Dependencies

**Linux:** just `libncurses-dev` (only used for `--visual`).

```bash
sudo apt install libncurses-dev      # Debian/Ubuntu
sudo dnf install ncurses-devel       # Fedora/RHEL
sudo pacman -S ncurses               # Arch
```

**macOS:** Xcode Command Line Tools (`xcode-select --install`) and CMake (`brew install cmake`). Everything else ships with the OS.

## Usage

RC needs to be on and on the same WiFi as your computer.

```bash
sudo ./dji-rc-joystick          # auto-detect the RC
sudo ./dji-rc-joystick 1.2.3.4  # or give it the IP

./dji-rc-joystick -t   # test mode, no device created, no root needed
./dji-rc-joystick -d   # debug: print live axis values
./dji-rc-joystick -V   # visual: ncurses controller display
./dji-rc-joystick -R   # raw: dump every channel
```

Root is needed to create the actual device (`/dev/uinput`, or the HID resource on macOS). `-t`/`-d`/`-R`/`-V` don't create a device so they run as a normal user. The joystick disappears when you Ctrl+C — it only exists while the process is running.

On macOS 15+, the first run asks for local network permission. Say yes, or discovery finds nothing.

```
-p, --port PORT    TCP port [default: 40007]
-d, --debug        print live axis values
-t, --test         test mode, no joystick created
-R, --raw          dump every channel
-V, --visual       ncurses controller display
-h, --help         show help
```

## macOS

The short version: **it doesn't currently work**, and it's not a bug in this driver — it's Apple.

Creating a virtual HID device needs the `com.apple.developer.hid.virtual.device` entitlement, which Apple has to grant to your developer account by hand. There's no way around it as an ordinary user, not even as root. Everything up to that point works fine (discovery, decoding, `-t`/`-d`/`-R`/`-V` modes), it's just the last step — actually publishing the joystick — that's gated.

<details>
<summary>What was tried, if you're curious (or stuck on the same wall)</summary>

- **Root, unsigned:** `IOServiceOpen` refuses with `kIOReturnBadArgument` no matter what.
- **Ad-hoc signed with the entitlement:** killed by AMFI at launch — `"adhoc signed but contains restricted entitlements"`.
- **Self-signed cert + entitlement:** gets past that check, dies at the next one — `"No matching profile found"`. That's the provisioning profile only Apple can issue.
- **`amfi_get_out_of_my_way=1` boot arg:** doesn't help on recent macOS/Apple Silicon. Set and confirmed live in `nvram`, made no difference. [Lumen hit the same thing](https://github.com/trollzem/Lumen/issues/3).
- **foohid:** a kext, archived, explicitly says it's not thread-safe, and on Apple Silicon needs an even bigger security downgrade (Reduced Security) than the AMFI route. Worse in every way.
- **Karabiner-DriverKit-VirtualHIDDevice:** right idea (entitled driver + daemon so clients don't need the entitlement themselves) but it only does keyboard/mouse, no gamepad support.

You can check your own machine with `cmake --build build --target hid-check && sudo ./build/hid-check`. If everything comes back `null`, that's the entitlement gate.

**If you have a paid Apple Developer account**, two things would actually unblock this and reports either way are welcome:
- Request the `com.apple.developer.hid.virtual.device` entitlement via [Apple's system extension form](https://developer.apple.com/contact/request/system-extension/) ("Virtual HID"). If granted, `src/joystick_machid.c` should just work.
- Or look into `com.apple.developer.driverkit.family.hid.virtual.device` — it has a [development variant with no approval needed](https://developer.apple.com/documentation/driverkit/requesting-entitlements-for-driverkit-development), just a bigger lift (a DriverKit extension instead of the current backend).

</details>

Until then, use a Raspberry Pi (below) — it sidesteps the whole problem.

## Raspberry Pi

A Pi Zero 2 W, 4, or 5 can run this driver *and* present itself to your Mac (or anything else) as a real USB gamepad, over USB gadget mode. No entitlement, no signing, nothing Apple can revoke — the host just sees a USB device because it is one.

```bash
git clone <this repo> dji-rc && cd dji-rc
sudo bash pi/install.sh
sudo reboot
```

Plug the Pi's **USB-C port** into your computer (that's the only port gadget mode works on — it carries the gamepad, a network connection, and power, all on one cable). Then:

```bash
systemctl status dji-rc
journalctl -u dji-rc -f
```

No IP to configure — the Pi joins your WiFi, finds the RC by itself, and you can `ssh <hostname>.local` to it over the same USB cable.

A couple of things worth knowing: the gamepad uses a generic USB vendor/product ID on purpose (a real Xbox/PlayStation ID would get treated specially and ignored), and if the Pi is flaky when bus-powered from a laptop, give it its own 5V supply and use the cable for data only.

## How it works

The RC runs Android and exposes an undocumented TCP service on port 40007. Connect to it and it streams DJI's DUML protocol with live stick/button data.

1. Scan the local network for that port, then poke anything open with a DUML keepalive and see what answers (the RC stays quiet until asked)
2. Hold a persistent connection and keep sending keepalives — the RC only streams as fast as you ask it to
3. Parse the DUML packets (`cmd_set=0x06`, `cmd_id=0xAE`) for the raw channel values
4. Decode those into actual stick/wheel positions
5. Hand it to whichever backend is compiled in, which publishes it as a joystick

Steps 1–4 are the same on every platform. Only step 5 differs, and the two HID-based backends (macOS + Pi) share one report descriptor (`src/hid_report.c`) so they can't drift apart.

## Update rate

The RC doesn't push data on a timer — it streams roughly as fast as you keep asking. So the keepalive interval is what controls the frame rate, and it's adaptive rather than fixed.

| interval | rate | disconnects (poor / good link) |
|---|---|---|
| none | 0–2 Hz | 3 / 3 |
| 200 ms | 0.8–5.5 Hz | 41 / 35 |
| 20 ms | 8.6 Hz | 11 / 149 |
| 10 ms | 9.1 Hz | 2 / 51 |

Two takeaways from measuring this against a real RM330: the RC tops out around 9 Hz no matter how hard you push, and — counterintuitively — asking more often makes the connection *more* stable, not less (idle links are what the RC actually drops). So the driver starts at the 10ms floor and backs off only after several seconds of a consistently good link, snapping straight back on the first bad one.

Debug mode shows what it landed on:

```
LH: +0 LV: +0 ...  M:1  9Hz ka:10ms rc:0 err:0
```

`ka` = current keepalive interval, `rc` = reconnect count, `err` = actual errors (these are counted separately — the RC dropping the connection now and then is normal). Only changed values get sent out, so buttons (which rarely change) cost nothing extra — they ride along in the same packet as the axes.

## Source layout

```
src/dji_protocol.c        DUML framing, CRCs, decoding
src/dji_net.c              TCP transport, discovery, keepalive pacing
src/joystick.h              backend interface
src/hid_report.c           shared HID descriptor/packing (macOS + Pi)
src/joystick_uinput.c      Linux backend
src/joystick_usbgadget.c   Raspberry Pi backend
src/joystick_machid.c      macOS backend
src/visual.c / visual_stub.c   ncurses display (and its headless stand-in)
src/main.c                  CLI, main loop
pi/install.sh               one-command Pi setup
macos/hid_check.c           checks whether your Mac allows a virtual HID device
```

New platform = one new file against `joystick.h`.

## Related projects

- Windows port by [@jdenicola](https://github.com/jdenicola): [dji-rc-windows](https://github.com/jdenicola/dji-rc-windows)

## Contributing

Tested on another RC model? Found a bug? Open an issue or PR. If this was useful, a star helps other people find it.

## License

MIT — see [LICENSE](LICENSE).
