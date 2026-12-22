# Roadmap
Done: x86_64 GDT/IDT, TCP4 backend interface, native TCP/IP stack, DHCP/DNS, HTTP client,
e1000 + virtio-net drivers, RAM disk, terminal + desktop, UEFI loader, CI image build.
Next (in order of value):
1. Boot-test in UTM/QEMU and fix whatever the first real boot shows (serial log: COM1).
2. TLS 1.2/1.3 client (SHA-256, AES-GCM, X25519, RSA/ECDSA verify, CA store) -> https://.
3. Mouse cursor + window dragging, USB HID keyboard.
4. Persistent disk (virtio-blk/AHCI + FAT), text editor, build tools.
5. Out-of-order TCP reassembly, IP fragments, kfree().
