CC      ?= gcc
CFLAGS  := -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mgeneral-regs-only \
           -fno-tree-loop-distribute-patterns -mcmodel=small -O2 -Wall -Wextra -Iinclude
LDFLAGS := -nostdlib -static -no-pie -z noexecstack -T arch/x86_64/kernel/kernel.ld
CSRCS := init/main.c kernel/printk.c kernel/panic.c lib/string.c lib/strutil.c lib/vsnprintf.c \
         mm/heap.c fs/ramfs.c fs/persist.c drivers/block/virtio_blk.c \
         arch/x86_64/kernel/gdt.c arch/x86_64/kernel/idt.c arch/x86_64/kernel/setup.c arch/x86_64/kernel/timer.c \
         drivers/char/serial.c drivers/char/kbd.c drivers/pci/pci.c \
         drivers/net/e1000.c drivers/net/virtio_net.c drivers/net/netprobe.c \
         net/core/netcore.c net/ipv4/dhcp.c net/ipv4/dns.c net/ipv4/tcp.c net/ipv4/tcp4.c net/ipv4/tcp4_native.c \
         net/http/http.c usr/shell/term.c usr/shell/shell.c usr/gui/desktop.c usr/gui/html.c usr/gui/web.c \
         crypto/sha2.c crypto/aesgcm.c crypto/x25519.c crypto/bn.c crypto/ecc.c crypto/rsa.c crypto/x509.c crypto/random.c \
         net/tls/tls13.c arch/x86_64/kernel/rtc.c drivers/char/virtio_rng.c
SSRCS := arch/x86_64/boot/boot.S arch/x86_64/kernel/isr.S
OBJS  := $(CSRCS:.c=.o) $(SSRCS:.S=.o)

all: fadalos.elf
fadalos.elf: $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $(OBJS)
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@
%.o: %.S
	$(CC) $(CFLAGS) -c $< -o $@

# UEFI loader (needs x86_64-w64-mingw32-gcc; built in CI)
loader: BOOTX64.EFI
BOOTX64.EFI: arch/uefi/loader.c arch/uefi/efi.h
	x86_64-w64-mingw32-gcc -ffreestanding -fno-stack-protector -mno-red-zone -Wall -Iinclude \
	  -nostdlib -Wl,--subsystem,10 -e efi_main -o $@ arch/uefi/loader.c

# Self-contained image build (no mingw/mtools): PIE loader -> flat -> PE wrapper -> FAT32 -> UTM package
LDR_CFLAGS := -ffreestanding -fshort-wchar -mabi=ms -fPIE -fvisibility=hidden -fno-stack-protector -mno-red-zone \
              -mgeneral-regs-only -fno-tree-loop-distribute-patterns -O2 -Wall -Wextra -Iinclude
build/BOOTX64.EFI: arch/uefi/loader.c arch/uefi/efi.h arch/uefi/loader.ld
	mkdir -p build
	$(CC) $(LDR_CFLAGS) -c arch/uefi/loader.c -o build/loader.o
	ld -nostdlib -static -no-pie -T arch/uefi/loader.ld -o build/loader.elf build/loader.o
	objcopy -O binary --only-section=.text --only-section=.rodata --only-section=.data build/loader.elf build/loader.bin
	python3 tools/mkefi.py build/loader.bin \
	  $$(( $$(nm build/loader.elf | awk '/ efi_main$$/{print "0x"$$1}') )) \
	  $$(( $$(nm build/loader.elf | awk '/ __image_end$$/{print "0x"$$1}') - 0x1000 )) build/BOOTX64.EFI
image: fadalos.elf build/BOOTX64.EFI
	python3 tools/mkfat.py build/fadalos.img 64 build/BOOTX64.EFI:/EFI/BOOT/BOOTX64.EFI fadalos.elf:/FADALOS.ELF
	python3 tools/mkutm.py build/fadalos.img build
	cd build && rm -f FadalOS.utm.zip && zip -qr FadalOS.utm.zip FadalOS.utm

boot-test: image
	python3 tools/qemu_boot_check.py

release-package: image
	cp build/FadalOS.utm.zip FadalOS.utm.zip
	rm -rf /tmp/fadalos-kernel-package
	mkdir -p /tmp/fadalos-kernel-package/fadalos-kernel
	cp -a .github COPYING CREDITS Documentation Kconfig MAINTAINERS Makefile README.md arch block certs crypto drivers fs include init ipc kernel lib mm net samples scripts security sound tools usr virt /tmp/fadalos-kernel-package/fadalos-kernel/
	cd /tmp/fadalos-kernel-package && zip -qr $(CURDIR)/fadalos-kernel.zip fadalos-kernel

