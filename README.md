# dji-rc

<p align="center">
  <img src="dji-rc-rm330.png" alt="DJI RC (RM330)" width="400">
</p>

Use a DJI RC smart controller as a regular joystick on your computer.

The controller connects over WiFi, and this project reads its sticks, wheels, buttons, and flight mode switch and exposes them as a standard joystick. Linux uses `uinput`, macOS uses a virtual HID device, and a Raspberry Pi can present the controller as a real USB gamepad.

## Supported hardware

**Confirmed:**

* DJI RC (RM330)

**Likely compatible, but not tested:**

* DJI RC 2
* DJI RC Pro (RM510)
* DJI Smart Controller (RM500)
* DJI RC Pro Enterprise

If you have another controller, give it a try and open an issue with the results.

## Platforms

| Platform                | Backend         | Notes                                                |
| ----------------------- | --------------- | ---------------------------------------------------- |
| Linux                   | uinput          | Requires root or appropriate uinput permissions      |
| Linux on a Raspberry Pi | USB gadget      | Appears as a real USB gamepad                        |
| macOS 10.15+            | IOHIDUserDevice | Currently blocked by Apple's virtual HID entitlement |

## Features

* Automatically finds the RC on your local network
* No need to enter the controller's IP address
* 4 stick axes
* 2 back-wheel axes
* 6 buttons
* Flight mode switch
* Automatically reconnects if the connection drops
* Adjusts the polling rate based on the connection
* Works with games, simulators, and other software that accepts standard joysticks

## Getting binaries

Prebuilt macOS and Linux binaries are included with each release. Download the archive for your platform, extract it, and run the program.

