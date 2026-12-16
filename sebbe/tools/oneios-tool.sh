#!/bin/sh
# Runs the Android-built oneios-tool on the PC (WSL x86) through qemu-aarch64 + bionic from the tablet's own
# system_a.img (runtime APEX: linker64, libc, libm, libdl). Set W to the work dir holding bionic/ and rt/.
W=${W:-/mnt/l/S23U/sebbe-macos-work}
exec qemu-aarch64 -L "$W/bionic" -E LD_LIBRARY_PATH=/system/lib64 "$W/rt/bin/oneios-tool" "$@"
