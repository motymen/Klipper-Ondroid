#!/system/bin/sh
# Mount the Debian chroot (run as root in the GLOBAL mount namespace:
#   su --mount-master -c sh /data/local/debian-mount.sh )
D=/data/local/debian
ism() { grep -q " $1 " /proc/mounts; }
# self-bind so suid/dev work inside the chroot (/data is nosuid,nodev)
if ! ism $D; then mount --bind $D $D && mount -o remount,bind,suid,dev,exec $D; fi
ism $D/dev     || mount --bind /dev $D/dev
ism $D/dev/pts || mount --bind /dev/pts $D/dev/pts
ism $D/proc    || mount -t proc proc $D/proc
ism $D/sys     || mount -t sysfs sysfs $D/sys
mkdir -p $D/dev/shm
ism $D/dev/shm || mount -t tmpfs -o size=64M,mode=1777 tmpfs $D/dev/shm
mkdir -p $D/sdcard
ism $D/sdcard  || mount --bind /data/media/0 $D/sdcard
# DNS
rm -f $D/etc/resolv.conf
printf 'nameserver 8.8.8.8\nnameserver 1.1.1.1\n' > $D/etc/resolv.conf
grep -q localhost $D/etc/hosts 2>/dev/null || printf '127.0.0.1 localhost\n::1 localhost\n' > $D/etc/hosts
echo mounted
