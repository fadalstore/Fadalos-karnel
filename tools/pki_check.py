#!/usr/bin/env python3
"""X.509 chain verification tests (crypto/x509.c) against a generated PKI + the real system roots' self-signatures."""
import subprocess, os, sys, tempfile, datetime, re, base64
from cryptography import x509
from cryptography.x509.oid import NameOID
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, rsa
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), "x509_t")
D = tempfile.mkdtemp(); bad = 0
def chk(name, ok):
    global bad
    if not ok: print("FAIL", name); bad += 1
def key(kind): return {"ec256": lambda: ec.generate_private_key(ec.SECP256R1()), "ec384": lambda: ec.generate_private_key(ec.SECP384R1()),
                        "rsa": lambda: rsa.generate_private_key(65537, 2048), "rsa4k": lambda: rsa.generate_private_key(65537, 4096)}[kind]()
now = datetime.datetime(2026, 12, 20)
def make(cn, k, issuer=None, ik=None, ca=False, san=None, nb=-30, na=365, h=hashes.SHA256(), bc=True):
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
    b = x509.CertificateBuilder().subject_name(name).issuer_name(issuer.subject if issuer else name).public_key(k.public_key()) \
        .serial_number(x509.random_serial_number()).not_valid_before(now + datetime.timedelta(days=nb)).not_valid_after(now + datetime.timedelta(days=na))
    if bc: b = b.add_extension(x509.BasicConstraints(ca=ca, path_length=None), critical=True)
    if san: b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(s) for s in san]), critical=False)
    return b.sign(ik or k, h)
def save(name, c):
    p = os.path.join(D, name + ".der"); open(p, "wb").write(c.public_bytes(serialization.Encoding.DER)); return p
NOW = "20261220120000"
def verify(host, trust, *chain, now=NOW): return subprocess.run([T, "chain", host, now, trust, *chain], capture_output=True, text=True).stdout.strip()
def pki(tag, rk, ik, lk, hroot=hashes.SHA256(), hint=hashes.SHA256(), hleaf=hashes.SHA256()):
    r, i, l = key(rk), key(ik), key(lk)
    rc = make(tag + " Root", r, ca=True, na=3650, h=hroot)
    ic = make(tag + " Inter", i, rc, r, ca=True, na=1800, h=hint)
    lc = make(tag + " Leaf", l, ic, i, san=["localhost", "*.wild.example", "www.example.test"], h=hleaf)
    return rc, ic, lc, (r, i, l)
combos = [("EC256", "ec256", "ec256", "ec256", hashes.SHA256(), hashes.SHA256(), hashes.SHA256()),
          ("RSA", "rsa", "rsa", "rsa", hashes.SHA256(), hashes.SHA256(), hashes.SHA256()),
          ("MIX", "rsa4k", "ec384", "ec384", hashes.SHA512(), hashes.SHA384(), hashes.SHA384()),
          ("EC384", "ec384", "ec384", "ec384", hashes.SHA384(), hashes.SHA384(), hashes.SHA384()),
          ("RSA-EC", "rsa", "rsa", "ec256", hashes.SHA384(), hashes.SHA256(), hashes.SHA256())]
for tag, rk, ik, lk, hr, hi, hl in combos:
    rc, ic, lc, keys = pki(tag, rk, ik, lk, hr, hi, hl)
    R, I, L = save(tag + "r", rc), save(tag + "i", ic), save(tag + "l", lc)
    o = verify("localhost", R, L, I); chk(f"{tag}: valid chain accepted ({o})", o.startswith("0"))
    o = verify("a.wild.example", R, L, I); chk(f"{tag}: wildcard host accepted ({o})", o.startswith("0"))
    o = verify("x.y.wild.example", R, L, I); chk(f"{tag}: wildcard must not match two labels", o.startswith("-1"))
    o = verify("wild.example", R, L, I); chk(f"{tag}: wildcard must not match apex", o.startswith("-1"))
    o = verify("evil.example", R, L, I); chk(f"{tag}: wrong host rejected", o.startswith("-1") and "host" in o)
    o = verify("LOCALHOST", R, L, I); chk(f"{tag}: host match is case-insensitive", o.startswith("0"))
    o = verify("localhost", R, L); chk(f"{tag}: missing intermediate rejected", o.startswith("-1"))
    o = verify("localhost", R, L, I, now="20300101000000"); chk(f"{tag}: expired rejected ({o})", o.startswith("-1") and "expired" in o)
    fut = make(tag + " Future", key(lk), ic, keys[1], san=["localhost"], nb=30)
    o = verify("localhost", R, save(tag + "fut", fut), I); chk(f"{tag}: not-yet-valid rejected ({o})", o.startswith("-1") and "valid" in o)
    other = key("ec256"); oc = make("Other Root", other, ca=True); O = save(tag + "o", oc)
    o = verify("localhost", O, L, I); chk(f"{tag}: untrusted root rejected", o.startswith("-1"))
    # tampered leaf (flip a byte inside the signature)
    b = bytearray(open(L, "rb").read()); b[-5] ^= 0x40; TL = os.path.join(D, tag + "tl.der"); open(TL, "wb").write(b)
    o = verify("localhost", R, TL, I); chk(f"{tag}: tampered leaf rejected", o.startswith("-1"))
    # leaf signed by non-CA intermediate
    r2, i2, l2 = key(rk), key(ik), key(lk)
    rc2 = make("NC Root", r2, ca=True, na=3650); ic2 = make("NC Inter", i2, rc2, r2, ca=False, na=1800)
    lc2 = make("NC Leaf", l2, ic2, i2, san=["localhost"])
    o = verify("localhost", save("ncr", rc2), save("ncl", lc2), save("nci", ic2)); chk(f"{tag}: non-CA intermediate rejected", o.startswith("-1"))
    # root itself delivered in the chain
    o = verify("localhost", R, L, I, R); chk(f"{tag}: chain including root accepted", o.startswith("0"))
# real roots: every supported self-signature must verify
bundle = open("/etc/ssl/certs/ca-certificates.crt").read(); files = []
for k, m in enumerate(re.finditer(r"-----BEGIN CERTIFICATE-----(.*?)-----END CERTIFICATE-----", bundle, re.S)):
    p = os.path.join(D, f"root{k}.der"); open(p, "wb").write(base64.b64decode(m.group(1))); files.append(p)
ok, badsig, unsup = map(int, subprocess.run([T, "selfsig", *files], capture_output=True, text=True).stdout.split())
print(f"real system roots: {ok} verified, {badsig} bad signatures, {unsup} unsupported/unparsed (of {len(files)})")
chk("real roots: no valid signature may fail", badsig == 0)
chk("real roots: most should verify", ok >= len(files) * 0.9)
print("X.509 validation:", "all passed" if not bad else f"{bad} FAILED"); sys.exit(1 if bad else 0)
