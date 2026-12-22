#!/usr/bin/env python3
"""Wrap a position-independent flat binary into a PE32+ EFI application (subsystem 10).
Usage: mkefi.py flat.bin entry_rva image_vsize out.efi"""
import sys, struct
flat = open(sys.argv[1], "rb").read(); entry = int(sys.argv[2], 0); vsize = int(sys.argv[3], 0)
BASE_RVA = 0x1000; FA = 0x200; SA = 0x1000; HDR = 0x400
raw = flat + b"\0" * (-len(flat) % FA)
vs = max(vsize, len(flat))
image_size = BASE_RVA + (vs + SA - 1) // SA * SA
dos = bytearray(0x80); dos[0:2] = b"MZ"; struct.pack_into("<I", dos, 0x3C, 0x80)
coff = struct.pack("<HHIIIHH", 0x8664, 1, 0, 0, 0, 240, 0x0022)
opt = struct.pack("<HBBIIIIIQIIHHHHHHIIIIHHQQQQII", 0x20B, 2, 0, len(raw), 0, 0, entry, BASE_RVA,
                  0x140000000, SA, FA, 0, 0, 0, 0, 6, 0, 0, image_size, HDR, 0, 10, 0,
                  0x100000, 0x1000, 0x100000, 0x1000, 0, 16)
opt += b"\0" * (16 * 8)
sec = struct.pack("<8sIIIIIIHHI", b".text", vs, BASE_RVA, len(raw), HDR, 0, 0, 0, 0, 0xE0000060)
hdr = bytes(dos) + b"PE\0\0" + coff + opt + sec
assert len(hdr) <= HDR, len(hdr)
open(sys.argv[4], "wb").write(hdr + b"\0" * (HDR - len(hdr)) + raw)
print("EFI app written:", sys.argv[4], "entry rva", hex(entry), "image size", hex(image_size))
