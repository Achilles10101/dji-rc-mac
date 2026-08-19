# dji-rc-mac

<p align="center">
  <img src="dji-rc-rm330.png" alt="DJI RC (RM330)" width="400">
</p>

**Turn your DJI RC RM330 controller into a real USB gamepad, over WiFi, using a Raspberry Pi.**

This is built mainly for **macOS**. macOS won't let an app create a virtual joystick without a **special Apple entitlement** that requires an Apple Developer account *which I do not have* (more on that near the bottom), so this project puts a **Raspberry Pi** in between: the Pi talks to the RC over WiFi and shows up on your Mac as an ordinary wired USB gamepad.

On Windows or Linux?
- **[stiad/dji-rc-linux](https://github.com/stiad/dji-rc-linux)** — standalone Linux driver via uinput
- **[jdenicola/dji-rc-windows](https://github.com/jdenicola/dji-rc-windows)** — Windows implementation

Special thanks to Reddit user **memres** who wrote the original Linux driver code, link to repo above.

## What you'll need

- A DJI RC controller (see supported hardware below)
- A Raspberry Pi Zero 2 W, 4, or 5
- A USB-C cable to connect the Pi to your computer
- A computer to plug it into — macOS is the target here, but since the Pi presents a standard USB gamepad, anything that accepts one will work

## Supported hardware

**Confirmed:**

- DJI RC (RM330)

**Likely compatible, untested:**

- DJI RC 2
- DJI RC Pro (RM510)
- DJI Smart Controller (RM500)
- DJI RC Pro Enterprise

Got one of these models? Try it and open an issue either way — working or not.

## Setup

Flash Raspberry Pi OS to the Pi, then:

```bash
git clone https://github.com/Achilles10101/dji-rc-mac.git dji-rc && cd dji-rc
sudo bash pi/install.sh
sudo reboot
```

Connect the Pi's **USB-C power port** to your computer — that one port handles the gamepad connection, networking, and power together.

Nothing starts automatically — turn the RC on, then start the driver:

```bash
sudo systemctl start dji-rc      # brings up the gadget too
```

The Pi finds the RC on your WiFi network by itself, so there's no IP address to type in anywhere, and within a few seconds your computer should see a controller.

A couple of useful commands:

```bash
sudo systemctl stop dji-rc dji-rc-gadget   # stop it
sudo systemctl enable dji-rc-gadget dji-rc # or: start it on every boot instead

systemctl status dji-rc      # check the service
journalctl -u dji-rc -f      # watch it live
ssh <hostname>.local         # SSH in over the same USB connection
```

If the Pi misbehaves when powered straight from a laptop, give it its own 5V supply and run a normal USB-A to USB-C to the mMac.

## Features

- Finds the RC on your network automatically — no IP address needed
- 4 stick axes, 2 back-wheel axes, 6 buttons, flight mode switch
- Shows up as a plain USB gamepad, not a DJI or Xbox/PlayStation device.
- Reconnects on its own if the WiFi link drops
- ~9 Hz update rate, tuned by keepalive timing — details below

## How it works

The DJI RC runs Android under the hood and exposes an undocumented TCP service on port `40007`. Once connected, it streams DJI DUML packets carrying live stick and button data.

1. The Pi scans the local network for the RC
2. Connects to port `40007` and sends DUML keepalive packets to keep the stream alive
3. Decodes the incoming packets into stick, wheel, and button values
4. Repacks them as USB HID reports through gadget mode, so your computer just sees a normal wired controller

Testing on a real RM330 found the RC tops out around 9 Hz.

| Keepalive interval | Update rate | Disconnects (poor / good link) |
| ------------------- | ----------- | -------------------------------- |
| none                 | 0–2 Hz      | 3 / 3                             |
| 200 ms               | 0.8–5.5 Hz  | 41 / 35                          |
| 20 ms                | 8.6 Hz      | 11 / 149                         |
| 10 ms                | 9.1 Hz      | 2 / 51                           |

The Pi starts at a 10 ms keepalive and only eases off after several seconds of a solid connection.

## Why not just run this on my Mac directly?

Creating a virtual HID device on macOS needs the `com.apple.developer.hid.virtual.device` entitlement, and that requires a custom request with a paid Apple Developer account.
If anyone has a paid account, it would be greatly appreciated if you helped get this signed.

Until that happens, the Pi is the practical workaround: it hands macOS a *real* USB device instead of asking it to fake one. The direct-connection code for macOS and Linux is still in here and works for discovery and decoding — it's just the last step, creating the virtual device, that macOS blocks.

## Contributing

Got a different DJI RC model? Try it and open an issue with the result, whether it works or not.

Bug reports, compatibility reports, and pull requests are all welcome. If this project is useful to you, a star helps other people find it.

## License

MIT — see [LICENSE](LICENSE).
