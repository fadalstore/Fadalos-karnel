#!/usr/bin/env python3
"""Our TCP/IP + HTTP + TLS stack against the REAL Linux TCP stack over a TAP device, with injected loss / reordering / duplication.
Needs root (/dev/net/tun) and openssl; skipped otherwise."""
import os, sys, fcntl, struct, socket, subprocess, threading, tempfile, hashlib, time, datetime, socketserver
HERE = os.path.dirname(os.path.abspath(__file__)); T = os.path.join(HERE, "taptest")
if os.geteuid() != 0 or not os.path.exists("/dev/net/tun"): print("tap tests skipped (need root + /dev/net/tun)"); sys.exit(0)
try:
    fd = os.open("/dev/net/tun", os.O_RDWR); fcntl.ioctl(fd, 0x400454ca, struct.pack("16sH", b"fadtap0", 0x0002 | 0x1000))
except OSError as e: print("tap tests skipped:", e); sys.exit(0)
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
def sa(ip): return struct.pack("H2s4s8s", socket.AF_INET, b"\0\0", socket.inet_aton(ip), b"\0" * 8)
fcntl.ioctl(s, 0x8916, struct.pack("16s16s", b"fadtap0", sa("10.77.0.1"))); fcntl.ioctl(s, 0x891c, struct.pack("16s16s", b"fadtap0", sa("255.255.255.0")))
fl = struct.unpack("16sH", fcntl.ioctl(s, 0x8913, struct.pack("16sH", b"fadtap0", 0))[:18])[1]
fcntl.ioctl(s, 0x8914, struct.pack("16sH", b"fadtap0", fl | 1 | 0x40))
D = tempfile.mkdtemp(); bad = 0
def chk(name, ok, extra=""):
    global bad
    if not ok: print("FAIL", name, extra); bad += 1
BIG = bytes((i * 31 + (i >> 8)) & 255 for i in range(2_000_000)); SHA_BIG = hashlib.sha256(BIG).hexdigest()
class H(socketserver.BaseRequestHandler):
    def handle(self):
        data = b""
        while b"\r\n\r\n" not in data:
            c = self.request.recv(4096)
            if not c: return
            data += c
        path = data.split(b" ")[1]
        if path == b"/big": body = BIG; self.request.sendall(b"HTTP/1.0 200 OK\r\nContent-Length: %d\r\n\r\n" % len(body)); self.request.sendall(body)
        elif path == b"/nolen": self.request.sendall(b"HTTP/1.0 200 OK\r\n\r\n"); self.request.sendall(BIG[:300000])
        elif path == b"/redir": self.request.sendall(b"HTTP/1.1 302 Found\r\nLocation: /big\r\nContent-Length: 0\r\n\r\n")
        else: self.request.sendall(b"HTTP/1.0 200 OK\r\nContent-Length: 5\r\n\r\nhello")
class DNS(socketserver.BaseRequestHandler):
    def handle(self):
        d, sock = self.request; q = d[12:]; i = 0
        while q[i]: i += q[i] + 1
        qend = i + 5
        r = d[:2] + b"\x81\x80\x00\x01\x00\x01\x00\x00\x00\x00" + q[:qend] + b"\xc0\x0c\x00\x01\x00\x01\x00\x00\x00\x3c\x00\x04" + socket.inet_aton("10.77.0.1")
        sock.sendto(r, self.client_address)
socketserver.ThreadingTCPServer.allow_reuse_address = True
http = socketserver.ThreadingTCPServer(("10.77.0.1", 8080), H); threading.Thread(target=http.serve_forever, daemon=True).start()
dns = socketserver.UDPServer(("10.77.0.1", 53), DNS); threading.Thread(target=dns.serve_forever, daemon=True).start()
# TLS server: openssl s_server with an EC chain for "localhost"
from cryptography import x509
from cryptography.x509.oid import NameOID
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
now = datetime.datetime.utcnow()
def mk(cn, k, iss=None, ik=None, ca=False, san=None):
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
    b = x509.CertificateBuilder().subject_name(name).issuer_name(iss.subject if iss else name).public_key(k.public_key()).serial_number(x509.random_serial_number()) \
        .not_valid_before(now - datetime.timedelta(days=1)).not_valid_after(now + datetime.timedelta(days=30)).add_extension(x509.BasicConstraints(ca=ca, path_length=None), True)
    if san: b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(x) for x in san]), False)
    return b.sign(ik or k, hashes.SHA256())
