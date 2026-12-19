#!/bin/bash
# Install the S10 Klipper chroot stack. Run as root INSIDE the Debian chroot:
#   sudo bash install.sh
# Idempotent: files are overwritten with the repo copies, libuvc is rebuilt
# only when the patched library is missing.
set -euo pipefail
cd "$(dirname "$0")"
[ "$(id -u)" = 0 ] || { echo "run as root"; exit 1; }

echo "== scripts -> /usr/local/bin"
install -m 755 bin/* /usr/local/bin/

echo "== nginx"
install -m 644 nginx/mainsail /etc/nginx/sites-available/mainsail
ln -sfn /etc/nginx/sites-available/mainsail /etc/nginx/sites-enabled/mainsail
nginx -t

echo "== camera (libuvc v0.0.9 + patch, mjpegd)"
if [ ! -e /usr/local/lib/libuvc.so.0.0.9 ]; then
  apt-get install -y --no-install-recommends git cmake build-essential \
    libusb-1.0-0-dev libjpeg-dev pkg-config
  T=$(mktemp -d)
  git clone -q --depth 1 --branch v0.0.9 https://github.com/libuvc/libuvc "$T/libuvc"
  patch -d "$T/libuvc" -p1 < camera/libuvc-stream.patch
  cmake -S "$T/libuvc" -B "$T/libuvc/build" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr/local >/dev/null
  cmake --build "$T/libuvc/build" -j4 >/dev/null
  cmake --install "$T/libuvc/build" >/dev/null
  ldconfig
  rm -rf "$T"
fi
apt-get install -y --no-install-recommends patchelf >/dev/null
gcc -O2 -o /tmp/mjpegd.build camera/mjpegd.c -I/usr/local/include \
  -L/usr/local/lib -luvc -lusb-1.0 -lpthread
patchelf --set-rpath /usr/local/lib /tmp/mjpegd.build
install -m 755 /tmp/mjpegd.build /usr/local/bin/mjpegd
rm -f /tmp/mjpegd.build

cat <<'MSG'
== done (inside chroot)
Still to do once:
  * Android side (Magisk), as root:
      cp magisk/klipper.sh /data/adb/service.d/ && chmod 755 /data/adb/service.d/klipper.sh
      cp magisk/debian-mount.sh /data/local/ && chmod 755 /data/local/debian-mount.sh
  * OctoPrint application key for octoprint-autoconnect:
      create one in OctoPrint (Settings > Application Keys) and save it to
      /home/pi/.octoprint/autoconnect.key (owner pi, chmod 600)
  * reboot, or run: klipper-start
MSG
