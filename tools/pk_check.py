#!/usr/bin/env python3
"""Cross-checks ECDSA/RSA verification (crypto/ecc.c, crypto/rsa.c) against OpenSSL via cryptography."""
import subprocess, os, sys, hashlib
from cryptography.hazmat.primitives.asymmetric import ec, rsa, padding, utils
from cryptography.hazmat.primitives import hashes, serialization
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), "pk_t")
def run(*a): return int(subprocess.run([T, *a], capture_output=True, text=True).stdout.split()[0])
bad = 0
def chk(name, ok):
    global bad
    if not ok: print("FAIL", name); bad += 1
H = {1: (hashes.SHA256(), hashlib.sha256), 2: (hashes.SHA384(), hashlib.sha384), 3: (hashes.SHA512(), hashlib.sha512)}
for cid, curve, hname in ((1, ec.SECP256R1(), 1), (2, ec.SECP384R1(), 2), (1, ec.SECP256R1(), 2), (2, ec.SECP384R1(), 1)):
    for _ in range(6):
        k = ec.generate_private_key(curve); msg = os.urandom(50)
        sig = k.sign(msg, ec.ECDSA(H[hname][0]))
        q = k.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
        h = H[hname][1](msg).digest()
        chk(f"ecdsa ok curve={cid} hash={hname}", run("ecdsa", str(cid), q.hex(), h.hex(), sig.hex()) == 0)
        bad_h = bytearray(h); bad_h[3] ^= 1
        chk("ecdsa wrong hash rejected", run("ecdsa", str(cid), q.hex(), bytes(bad_h).hex(), sig.hex()) != 0)
        bs = bytearray(sig); bs[-3] ^= 0x10
        chk("ecdsa tampered sig rejected", run("ecdsa", str(cid), q.hex(), h.hex(), bytes(bs).hex()) != 0)
        k2 = ec.generate_private_key(curve); q2 = k2.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
        chk("ecdsa wrong key rejected", run("ecdsa", str(cid), q2.hex(), h.hex(), sig.hex()) != 0)
for bits in (2048, 3072, 4096):
    k = rsa.generate_private_key(65537, bits); nums = k.public_key().public_numbers()
    n = nums.n.to_bytes(bits // 8, "big").hex(); e = nums.e.to_bytes(3, "big").hex()
    for hname in (1, 2, 3):
        msg = os.urandom(70); h = H[hname][1](msg).digest()
        s1 = k.sign(msg, padding.PKCS1v15(), H[hname][0])
        chk(f"pkcs1 ok bits={bits} h={hname}", run("pkcs1", n, e, str(hname), h.hex(), s1.hex()) == 0)
        bs = bytearray(s1); bs[10] ^= 1
        chk("pkcs1 tampered rejected", run("pkcs1", n, e, str(hname), h.hex(), bytes(bs).hex()) != 0)
        chk("pkcs1 wrong hash rejected", run("pkcs1", n, e, str(hname), H[hname][1](b"x").digest().hex(), s1.hex()) != 0)
    for hname in (1, 2):
        for salt in (H[hname][0].digest_size, 0, 20):
            msg = os.urandom(70); h = H[hname][1](msg).digest()
            s2 = k.sign(msg, padding.PSS(padding.MGF1(H[hname][0]), salt), H[hname][0])
            chk(f"pss ok bits={bits} h={hname} salt={salt}", run("pss", n, e, str(hname), h.hex(), s2.hex()) == 0)
            bs = bytearray(s2); bs[40] ^= 4
            chk("pss tampered rejected", run("pss", n, e, str(hname), h.hex(), bytes(bs).hex()) != 0)
print("ECDSA + RSA vs OpenSSL:", "all passed" if not bad else f"{bad} FAILED"); sys.exit(1 if bad else 0)
