#!/system/bin/sh
# Magisk boot script: /data/adb/service.d/klipper.sh
LOG=/data/local/tmp/klipper-boot.log
until [ "$(getprop sys.boot_completed)" = "1" ]; do sleep 5; done
sleep 15
echo "$(date) boot start" > $LOG
# keep the CPU awake so Klipper timing is not broken by deep sleep
echo klipper > /sys/power/wake_lock 2>>$LOG
sh /data/local/debian-mount.sh >> $LOG 2>&1
chroot /data/local/debian /usr/bin/env -i HOME=/root LANG=C.UTF-8 \
  PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
  /usr/local/bin/klipper-start >> $LOG 2>&1
echo "$(date) boot done" >> $LOG
