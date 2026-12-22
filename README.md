# FadalOS (independent kernel tree)

Linux-style source layout (arch, drivers, net, fs, ...) with original code, no Linux dependency.
Boots via UEFI, shows a dark "programming laptop" desktop with a terminal, and has its own
network stack (e1000 / virtio-net, ARP, IPv4, ICMP, UDP, DHCP, DNS, TCP, HTTP).

## Build
`make test && make image` produces `build/FadalOS.utm.zip` (UTM package) and `build/fadalos.img`
(FAT32 UEFI disk). Needs only gcc, binutils, python3, zip. GitHub Actions does the same on every push
(artifact **FadalOS-utm**). Alternative loader build: `make loader` (mingw) + `scripts/mkimage.sh` (mtools).
`make boot-test` additionally boots the UEFI image under QEMU with a virtio data disk and virtio RNG
(requires QEMU and OVMF).

## Run in UTM (Emulate x86_64)
Open `FadalOS.utm` (unzip `FadalOS.utm.zip` first). It is preconfigured: Q35, 1 GB RAM, UEFI Boot,
standard VGA, **e1000** network (user-mode NAT), **PS/2 controller forced** (our keyboard driver is PS/2).
If UTM refuses the package, create the VM by hand with those settings and import `Data/fadalos.img` as an IDE drive.
Start: the desktop appears, DHCP runs automatically, then try `ping example.com`, `wget http://...`.
If DHCP is slow or unavailable, FadalOS uses the UTM/QEMU NAT defaults
(`10.0.2.15`, gateway `10.0.2.2`, DNS `10.0.2.3`) and retries DHCP every 30 seconds.

## Desktop
Bottom taskbar with **Start** menu (Terminal, Files - Home, Downloads, Files - Root, System Monitor, System Settings,
Restart, Shut down), draggable/closable/minimisable/maximisable windows, mouse arrow cursor (PS/2 mouse),
File Manager (Home / Documents / Downloads / Root, New Folder, Delete, double-click opens, text viewer),
System Settings (text size 1x/2x/3x, Renew DHCP, restart/shut down).
Keyboard fallbacks: **Win/Super** = Start menu (arrows + Enter); F1 terminal, F2 files,
F3 settings, F4 monitor). Filesystem is a RAM disk with real folders (`/home/fadal`, `/root`, `/etc`, ...).

## Shell commands
help clear echo ls cd pwd mkdir touch cat rm whoami hostname zoom uname uptime free neofetch ifconfig dhcp ping nslookup wget curl portcheck reboot
(`echo text > file` and `>>` work; Up/Down = history; Ctrl-L = clear.)
Security and network diagnostics:
`ping HOST`, `nslookup HOST`, `portcheck HOST PORT`, `scan HOST [PORTS]`,
`netstat`, `curl [-I] [-o FILE] URL`, and `wget URL [FILE]`.
`scan` is bounded to 16 ports and 500 ms per port. COM1 serial input mirrors the
shell and can be used for a headless terminal.

## Web browser
Start -> Web Browser (F6, or `browse URL`). Address bar (Ctrl-L), clickable links, Back (`<` / Backspace), scrollbar, PgUp/PgDn.
Renders HTML as text: headings, paragraphs, lists, tables (as rows), links, code, `<pre>`, entities, UTF-8 (mapped to ASCII).
Addresses without a scheme try https:// first, then http://. No JavaScript, CSS, images, forms or cookies, so JS-heavy sites look empty.
The renderer is fuzzed (6000 random/mutated inputs under ASan+UBSan) in `make test`.

## Internet and HTTPS
`wget`/`curl` accept `http://` and `https://`. HTTPS is a from-scratch **TLS 1.3 client** (X25519, AES-128-GCM, SHA-256):
certificate chain + host name (SAN) + CertificateVerify + Finished are all verified against 110 built-in root CAs
(RSA 2048-4096, ECDSA P-256/P-384; PKCS#1 and RSA-PSS). Not supported: TLS 1.2 or older, P-521/SHA-1 roots, revocation (OCSP/CRL),
name constraints, session resumption, HTTP/2. Validity dates use the CMOS clock only when it looks sane (year >= 2024).
Entropy for keys: virtio-rng (enabled in the UTM package) + RDRAND when the CPU has it + TSC jitter from input and network events.

## Disk and editor
A second **VirtIO** drive (`fadaldata.img`, blank 64 MB, included in the UTM package) stores the filesystem as crash-safe A/B snapshots
(CRC32; saved 2 s after the last change, or `sync`). Without that drive everything stays in RAM. Text editor: Start -> Text Editor,
`edit FILE`, or double-click a file; Ctrl-S saves.

## Status
| Part | State |
|---|---|
| ARP/IPv4/ICMP/UDP/DHCP/DNS/TCP/HTTP | host-tested against a fake Internet (`make test`) |
| SHA-2, HMAC/HKDF, AES-GCM, X25519 | cross-checked against hashlib/cryptography (RFC 7748 vector included) |
| ECDSA P-256/P-384, RSA PKCS#1/PSS | cross-checked against OpenSSL, incl. tampered/wrong-key rejection |
| X.509 chain validation | generated PKIs (EC/RSA/mixed, wildcard, expired, non-CA, wrong host) + 110 real root signatures |
| TLS 1.3 client | interop-tested against `openssl s_server` (EC, RSA, 1 MB transfer, bad host/CA/expiry refused) |
| Filesystem snapshots | round trip, slot alternation, corruption fallback, power loss during write (host RAM disk) |
| Desktop, editor, file manager, settings, browser | driven by synthetic mouse/keyboard events in `make render` |
| Browser engine (HTML, URLs, history, https->http fallback, redirects, binary/error pages) | unit tests + fuzzing + end-to-end against the fake Internet; **never run against real websites** (sandbox has no Internet) |
| e1000 / virtio-net / virtio-blk / virtio-rng drivers, PS/2, UEFI loader, GDT/IDT | written; e1000, PS/2 keyboard+mouse and the loader are confirmed booting in UTM and QEMU; virtio-blk/rng are confirmed booting in QEMU |
| TLS KeyUpdate handling | implemented, not exercised by any test |
| USB keyboard/mouse, window resizing, TLS 1.2 | not implemented |

Limitations: out-of-order TCP segments are dropped; IP fragments dropped; heap never frees (downloads leak old buffers while a file grows).
