# macOS on the sebbe

Fork of [OneiOS](https://github.com/akshaynexus/OneiOS) (upstream README: `README.oneios.md`).
Goal: run a macOS userland on the SEBBE S23 tablet (MediaTek MT8788) on top of its Linux kernel alone, with no Android userspace,
the same way OneiOS hosts iOS through `xnuhost`.

## Feasibility verdict

**Possible as a research prototype: macOS booting to WindowServer/loginwindow in 2D at low fps. Not possible as a usable desktop.**

| Item | SEBBE S23 (MT8788 = MT6771) | Impact |
|---|---|---|
| CPU | 4x A53 + 4x A73, **ARMv8.0** (no PAC/LSE/RCpc) | `ikernel` needs ARMv8.3+: **unusable**. Use the `xnuhost` engine + `oneios-tool a64`/`non-pac-emu` lowering (same path the Mi A3, A53/A73 class, used to boot iOS 27). |
| RAM | 4 GB | macOS wants 4 GB or more for the guest alone. Realistic budget is about 2.5 GB for the guest (`ram=2560M`) with a minimal host: tight, but no Android frees about 1 GB. |
| Kernel | vendor 4.19.191, no sources; DEVTMPFS/FHANDLE/SYSVIPC/USER_NS missing | Minimal init must mount `/dev` by hand (mknod) and avoid namespaces (`--mode takeover` without nsenter). The KVM-free xnuhost is enough. |
| GPU | Mali-G72 MP3, vendor kbase driver | OneiOS 3D is KGSL+Turnip only; no Panfrost on a 4.19 vendor kernel. **2D only** (CPU composition into fbdev/DRM dumb buffer). |
| Display | 1200x2000 DSI, framebuffer 0x7db50000 | `/dev/graphics/fb0` or mediatek-drm dumb buffer. |
| Touch/keys | Jadard JD9366T i2c, gpio-keys | Vendor kernel driver, generic evdev: the OneiOS evdev path already handles this. |

Biggest risks: (1) macOS system binaries and the dyld cache are **arm64e-only**; the lowering is tested on iOS 26/27, not on macOS
(the Mach-O format is the same, but the cache is much bigger, about 4 GB+). (2) WindowServer/SkyLight on Apple Silicon want
IOMobileFramebuffer + AGX Metal: they need a fake framebuffer service (OneiOS already has one for iOS) plus the software path
(`-noAGX`-style, as in the macOS VM paravirtual GPU). (3) The XNU guest must be built from the macOS config (`kernel.release.vmapple` / VirtualMac2,1), not the iOS one.

## Boot path without Android

1. LK (unlocked, slot **B** only, slot A stays stock Android as the safety net) -> stock `boot.img` v2 kernel 4.19 + **our ramdisk**.
2. Ramdisk = static busybox + `/init` script: mount proc/sys, mknod `/dev` (no DEVTMPFS), load vendor modules from `vendor_dlkm`
   if needed (display/touch are built in), mount the userdata ext4 partition that holds the guest image.
3. `/init` execs `xnuhost --engine xnuhost --non-pac-emu=1 --ram 2560M --cpus 8 --display fbdev:/dev/graphics/fb0 --input evdev --image /data/macos/root.img`.
4. Hold the power key for 10 s -> TOPRGU reset (auto-fastboot trick from the iOS port: `WDT_NONRST_REG2 |= 3|bit13`).

## macOS guest image

- Source: Apple's **VirtualMac2,1 restore IPSW** (UniversalMac, the same one Virtualization.framework uses), macOS 14 or 15:
  it targets a paravirtual machine, so its drivers expect virtio-style devices, the closest thing to what xnuhost exposes.
- Extract the cryptex + system volume with `ipsw` (I:\A52s_work\tools\ipsw), lower arm64e to arm64 with `oneios-tool a64`, and pack it with `tools/` using the OneiOS image format (`docs/image-format.md`).
- Work on **G:** or **L:** (the image is 15-20 GB before lowering); never on C:.

## What we reuse

- OneiOS: `xnuhost` engine, a64 lowering, evdev/fbdev host backends, image tools, 2D fallback (Mi A3 recipe, `docs/laurel-sprout.md`).
- SEBBE iOS port (`/srv/sebbe`, `C:\WOA_A52s\sebbe`): boot.img + avbtool recipe, slot-B testing, auto-fastboot, A/B `para` fix, hardware inventory.
- Not reusable: `ikernel` (ARMv8.3+), 3D gpu path (KGSL only).

## Steps

1. [ ] Unbrick + backup check (mtkclient, PreLoader mode). Never write nvram/nvdata/otp/seccfg/protect/proinfo.
2. [~] Build a minimal ramdisk (busybox) on slot B: show a console on fb0 and read evdev touch. **Flash only with the user's OK.**
3. [ ] Run the OneiOS iOS 16.5 iPhone10,3 guest (already in hand) under xnuhost on the tablet: this proves the engine on MT8788.
4. [ ] Build XNU with the vmapple/macOS config for xnuhost.
5. [ ] Download the VirtualMac2,1 IPSW, extract and lower it; start with single-user mode (`-s`) to get launchd + shell.
6. [ ] WindowServer: fake framebuffer + software rendering -> loginwindow.
7. [ ] Tuning: RAM (zram on the host), CPU frequency (1417 MHz OPP), virtual keyboard.

Rule: every flash or destructive action on the tablet needs the user's explicit OK first.

## Progress (2026-12-16)

- **xnuhost needs no Android**: `bin/xnuhost` in runtime 0.1.89 is a static binary (NDK, no bionic linker). It runs under
  `qemu-aarch64` on the PC (`--help` OK). It drives the screen through DRM KMS (`/dev/dri/card0`) and reads touch from `/dev/input/event*`.
  On this GPU it reports itself as `mali-proprietary -> 2D only`, as expected.
- **Stock kernel config** (from the Android 12 vendor kernel): no DEVTMPFS/FHANDLE/USER_NS/SYSVIPC/USERFAULTFD; it has FB, EVDEV, ZRAM, MEMFD, SECCOMP, CGROUPS.
- **PID 1**: `sebbe/init/init.c` (static, about 650 KB). It mounts proc/sys/tmpfs, creates `/dev` nodes from `/sys/dev/{char,block}` (instead of devtmpfs),
  mounts `userdata` (ext4 or f2fs) on `/data` and execs `/data/macos/bin/xnuhost --mode takeover --display drm --gpu 2d`.
  On any failure it reboots straight to fastboot (`reboot(RESTART2,"bootloader")`). Build: `sh sebbe/init/build.sh` (WSL, aarch64-linux-gnu-gcc).
- **How the ramdisk goes in**: Android 12 loads the vendor_boot ramdisk first, then the init_boot one; the later cpio wins, so our `/init`
  goes in **init_boot_b** (a v4 header with only the ramdisk), while slot B keeps the stock kernel/vendor_boot (+ avbtool hash footer, recipe in the iOS port).
  **Not flashed yet:** this needs the user's OK, after the unbrick.
- **macOS guest**: Apple catalog (mesu) -> `UniversalMac_27.3_26C62_Restore.ipsw` (macOS 27.3). It is the same generation as the
  iOS 27 that OneiOS runs (XNU 12377): the best case for reusing kernel and lowering. Download: `L:\S23U\sebbe-macos-work\ipsw\`.

## Progress (2026-12-16, evening)

- `sebbe/fbdisplay`: display helper for mtkfb. The tablet has no DRM_MEDIATEK, only `CONFIG_MTK_FB`, so xnuhost runs
  `--display shm` and this helper speaks its xhd protocol and copies the flushed rects to `/dev/graphics/fb0`. Self-check
  `test.py` (fake xnuhost + memfd, under qemu-aarch64): OK.
- `xnuhost --selftest` under `qemu-aarch64 -cpu cortex-a53` (same CPU class as the tablet): PAC emulation active, exec memfd OK.
  It only lacks seccomp (qemu-user) and `vm.max_map_count` (not root): the tablet has `SECCOMP_FILTER=y`, and init raises max_map_count.
- `sebbe/tools/oneios-tool.sh`: the Android oneios-tool runs on the PC with qemu + bionic taken from the tablet's `system_a.img`.
- macOS 27.3 (26C62): VirtualMac2,1 kernelcache = `xnu-13432.61.2 RELEASE_ARM64_VMAPPLE` (same branch as iOS 27). It uses
  **AppleVirtIO + AppleParavirtGPU**, the paravirtual devices that best match xnuhost's virtio-mmio ones.
  Kext list: `sebbe/vma2-kexts-27.3.txt`. Kernel profile draft: `kernel/unixnu/profiles/os/macos-27.3-26C62/`.
  The macOS system lives in the SystemOS cryptex `141-78703-088.dmg.aea` + `141-78788-086.dmg.aea` (AEA, keys from Apple's server via `ipsw fw aea`).

### Boot image for slot B (ready, NOT flashed)

- The SEBBE uses **boot header v2** (kernel 24.4 MB + ramdisk + dtb in `boot`); `init_boot`/`vendor_boot` are empty.
  `sebbe/init/pack_boot.py` takes the stock `boot_a.bin`, swaps the ramdisk for ours (310 KB instead of 11.5 MB),
  checks itself, then gets `avbtool add_hash_footer` (64 MiB, testkey). Output: `L:\S23U\sebbe-macos-work\boot_b-macos.img`.
- **Userdata problem**: Android 12 has *metadata encryption* (dm-default-key), so the raw userdata may not mount
  (init then returns to fastboot, no damage). Solution to decide with the user: reformat `userdata` as ext4 for macOS
  (erases Android's data) or use another large partition. **Nothing is done without the OK.**

### Risk checked: does the iOS XNU run macOS binaries?

`bsd/kern/mach_loader.c` (xnu-12377.121.6, the same tag OneiOS builds) **does not reject** `LC_BUILD_VERSION platform=1 (macOS)`
on arm64: it only records `ip_platform`. So the barrier is not the Mach-O loader. It is (a) AMFI/codesigning (OneiOS hosted already
handles it for iOS), (b) what macOS daemons ask the kernel and IOKit for (`IOPlatformExpertDevice`/IOPlatformUUID, `hw.*`/`kern.osproductversion`
sysctls, macOS commpage), to be covered by the VMAPPLE profile or by stubs in the hosted kernel.

### macOS image extraction (without mount, without WSL /tmp)

- `ipsw fw aea` decrypts the AEA dmgs (keys from Apple's server) into `L:\S23U\sebbe-macos-work\dmg\`.
- `oneios-tool image apfs-ls/apfs-copy` (via `sebbe/tools/oneios-tool.sh`) reads APFS without apfs-fuse.
- SystemOS cryptex (`141-78703-088`, 2.9 GB): dyld cache `dyld_shared_cache_arm64e` + about 40 subcaches (about 3.5 GB).
- **Warning**: `ipsw extract` without TMPDIR writes the dmgs into WSL's /tmp (vhdx on C:): always use `TMPDIR=/mnt/l/...`.

### Result: the macOS 27.3 dyld cache can be lowered to ARMv8.0 (plan, 2026-12-16 21:40)

`oneios-tool a64 lower --plan` on the arm64e dyld cache of macOS 27.3 (VirtualMac2,1 SystemOS, 4187 units, 7.2 GB),
run on the PC under qemu (RAYON_NUM_THREADS=1, about 15 min, ~4.6 GB RAM): **EXIT 0**. About 30 million one-word PAC rewrites
(autda, blraa, retab, pacia...), 11.8 million auth rebases rewritten to plain, LSE/FP16 through trampolines (1.3 MB + 3.4 MB of 48 MB free).
Only **~500 sites are left** "not proven code" (braa/retab/lse...): xnuhost's software SIGILL emulation (`non-pac-emu`) covers them.
In short, the macOS userland itself is **not** the blocker on the A53/A73. Full report: `sebbe/reports/a64-plan-macos-27.3.txt`.
Next: the real `a64 lower --out` (writes a ~7 GB copy to L:) and `a64 verify`.

### macOS 27.3 cache lowered (2026-12-16 22:15)

`a64 lower --page-shift 12` (4 KiB kernel) **done, EXIT 0** in about 40 min under qemu: 33 million edits, 25,151 LSE trampolines,
11.8 million rebases, libcorecrypto FIPS HMAC resealed, signatures rebuilt. Output: `L:\S23U\sebbe-macos-work\lowered\` (7 GB).
Report: `sebbe/reports/a64-lower-macos-27.3.txt`. The OS volume (`141-78788-086`, 14.4 GB, raw APFS `NXSB`) is decrypted and
readable without mount: it holds `/System/Library/CoreServices/{Finder,Dock,loginwindow}.app`. Both images are already in the OneiOS image
format (raw APFS = `os.img` / `systemos.img`, docs/image-format.md).

- `a64 verify` **passed** (2026-12-17, ~75 min under qemu): "Problems: none", 1,761,096 signature pages match, 0 mismatched, 0 slide auth entries left, 31,067,370 slide entries same target and chain.

### XNU kernel build on this PC (2026-12-16 23:30): toolchain OK, compile blocked

Clone with LF endings in WSL (`~/macos-on-the-sebbe`: a Windows checkout has CRLF and `bash^M` fails). Prepared: `STAGE=prepare kernel/build-linux.sh` **OK**
(cctools/ld64/mig toolchain, native x86 oneios-tool, XNU tree). Packages added to WSL: swiftlang (libdispatch), libblocksruntime-dev, tcsh,
bubblewrap, libbsd-dev, rustup (rustc 1.100, apt's 1.93 is too old), clang-23 (apt.llvm.org; `PATH=/usr/lib/llvm-23/bin:...`).
`HOSTED_OUT=sebbe kernel/build-hosted.sh` **stops** in `scripts/build-firehose.sh`: it compiles `firehose_buffer.c` with `ARCH=arm64`
(the clang wrapper then adds no `-fptrauth-*`), but the headers see `ptrauth_calls` and use the fallback `ptrauth_string_discriminator`
-> "statement expression not allowed at file scope" in `sys/ucred.h:164` (`cr_label`). To investigate (upstream's ARCH or flags);
meanwhile the hosted iOS kernel of the S23U release can be reused for the first test on the tablet.

### The hosted XNU kernel now builds on this PC (2026-12-17 00:08)

`out/kernel/current-hosted-sebbe/xnu.macho` (25,457,160 bytes, iOS 27.2.1 profile, 254 s with JOBS=6). Copy: `L:\S23U\sebbe-macos-work\xnu.macho`.
Recipe (WSL Ubuntu 26.04, clone with LF in `~/macos-on-the-sebbe`):
1. Packages: swiftlang, libblocksruntime-dev, tcsh, bubblewrap, libbsd-dev, uuid-dev, clang-23 (apt.llvm.org), rustup (rustc >= 1.95).
2. `sh scripts/setup/get-references.sh` (NativeHidInput and the other references).
3. **clang 23 is required**: clang 21 does not define `__PTRAUTH_INTRINSICS__` even with `-fptrauth-intrinsics` -> hundreds of
   "statement expression not allowed at file scope" errors. The driver passes `CROSS_CLANG=<toolchain>/llvm/bin/clang` (symlink to
   `/usr/bin/clang`): point it at `clang-23`/`clang++-23`.
4. `UNIXNU_XNU_ARCH=arm64e HOSTED_OUT=sebbe JOBS=6 kernel/build-hosted.sh`.
Note: this kernel links corecrypto-2023 (not releasable, for local use only). Next: the same build with the macOS profile (`macos-27.3-26C62`).

### Can the iOS-flavoured hosted kernel run macOS userland? (2026-12-17 night)

Read in the XNU 12377 tree (`bsd/kern`, `osfmk`: 139 files with `XNU_TARGET_OS_OSX`). What matters to macOS userland:
- **dyld shared cache**: dyld opens and maps it itself (`shared_region_map_and_slide_2_np`); the kernel does not fix the
  path. On macOS `vm_shared_region.c` differs only in policy (one slid cache on desktop, power-source notification).
- **Mach-O**: `mach_loader.c` accepts platform 1 (macOS). The macOS-only blocks there handle x86/Rosetta and mixed page sizes,
  which are not used on the tablet.
- **kern.osproductversion** is written by launchd from SystemVersion.plist, not compiled into the kernel.
- What remains macOS-only and likely needed: the `kern_exec.c` blocks (task policy, `posix_spawn` attributes for apps),
  `post_sys_powersource`, and the IOKit/sysctl tree macOS daemons query (IOPlatformExpertDevice, IOPMrootDomain properties).
Plan: first test macOS launchd -> WindowServer on the **iOS-profile** hosted kernel that already builds (no VMAPPLE port),
and fix what fails there; the MacOSX/VMAPPLE configuration only if a missing macOS-only block blocks the boot.

### macOS-profile kernel build: first try (2026-12-17 night)

Profile `macos-27.3-26C62` completed: configs, patch series and Apple sources copied from the iOS 27.2.1 profile, `kernelcache_sha256`
pinned (`96d4d0ca...771c3c`), AMFI `early_security_init` found and pinned at `0xfffffe0008644e78` (`sebbe/tools/amfi-wrapper.py`
reads AMFI's symtab from the VirtualMac kernelcache: same 8-instruction wrapper as iOS). `ONEIOS_OS_PROFILE=macos-27.3-26C62
HOSTED_OUT=sebbemac kernel/build-hosted.sh` stops at the board archives: `oneios-tool kernel gen aes` wants
`IOAESAccelerator-26C62-v54.json`, the per-build class records that `oneios-tool prelink classes` reads from a kernelcache plus a
prelink report. The archives after it (display = IOMobileFramebufferLegacy, gpu = IOAcceleratorES/AGX, hid, net) subclass
**iPhone** classes; VirtualMac2,1 has none of the display/AGX ones (it has AppleParavirtGPU, AppleVirtIO). So a macOS-profile
kernel needs new board archives, not new records: a multi-day port. **Decision:** the first macOS boot attempt uses the iOS-profile
hosted kernel (which builds) with macOS userland (analysis above); the macOS profile stays as groundwork.

### Image profile for macOS (2026-12-17 night)

`profiles/macos-27.3-VirtualMac2,1.toml`, generated from the downloaded IPSW (BuildManifest identity vma2macosap, "Customer Erase
Install"; ZIP directory sizes/CRC-32): OS `141-78788-086.dmg.aea`, SystemOS `141-78703-088.dmg.aea`, AppOS `141-78526-089.dmg`,
trust caches, root hashes, `kernelcache.release.vma2`, `DeviceTree.vma2macosap.im4p`. `oneios-tool image profile` accepts it.
**Layout difference found:** macOS's System volume ("Macintosh HD", role system, 4 KiB blocks) has an *empty* `/private`; `/etc`,
`/var`, `/tmp` and `/Users`, `/Applications`, `/Library` live on the Data volume through firmlinks, which the installer seeds from
`/System/Library/Templates/Data`. The Data seed therefore starts from `System/Library/Templates/Data/private/var`; `/private/etc`
(passwd, master.passwd, hosts, ...) and the other firmlinked folders still need to reach the guest. Next: seed the whole template
as Data and teach the booter macOS's firmlinks (`/usr/share/firmlinks`), or overlay them. Not tried yet.
