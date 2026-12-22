#!/usr/bin/env python3
"""Interop test: our TLS 1.3 client (net/tls/tls13.c) against a real `openssl s_server`."""
import subprocess, os, sys, tempfile, datetime, hashlib, socket, time, random
from cryptography import x509
from cryptography.x509.oid import NameOID
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, rsa
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), "tlstest")
D = tempfile.mkdtemp(); bad = 0
def chk(name, ok, extra=""):
    global bad
    if not ok: print("FAIL", name, extra); bad += 1
now = datetime.datetime.utcnow()
def key(kind): return {"ec256": lambda: ec.generate_private_key(ec.SECP256R1()), "ec384": lambda: ec.generate_private_key(ec.SECP384R1()), "rsa": lambda: rsa.generate_private_key(65537, 2048)}[kind]()
def make(cn, k, issuer=None, ik=None, ca=False, san=None, nb=-5, na=365, h=hashes.SHA256()):
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
    b = x509.CertificateBuilder().subject_name(name).issuer_name(issuer.subject if issuer else name).public_key(k.public_key()) \
        .serial_number(x509.random_serial_number()).not_valid_before(now + datetime.timedelta(days=nb)).not_valid_after(now + datetime.timedelta(days=na)) \
        .add_extension(x509.BasicConstraints(ca=ca, path_length=None), critical=True)
    if san: b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(s) for s in san]), critical=False)
    return b.sign(ik or k, h)
def pem(c): return c.public_bytes(serialization.Encoding.PEM)
def kpem(k): return k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
def free_port():
    s = socket.socket(); s.bind(("127.0.0.1", 0)); p = s.getsockname()[1]; s.close(); return p
big = os.urandom(1 << 20); open(os.path.join(D, "big.bin"), "wb").write(big); open(os.path.join(D, "small.txt"), "wb").write(b"hello over TLS 1.3\n")
def scenario(tag, rk, ik, lk, hosts=("localhost",), nb=-5, na=365, hr=hashes.SHA256(), hi=hashes.SHA256(), hl=hashes.SHA256()):
    r, i, l = key(rk), key(ik), key(lk)
    rc = make(tag + " Root", r, ca=True, na=3650, h=hr); ic = make(tag + " Inter", i, rc, r, ca=True, na=1800, h=hi)
    lc = make(tag + " Leaf", l, ic, i, san=list(hosts), nb=nb, na=na, h=hl)
    d = os.path.join(D, tag); os.makedirs(d, exist_ok=True)
    for n, c in (("root", rc), ("inter", ic), ("leaf", lc)): open(f"{d}/{n}.pem", "wb").write(pem(c))
    open(f"{d}/root.der", "wb").write(rc.public_bytes(serialization.Encoding.DER)); open(f"{d}/leaf.key", "wb").write(kpem(l))
    return d
class Server:
    def __init__(self, d):
        self.port = free_port()
        self.p = subprocess.Popen(["openssl", "s_server", "-accept", str(self.port), "-cert", f"{d}/leaf.pem", "-key", f"{d}/leaf.key",
            "-cert_chain", f"{d}/inter.pem", "-tls1_3", "-ciphersuites", "TLS_AES_128_GCM_SHA256", "-WWW"], cwd=D, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(100):
            try: socket.create_connection(("127.0.0.1", self.port), 0.2).close(); break
            except OSError: time.sleep(0.05)
    def stop(self): self.p.kill(); self.p.wait()
def client(port, host, trust, path):
    return subprocess.run([T, str(port), host, trust, path], capture_output=True, timeout=60).stdout.decode("utf-8", "replace").strip()
sha_big = hashlib.sha256(big).hexdigest()
for tag, rk, ik, lk, hr, hi, hl in (("ec256", "ec256", "ec256", "ec256", hashes.SHA256(), hashes.SHA256(), hashes.SHA256()),
                                    ("rsa", "rsa", "rsa", "rsa", hashes.SHA256(), hashes.SHA256(), hashes.SHA256()),
                                    ("ec384", "ec384", "ec384", "ec384", hashes.SHA384(), hashes.SHA384(), hashes.SHA384()),
                                    ("rsa-ec", "rsa", "rsa", "ec256", hashes.SHA256(), hashes.SHA256(), hashes.SHA256()),
                                    ("ec-rsa", "ec256", "ec256", "rsa", hashes.SHA256(), hashes.SHA256(), hashes.SHA256())):
    d = scenario(tag, rk, ik, lk, hr=hr, hi=hi, hl=hl); s = Server(d)
    try:
        o = client(s.port, "localhost", f"{d}/root.der", "/small.txt")
        chk(f"{tag}: small page over TLS ({o})", o.startswith("OK status=HTTP/1.0 200") and "body=19 " in o and hashlib.sha256(b"hello over TLS 1.3\n").hexdigest() in o)
        o = client(s.port, "localhost", f"{d}/root.der", "/big.bin")
        chk(f"{tag}: 1 MB download intact ({o[:90]})", sha_big in o and "body=1048576" in o)
        o = client(s.port, "evil.example", f"{d}/root.der", "/small.txt"); chk(f"{tag}: wrong host refused ({o})", o.startswith("HANDSHAKE-FAIL") and "host" in o)
        other = scenario(tag + "-other", "ec256", "ec256", "ec256")
        o = client(s.port, "localhost", f"{other}/root.der", "/small.txt"); chk(f"{tag}: untrusted CA refused ({o})", o.startswith("HANDSHAKE-FAIL") and "trusted" in o)
        o = client(s.port, "localhost", "-", "/small.txt"); chk(f"{tag}: no anchors refused", o.startswith("HANDSHAKE-FAIL"))
    finally: s.stop()
d = scenario("expired", "ec256", "ec256", "ec256", nb=-400, na=-30); s = Server(d)
try:
    o = client(s.port, "localhost", f"{d}/root.der", "/small.txt"); chk(f"expired leaf refused ({o})", o.startswith("HANDSHAKE-FAIL") and "expired" in o)
finally: s.stop()
print("TLS 1.3 interop with OpenSSL:", "all passed" if not bad else f"{bad} FAILED"); sys.exit(1 if bad else 0)