# Host tests (no hardware needed)
HOSTSRC := lib/strutil.c lib/vsnprintf.c fs/ramfs.c net/core/netcore.c net/ipv4/dhcp.c net/ipv4/dns.c \
           net/ipv4/tcp.c net/ipv4/tcp4.c net/ipv4/tcp4_native.c net/http/http.c usr/shell/term.c usr/shell/shell.c \
           usr/gui/html.c usr/gui/web.c net/tls/tls13.c crypto/sha2.c crypto/aesgcm.c crypto/x25519.c crypto/bn.c crypto/ecc.c crypto/rsa.c crypto/x509.c tools/tlsrand.c
HOSTFLAGS := -O1 -g -Wall -Wextra -DHOST_TEST -Iinclude -Wno-unused-parameter
test:
	$(CC) $(HOSTFLAGS) -o tools/tcp4_test tools/tcp4_test.c net/ipv4/tcp4.c && ./tools/tcp4_test
	$(CC) $(HOSTFLAGS) -o tools/nettest tools/nettest.c tools/hoststubs.c $(HOSTSRC) && ./tools/nettest
	$(CC) $(HOSTFLAGS) -o tools/fstest tools/fstest.c tools/hoststubs.c fs/ramfs.c lib/strutil.c lib/vsnprintf.c && ./tools/fstest
	$(CC) -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -DHOST_TEST -Iinclude -Wall -Wextra -Wno-unused-parameter -o tools/htmltest tools/htmltest.c usr/gui/html.c lib/strutil.c lib/vsnprintf.c tools/hoststubs.c && ./tools/htmltest
	$(CC) $(HOSTFLAGS) -o tools/persisttest tools/persisttest.c tools/hostblk.c tools/hoststubs.c fs/persist.c fs/ramfs.c lib/strutil.c lib/vsnprintf.c && ./tools/persisttest
	$(MAKE) --no-print-directory render
	@if python3 -c "import cryptography" 2>/dev/null && command -v openssl >/dev/null 2>&1; then $(MAKE) --no-print-directory crypto-tests; else echo "(skipping crypto/TLS interop tests: need python3 'cryptography' + openssl)"; fi
render:
	$(CC) $(HOSTFLAGS) -o tools/guirender tools/guirender.c tools/hoststubs.c usr/gui/desktop.c $(HOSTSRC) && ./tools/guirender

CRYPTO_SRC := crypto/sha2.c crypto/aesgcm.c crypto/x25519.c crypto/bn.c crypto/ecc.c crypto/rsa.c crypto/x509.c
CRYPTO_CC := $(CC) -O2 -DHOST_TEST -Iinclude -Icrypto -Wall -Wextra -Wno-unused-parameter
crypto-tests:
	$(CRYPTO_CC) -o tools/crypto_t tools/crypto_t.c crypto/sha2.c crypto/aesgcm.c crypto/x25519.c lib/strutil.c lib/vsnprintf.c tools/hoststubs.c && python3 tools/crypto_check.py
	$(CRYPTO_CC) -o tools/pk_t tools/pk_t.c crypto/bn.c crypto/ecc.c crypto/rsa.c crypto/sha2.c lib/strutil.c lib/vsnprintf.c tools/hoststubs.c && python3 tools/pk_check.py
	$(CRYPTO_CC) -o tools/x509_t tools/x509_t.c $(CRYPTO_SRC) lib/strutil.c lib/vsnprintf.c tools/hoststubs.c && python3 tools/pki_check.py
	$(CRYPTO_CC) -o tools/tlstest tools/tlstest.c tools/tlsrand.c net/tls/tls13.c $(CRYPTO_SRC) lib/strutil.c lib/vsnprintf.c tools/hoststubs.c && python3 -W ignore tools/tls_check.py

clean:
	rm -rf build
	rm -f $(OBJS) fadalos.elf BOOTX64.EFI tools/tcp4_test tools/nettest tools/guirender tools/fstest tools/persisttest tools/htmltest tools/crypto_t tools/pk_t tools/x509_t tools/tlstest
.PHONY: all clean test render loader image boot-test release-package crypto-tests