rk, ik, lk = [ec.generate_private_key(ec.SECP256R1()) for _ in range(3)]
rc = mk("T Root", rk, ca=True); ic = mk("T Inter", ik, rc, rk, ca=True); lc = mk("T Leaf", lk, ic, ik, san=["localhost"])
P = serialization.Encoding.PEM
open(f"{D}/leaf.pem", "wb").write(lc.public_bytes(P)); open(f"{D}/inter.pem", "wb").write(ic.public_bytes(P)); open(f"{D}/root.der", "wb").write(rc.public_bytes(serialization.Encoding.DER))
open(f"{D}/leaf.key", "wb").write(lk.private_bytes(P, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
open(f"{D}/big.bin", "wb").write(BIG[:1_000_000]); SHA_TLS = hashlib.sha256(BIG[:1_000_000]).hexdigest()
srv = subprocess.Popen(["openssl", "s_server", "-accept", "10.77.0.1:8443", "-cert", f"{D}/leaf.pem", "-key", f"{D}/leaf.key", "-cert_chain", f"{D}/inter.pem",
                        "-tls1_3", "-ciphersuites", "TLS_AES_128_GCM_SHA256", "-WWW"], cwd=D, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
time.sleep(0.8)
def run(loss, reorder, dup, *cmds, timeout=180):
    r = subprocess.run([T, str(fd), str(loss), str(reorder), str(dup), *cmds], pass_fds=(fd,), capture_output=True, text=True, timeout=timeout)
    return r.stdout + r.stderr
def field(out, k):
    import re; m = re.search(k + r"=(\S+)", out); return m.group(1) if m else None
print("ping + plain HTTP (2 MB) over the real Linux TCP stack")
o = run(0, 0, 0, "ping", "10.77.0.1", "get", "http://10.77.0.1:8080/small", "get", "http://10.77.0.1:8080/big", "get", "http://localhost:8080/redir", "get", "http://10.77.0.1:8080/nolen")
lines = o.strip().split("\n"); print("  " + "\n  ".join(l[:130] for l in lines))
chk("ping", "PING " in o and "PING -" not in o)
chk("small page", "bytes=5 " in lines[1] and "status=200" in lines[1])
chk("2 MB download intact", SHA_BIG in lines[2], lines[2][:120])
chk("DNS + redirect + download intact", SHA_BIG in lines[3], lines[3][:120])
chk("close-delimited body", hashlib.sha256(BIG[:300000]).hexdigest() in lines[4], lines[4][:120])
print("HTTPS (TLS 1.3, verified chain) over the real TCP stack")
o = run(0, 0, 0, "trust", f"{D}/root.der", "get", "https://localhost:8443/big.bin"); print("  " + o.strip()[:400])
chk("HTTPS 1 MB intact", SHA_TLS in o and "secure=[TLS" in o)
for loss, reorder, dup in ((1, 0, 0), (3, 0, 0), (0, 5, 0), (0, 0, 3), (2, 5, 2)):
    t0 = time.time(); o = run(loss, reorder, dup, "get", "http://10.77.0.1:8080/big", timeout=240)
    ok = SHA_BIG in o; print(f"  loss={loss}% reorder={reorder}% dup={dup}% -> {'OK' if ok else 'FAIL'} in {time.time() - t0:.1f}s ({field(o, 'bytes')} bytes, err={field(o, 'err')})")
    chk(f"HTTP 2 MB under loss={loss} reorder={reorder} dup={dup}", ok, o[:160])
for loss, reorder, dup in ((1, 0, 0), (2, 3, 1)):
    t0 = time.time(); o = run(loss, reorder, dup, "trust", f"{D}/root.der", "get", "https://localhost:8443/big.bin", timeout=240)
    ok = SHA_TLS in o; print(f"  TLS loss={loss}% reorder={reorder}% dup={dup}% -> {'OK' if ok else 'FAIL'} in {time.time() - t0:.1f}s")
    chk(f"HTTPS 1 MB under loss={loss} reorder={reorder} dup={dup}", ok, o[:160])
srv.kill(); print("real-TCP interop:", "all passed" if not bad else f"{bad} FAILED"); sys.exit(1 if bad else 0)
