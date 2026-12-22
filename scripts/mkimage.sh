#!/bin/sh
# Builds a bootable FAT32 UEFI disk image: \EFI\BOOT\BOOTX64.EFI + \fadalos.elf
# Needs: mtools, dosfstools. Run `make && make loader` first.
set -e
OUT="${1:-fadalos.img}"
rm -f "$OUT"
dd if=/dev/zero of="$OUT" bs=1M count=64 2>/dev/null
mkfs.fat -F 32 -n FADALOS "$OUT" >/dev/null
mmd   -i "$OUT" ::/EFI ::/EFI/BOOT
mcopy -i "$OUT" BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI
mcopy -i "$OUT" fadalos.elf ::/fadalos.elf
mdir  -i "$OUT" -/ ::
echo "built $OUT"
