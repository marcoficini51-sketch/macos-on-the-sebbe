#!/bin/sh
# Builds the static PID 1 and the ramdisk (newc cpio, gzip). Run in WSL.
set -e
cd "$(dirname "$0")"
aarch64-linux-gnu-gcc -static -Os -Wall -o init init.c
aarch64-linux-gnu-strip init
rm -rf root && mkdir -p root/proc root/sys root/dev root/tmp root/data
cp init root/init
(cd root && find . | cpio -o -H newc --owner 0:0 2>/dev/null) | gzip -9 > ramdisk.cpio.gz
ls -la init ramdisk.cpio.gz
