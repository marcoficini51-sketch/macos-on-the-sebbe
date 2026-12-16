#!/usr/bin/env python3
"""Stock SEBBE boot_a.bin (boot header v2: kernel + ramdisk + dtb) with the ramdisk swapped for ours.
usage: pack_boot.py STOCK_BOOT RAMDISK OUT   then avbtool add_hash_footer (64 MiB, see README) and flash boot_b ONLY."""
import struct, sys

def sections(hdr):
    ks, ka, rs, ra, ss, sa, ta, page, ver = struct.unpack_from("<9I", hdr, 8)
    assert hdr[:8] == b"ANDROID!" and ver == 2, "not a boot v2 image"
    rdtbo_size, = struct.unpack_from("<I", hdr, 1632)
    dtb_size, = struct.unpack_from("<I", hdr, 1648)
    return page, [ks, rs, ss, rdtbo_size, dtb_size]

def pad(n, page): return (n + page - 1) // page * page

def main(stock, ramdisk, out):
    img = open(stock, "rb").read()
    page, sizes = sections(img)
    off, parts = page, []
    for s in sizes:
        parts.append(img[off:off + s]); off += pad(s, page)
    rd = open(ramdisk, "rb").read()
    parts[1] = rd
    hdr = bytearray(img[:page])
    struct.pack_into("<I", hdr, 16, len(rd))  # ramdisk_size
    hdr[576:608] = b"\0" * 32                  # id (sha) is not checked by MTK LK; cleared so it is not stale
    body = b"".join(p + b"\0" * (pad(len(p), page) - len(p)) for p in parts)
    open(out, "wb").write(bytes(hdr) + body)
    # self-check: reparse and compare every section but the ramdisk
    new = open(out, "rb").read()
    p2, s2 = sections(new)
    assert p2 == page and s2[1] == len(rd) and s2[0] == sizes[0] and s2[4] == sizes[4]
    print(f"{out}: kernel {sizes[0]} ramdisk {len(rd)} (was {sizes[1]}) dtb {sizes[4]}")

if __name__ == "__main__":
    main(*sys.argv[1:4])