For Raspberry Pi, use `pi/install.sh` from the release instead. See [Raspberry Pi](#raspberry-pi) for more information.

### Building from source

The build process is the same on all platforms:

```bash
mkdir build && cd build
cmake ..
cmake --build .
```

On macOS, the build targets your current architecture by default. To build a universal binary for both Apple Silicon and Intel Macs:

```bash
cmake -DDJI_RC_UNIVERSAL=ON ..
```

### Build options

| Flag               | Default | Description                                        |
| ------------------ | ------- | -------------------------------------------------- |
| `DJI_RC_BACKEND`   | `auto`  | Select `uinput`, `usbgadget`, or `machid` manually |
| `DJI_RC_VISUAL`    | `ON`    | Builds the ncurses controller display              |
| `DJI_RC_UNIVERSAL` | `OFF`   | Builds both arm64 and x86_64 on macOS              |

### Dependencies

**Linux:** `libncurses-dev` is only required for the `--visual` mode.

```bash
sudo apt install libncurses-dev      # Debian/Ubuntu
sudo dnf install ncurses-devel       # Fedora/RHEL
sudo pacman -S ncurses               # Arch
```

**macOS:** install the Xcode Command Line Tools and CMake:

```bash
xcode-select --install
brew install cmake
```

Everything else needed by the macOS backend is included with macOS.

## Usage

Turn on the RC and connect it to the same WiFi network as your computer.

To automatically find the controller:

```bash
sudo ./dji-rc-joystick
```

Or specify its IP address directly:

```bash
sudo ./dji-rc-joystick 1.2.3.4
```

There are also a few modes that are useful for testing:

```bash
./dji-rc-joystick -t   # test mode, no joystick is created
./dji-rc-joystick -d   # print live axis values
./dji-rc-joystick -V   # show the controller in ncurses
./dji-rc-joystick -R   # print all raw channels
```

Creating the actual joystick requires root access because the program needs to create `/dev/uinput` on Linux or the virtual HID device on macOS.

The test, debug, raw, and visual modes don't create a joystick, so they can be run without root.

The virtual joystick only exists while the program is running. Pressing `Ctrl+C` removes it.

On macOS 15 and newer, macOS will ask for local network access the first time the program runs. Allow it or automatic discovery will not work.

### Command-line options

```text
-p, --port PORT    TCP port [default: 40007]
-d, --debug        print live axis values
-t, --test         test mode, no joystick created
-R, --raw          dump every channel
-V, --visual       ncurses controller display
-h, --help         show help
```

## macOS

The network and protocol parts of the project work on macOS, but creating the virtual joystick currently does not.

macOS requires the `com.apple.developer.hid.virtual.device` entitlement to create a virtual HID device through `IOHIDUserDevice`. Apple controls access to this entitlement, so having root access or signing the application yourself is not enough.

This means the controller can still be discovered and its data can be decoded on macOS. The `-t`, `-d`, `-R`, and `-V` modes work as expected. The problem occurs when the program tries to actually create the virtual joystick.

There are two realistic ways this could eventually be resolved:

* A paid Apple Developer account could request the `com.apple.developer.hid.virtual.device` entitlement. If Apple grants it, the existing macOS backend should be usable.
* A DriverKit-based implementation could use `com.apple.developer.driverkit.family.hid.virtual.device`. Apple provides a development variant of this entitlement, although moving the backend to DriverKit would require a substantially different implementation.

Until then, the Raspberry Pi backend is the easiest way to use the RC with a Mac. The Pi creates a real USB gamepad, so macOS sees an ordinary USB controller instead of a virtual HID device.

## Raspberry Pi

A Raspberry Pi Zero 2 W, 4, or 5 can run the driver and present the RC to another computer as a real USB gamepad.

This avoids the macOS virtual HID restrictions entirely. The Pi handles the WiFi connection to the RC and exposes a normal USB controller to the computer.

Install it with:

```bash
git clone <this repo> dji-rc && cd dji-rc
sudo bash pi/install.sh
sudo reboot
```

Connect the Pi's **USB-C port** to your computer. That port is used for USB gadget mode and carries the gamepad connection, networking, and power.

After rebooting, you can check the service with:

```bash
systemctl status dji-rc
journalctl -u dji-rc -f
```

The Pi joins your WiFi network and finds the RC automatically, so there is no IP address to configure. You can also SSH into it over the USB connection using:

```bash
ssh <hostname>.local
```

The USB gamepad uses a generic vendor/product ID intentionally. Using the ID of a real Xbox or PlayStation controller can cause the host operating system to treat the device differently.

If the Pi becomes unreliable when powered directly from a laptop, use a separate 5V power supply and keep the USB connection to the computer for data.

## How it works

The DJI RC runs Android and exposes an undocumented TCP service on port `40007`. Once connected, it sends DJI DUML packets containing the controller's stick and button data.

The driver does the following:

1. Scans the local network for the RC.
2. Connects to port `40007`.
3. Sends DUML keepalive packets to keep the data stream active.
4. Reads the incoming DUML packets.
5. Extracts and decodes the raw stick, wheel, and button values.
6. Sends those values to the platform-specific joystick backend.

The first five steps are the same regardless of platform. Only the final step changes.

Linux uses `uinput`, the Raspberry Pi uses USB gadget mode, and macOS uses `IOHIDUserDevice`.

The macOS and Raspberry Pi backends also share the same HID report descriptor in `src/hid_report.c`, so the two USB/HID implementations use the same controller layout.

## Update rate

The RC does not continuously send controller data on its own. The driver controls the data rate by sending keepalive packets.

Testing with a real RM330 showed that the controller tops out at roughly 9 Hz. Interestingly, sending keepalives more frequently also made the connection more reliable. Connections that were left idle were more likely to drop.

| Keepalive interval | Update rate | Disconnects (poor / good link) |
| ------------------ | ----------- | ------------------------------ |
| none               | 0–2 Hz      | 3 / 3                          |
| 200 ms             | 0.8–5.5 Hz  | 41 / 35                        |
| 20 ms              | 8.6 Hz      | 11 / 149                       |
| 10 ms              | 9.1 Hz      | 2 / 51                         |

The driver therefore starts with a 10 ms keepalive interval and only backs off after several seconds of a consistently good connection. If the connection becomes unreliable, it immediately returns to the faster interval.

Debug mode shows the current values:

```text
LH: +0 LV: +0 ...  M:1  9Hz ka:10ms rc:0 err:0
```

`ka` is the current keepalive interval, `rc` is the reconnect count, and `err` is the number of actual communication errors.

A reconnect by itself is not necessarily an error. The RC can occasionally drop the connection and reconnect normally.

Only changed controller values are sent to the joystick backend, so buttons that aren't being pressed don't create unnecessary updates.

## Source layout

```text
src/dji_protocol.c          DUML framing, CRCs, and decoding
src/dji_net.c               TCP connection, discovery, and keepalive timing
src/joystick.h              Common joystick backend interface
src/hid_report.c            Shared HID descriptor and report packing
src/joystick_uinput.c       Linux backend
src/joystick_usbgadget.c    Raspberry Pi backend
src/joystick_machid.c       macOS backend
src/visual.c / visual_stub.c ncurses display and headless fallback
src/main.c                  CLI and main loop
pi/install.sh               Raspberry Pi setup
macos/hid_check.c           Checks virtual HID support on macOS
```

Adding another platform should only require implementing another backend against `joystick.h`.

## Related projects

* **stiad/dji-rc-linux** — Linux-only implementation of the DJI RC WiFi/DUML joystick driver using `uinput`.
* **dji-rc-windows** by @jdenicola — Windows implementation of the DJI RC controller bridge.

The Linux project is particularly useful if you only need the controller on Linux and want a smaller, Linux-specific implementation.

## Contributing

If you have another DJI RC model, try it and open an issue with the result, whether it works or not.

Bug reports, compatibility reports, and pull requests are welcome.

If the project is useful to you, a star helps other people find it.

## License

MIT — see [LICENSE](LICENSE).
