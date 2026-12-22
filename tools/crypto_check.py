#!/usr/bin/env python3
"""Cross-checks crypto/*.c against hashlib/hmac/cryptography. Run after building tools/crypto_t."""
import subprocess, hashlib, hmac, os, sys
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives import serialization, hashes
from cryptography.hazmat.primitives.kdf.hkdf import HKDFExpand
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), "crypto_t")
def run(*a): return subprocess.run([T, *a], capture_output=True, text=True).stdout.split("\n")
bad = 0
def chk(name, ok):
    global bad
    if not ok: print("FAIL", name); bad += 1
for n in (0, 1, 3, 55, 56, 57, 63, 64, 65, 111, 112, 113, 119, 120, 127, 128, 129, 1000, 5000):
    d = os.urandom(n)
    chk(f"sha256 {n}", run("sha256", d.hex())[0] == hashlib.sha256(d).hexdigest())
    chk(f"sha384 {n}", run("sha384", d.hex())[0] == hashlib.sha384(d).hexdigest())
    chk(f"sha512 {n}", run("sha512", d.hex())[0] == hashlib.sha512(d).hexdigest())
for kl, ml in ((16, 10), (32, 100), (64, 3), (100, 200)):
    k, m = os.urandom(kl), os.urandom(ml)
    chk(f"hmac {kl}", run("hmac", k.hex(), m.hex())[0] == hmac.new(k, m, 'sha256').hexdigest())
for pl, al in ((0, 0), (1, 0), (16, 13), (17, 5), (100, 20), (1000, 0), (33, 64), (16384, 5)):
    key, iv, aad, pt = os.urandom(16), os.urandom(12), os.urandom(al), os.urandom(pl)
    o = run("gcm", key.hex(), iv.hex(), aad.hex(), pt.hex())
    ref = AESGCM(key).encrypt(iv, pt, aad or None)
    chk(f"gcm ct pl={pl} al={al}", o[0] == ref[:-16].hex()); chk(f"gcm tag pl={pl} al={al}", o[1] == ref[-16:].hex())
    chk(f"gcm open pl={pl}", o[2] == "1"); chk(f"gcm tamper rejected pl={pl}", o[3] == "-1")
k = "a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4"; u = "e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c"
chk("x25519 rfc7748", run("x25519", k, u)[0] == "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552")
for _ in range(25):
    sk = os.urandom(32); peer = X25519PrivateKey.generate()
    pk = peer.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    me = X25519PrivateKey.from_private_bytes(sk)
    chk("x25519 shared", run("x25519", sk.hex(), pk.hex())[0] == me.exchange(X25519PublicKey.from_public_bytes(pk)).hex())
    chk("x25519 base", run("x25519base", sk.hex())[0] == me.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex())
sec = os.urandom(32); ctx = os.urandom(32); label = "c hs traffic"
for ol in (16, 12, 32, 48):
    info = ol.to_bytes(2, 'big') + bytes([6 + len(label)]) + b"tls13 " + label.encode() + bytes([len(ctx)]) + ctx
    chk(f"hkdf label {ol}", run("hkdflabel", sec.hex(), label, ctx.hex(), str(ol))[0] == HKDFExpand(hashes.SHA256(), ol, info).derive(sec).hex())
print("crypto primitives vs hashlib/hmac/cryptography:", "all passed" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
