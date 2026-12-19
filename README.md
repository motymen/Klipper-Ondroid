# Klipper-Ondroid

Running Klipper on an old rooted Android phone is a great way to give spare
hardware a second life, but keeping USB serial permissions, MCU reconnects,
OctoPrint, and a USB webcam working reliably inside a Debian chroot takes a
lot of glue. **Klipper-Ondroid** is the collection of boot scripts, background
watchers, and a lightweight USB webcam streamer I put together to run Klipper
on my rooted Galaxy S10 with as little hassle as possible.

There is no systemd in the chroot, so small watcher scripts keep Klipper,
Moonraker, Mainsail, OctoPrint, and the webcam running under Magisk.

The printer configuration that runs on this host (Orca 4.1, Marlin-style LCD
menu) is in [Klipper-Marlinized-LCD](https://github.com/motymen/Klipper-Marlinized-LCD).

## Layout

| Path | Purpose |
|---|---|
| `magisk/klipper.sh` | Magisk boot script (`/data/adb/service.d/`). Waits for boot, takes a wake lock, mounts the chroot, runs `klipper-start`. |
| `magisk/debian-mount.sh` | Bind-mounts `/dev`, `/proc`, `/sys`, `/dev/shm` and `/sdcard` into `/data/local/debian`, sets DNS. |
| `bin/klipper-start` | Starts whatever is missing: klippy, Moonraker, nginx, sshd, OctoPrint and the watchers. |
| `bin/klipper-stop`, `bin/klipper-restart` | Stop / restart klippy, Moonraker and nginx. |
| `bin/android` | Runs a command as root in Android's own namespaces. |
| `bin/acm-perm-watch` | Keeps `/dev/ttyACM*` usable and `/dev/printer` pointed at the newest one. |
| `bin/printer-watch` | Restarts Klipper after a lost MCU link; restarts missing services if Moonraker stops answering; shows `M117 MCU reconnected` on the LCD. |
| `bin/octoprint-start`, `bin/octoprint-restart`, `bin/octoprint-restart-worker`, `bin/octoprint-watch` | Start, restart and keep OctoPrint running. |
| `bin/octoprint-autoconnect` | Reconnects OctoPrint to Klipper after a serial drop. Uses the application key in `/home/pi/.octoprint/autoconnect.key`. |
| `bin/printer-services-restart` | OctoPrint system action: restart everything. |
| `bin/mjpeg-watch` | Keeps `mjpegd` running and checks its `/status`. |
| `camera/mjpegd.c` | Userspace UVC webcam server (the kernel has no UVC driver). Serves MJPEG on `127.0.0.1:8080`. |
| `camera/libuvc-stream.patch` | libuvc v0.0.9 fix: fall back to the largest altsetting, plus probe logging. |
| `nginx/mainsail` | Mainsail site; `/camera/` is proxied to mjpegd. |
| `install.sh` | Installs everything above inside the chroot. |

## Setup

Assumes Magisk, a Debian chroot at `/data/local/debian`, and Klipper,
Moonraker, Mainsail, OctoPrint and nginx already installed in the chroot
(Moonraker data in `/home/pi/printer_data`).

```sh
sudo bash install.sh
```

Then do the Android-side copies and create the OctoPrint application key, as
printed at the end of the install, and reboot.

## Secrets

No keys are stored in this repo. `octoprint-autoconnect` reads its key from
`/home/pi/.octoprint/autoconnect.key`.
