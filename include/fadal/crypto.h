#ifndef FADAL_CRYPTO_H
#define FADAL_CRYPTO_H
#include <fadal/types.h>
struct sha256 { u32 h[8]; u8 buf[64]; u64 len; u32 n; };
void sha256_init(struct sha256 *c);
void sha256_update(struct sha256 *c, const void *d, usize n);
void sha256_final(struct sha256 *c, u8 out[32]);
void sha256(const void *d, usize n, u8 out[32]);
struct sha512 { u64 h[8]; u8 buf[128]; u64 len; u32 n; int is384; };
void sha384_init(struct sha512 *c);
void sha512_init(struct sha512 *c);
void sha512_update(struct sha512 *c, const void *d, usize n);
void sha512_final(struct sha512 *c, u8 *out);          /* 48 bytes for sha384, 64 for sha512 */
void hmac_sha256(const u8 *key, usize kl, const u8 *msg, usize ml, u8 out[32]);
void hkdf_extract(const u8 *salt, usize sl, const u8 *ikm, usize il, u8 out[32]);
void hkdf_expand_label(const u8 secret[32], const char *label, const u8 *ctx, usize cl, u8 *out, usize ol);

struct gcm { u32 rk[44]; u64 hh, hl; };
void gcm_init(struct gcm *g, const u8 key[16]);
void gcm_seal(const struct gcm *g, const u8 iv[12], const u8 *aad, usize al, const u8 *pt, usize n, u8 *ct, u8 tag[16]);
int  gcm_open(const struct gcm *g, const u8 iv[12], const u8 *aad, usize al, const u8 *ct, usize n, const u8 tag[16], u8 *pt);

int  x25519(u8 out[32], const u8 scalar[32], const u8 point[32]);
void x25519_base(u8 out[32], const u8 scalar[32]);

int  virtio_rng_init(void);
int  virtio_rng_read(u8 *out, u32 n);
void random_bytes(void *p, usize n);
void entropy_add(const void *p, usize n);
u64  rtc_now(void);                                     /* UTC as YYYYMMDDHHMMSS, 0 if unknown */

/* big numbers / public key crypto / X.509 */
int  rsa_pkcs1_verify(const u8 *n, usize nl, const u8 *e, usize el, int hash, const u8 *h, const u8 *sig, usize sl);
int  rsa_pss_verify(const u8 *n, usize nl, const u8 *e, usize el, int hash, const u8 *mhash, const u8 *sig, usize sl);
int  ecdsa_verify(int curve, const u8 *q, usize ql, const u8 *hash, usize hl, const u8 *sig_der, usize sl);
#define HASH_SHA256 1
#define HASH_SHA384 2
#define HASH_SHA512 3
#define CURVE_P256 1
#define CURVE_P384 2

/* X.509 chain verification */
struct x509_key { int type; const u8 *n, *e, *q; usize nl, el, ql; int curve; };   /* type 1 = RSA, 2 = EC */
int  x509_verify_chain(const u8 *const *der, const u32 *len, int count, const char *host, u64 now, char *err, usize errsz, struct x509_key *leaf);
int  x509_verify_sig_scheme(const struct x509_key *k, u16 scheme, const u8 *msg, usize ml, const u8 *sig, usize sl);
void x509_trust_clear(void);                            /* tests: drop built-in anchors */
int  x509_trust_add_cert(const u8 *der, u32 len);       /* adds a self-signed/CA cert as anchor */
#endif
