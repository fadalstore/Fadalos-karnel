#!/usr/bin/env python3
"""Minimal FAT32 image writer (no external tools). Usage: mkfat.py OUT.img SIZE_MB src:DEST [src:DEST ...]
DEST uses '/' and 8.3 names, e.g. bootx64.efi:/EFI/BOOT/BOOTX64.EFI"""
import sys, struct

SEC = 512
def build(out, size_mb, files):
    total = size_mb * 1024 * 1024 // SEC
    res, nfats, spc = 32, 2, 1
    fatsz = 1024 if total == 131072 else ((total // 128) + 8)
    data_start = res + nfats * fatsz
    clusters = total - data_start
    assert clusters >= 65525, "volume too small for FAT32"
    img = bytearray(total * SEC)
    fat = [0] * (fatsz * SEC // 4)
    fat[0], fat[1] = 0x0FFFFFF8, 0x0FFFFFFF
    nxt = [2]
    def alloc(n):
        n = max(1, n); first = nxt[0]
        for i in range(n):
            c = first + i; fat[c] = 0x0FFFFFFF if i == n - 1 else c + 1
        nxt[0] += n; return first
    def cluster_off(c): return (data_start + (c - 2) * spc) * SEC
    date = ((2026 - 1980) << 9) | (1 << 5) | 1
    def short(name):
        if name in (".", ".."): return name.ljust(11).encode()
        base, _, ext = name.upper().partition(".")
        assert len(base) <= 8 and len(ext) <= 3, name
        return base.ljust(8).encode() + ext.ljust(3).encode()
    def entry(name, attr, cl, size):
        return short(name) + struct.pack("<BBBHHHHHHHI", attr, 0, 0, 0, date, date, cl >> 16, 0, date, cl & 0xFFFF, size)
    # tree
    tree = {"_dirs": {}, "_files": {}}
    for src, dest in files:
        parts = [p for p in dest.split("/") if p]; node = tree
        for d in parts[:-1]: node = node["_dirs"].setdefault(d, {"_dirs": {}, "_files": {}})
        node["_files"][parts[-1]] = open(src, "rb").read()
    def write_dir(node, cl, parent_cl):
        ents = b""
        if parent_cl is not None:
            ents += entry(".", 0x10, cl, 0) + entry("..", 0x10, 0 if parent_cl == 2 else parent_cl, 0)
        for name, sub in node["_dirs"].items():
            c = alloc(1); write_dir(sub, c, cl); ents += entry(name, 0x10, c, 0)
        for name, data in node["_files"].items():
            c = alloc((len(data) + SEC - 1) // SEC)
            img[cluster_off(c):cluster_off(c) + len(data)] = data
            ents += entry(name, 0x20, c, len(data))
        assert len(ents) <= SEC, "directory too large for this tiny writer"
        img[cluster_off(cl):cluster_off(cl) + len(ents)] = ents
    root = alloc(1); assert root == 2
    write_dir(tree, 2, None)
    # boot sector
    bs = bytearray(SEC)
    bs[0:3] = b"\xEB\x58\x90"; bs[3:11] = b"MSWIN4.1"
    struct.pack_into("<HBHBHHBHHHII", bs, 11, SEC, spc, res, nfats, 0, 0, 0xF8, 0, 32, 64, 0, total)
    struct.pack_into("<IHHIHH", bs, 36, fatsz, 0, 0, 2, 1, 6)
    bs[64] = 0x80; bs[66] = 0x29; struct.pack_into("<I", bs, 67, 0xFADA1051)
    bs[71:82] = b"FADALOS    "; bs[82:90] = b"FAT32   "; bs[510:512] = b"\x55\xAA"
    img[0:SEC] = bs; img[6 * SEC:7 * SEC] = bs
    fs = bytearray(SEC)
    struct.pack_into("<I", fs, 0, 0x41615252); struct.pack_into("<I", fs, 484, 0x61417272)
    struct.pack_into("<II", fs, 488, clusters - (nxt[0] - 2), nxt[0]); fs[510:512] = b"\x55\xAA"
    img[SEC:2 * SEC] = fs; img[7 * SEC:8 * SEC] = fs
    fb = struct.pack("<%dI" % len(fat), *fat)
    for i in range(nfats): img[(res + i * fatsz) * SEC:(res + (i + 1) * fatsz) * SEC] = fb
    open(out, "wb").write(img)

def read_back(path):
    """Independent reader used for self-check: returns {path: bytes}."""
    d = open(path, "rb").read()
    bps, spc, res, nf = struct.unpack_from("<HBHB", d, 11); fsz = struct.unpack_from("<I", d, 36)[0]; root = struct.unpack_from("<I", d, 44)[0]
    ds = res + nf * fsz
    fat = struct.unpack_from("<%dI" % (fsz * bps // 4), d, res * bps)
    def chain(c):
        out = b""
        while c < 0x0FFFFFF8: out += d[(ds + (c - 2) * spc) * bps:(ds + (c - 1) * spc) * bps]; c = fat[c] & 0x0FFFFFFF
        return out
    res_files = {}
    def walk(c, prefix):
        raw = chain(c)
        for i in range(0, len(raw), 32):
            e = raw[i:i + 32]
            if e[0] == 0: break
            name = e[0:8].decode().strip(); ext = e[8:11].decode().strip()
            if name in (".", ".."): continue
            full = prefix + "/" + name + ("." + ext if ext else "")
            cl = (struct.unpack_from("<H", e, 20)[0] << 16) | struct.unpack_from("<H", e, 26)[0]; sz = struct.unpack_from("<I", e, 28)[0]
            if e[11] & 0x10: walk(cl, full)
            else: res_files[full] = chain(cl)[:sz]
    walk(root, ""); return res_files

if __name__ == "__main__":
    out, mb = sys.argv[1], int(sys.argv[2])
    files = [a.split(":", 1) for a in sys.argv[3:]]
    build(out, mb, files)
    back = read_back(out)
    for src, dest in files:
        assert back.get(dest.upper()) == open(src, "rb").read(), "self-check failed: " + dest
    print("FAT32 image ok:", out, {k: len(v) for k, v in back.items()})
