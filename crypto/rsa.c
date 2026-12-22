#include <fadal/kernel.h>
#include <fadal/crypto.h>
#include "bn.h"
static usize hlen_of(int h){ return h == HASH_SHA256 ? 32 : h == HASH_SHA384 ? 48 : 64; }
static void do_hash(int h, const u8 *d, usize n, u8 *out){
    if(h == HASH_SHA256){ sha256(d, n, out); return; }
    struct sha512 c; if(h == HASH_SHA384) sha384_init(&c); else sha512_init(&c);
    sha512_update(&c, d, n); sha512_final(&c, out);
}
/* em = sig^e mod n (nl bytes). returns 0 on success */
static int rsa_pub(const u8 *n, usize nl, const u8 *e, usize el, const u8 *sig, usize sl, u8 *em){
    while(nl && !*n){ n++; nl--; }
    while(el && !*e){ e++; el--; }
    if(nl < 64 || nl > 512 || !el || el > 8 || sl != nl || !(n[nl-1] & 1)) return -1;
    u32 N = (u32)((nl + 3) / 4); static struct mont c; u32 m[BN_MAX], s[BN_MAX], sm[BN_MAX], x[BN_MAX];
    bn_from_be(m, N, n, nl); bn_from_be(s, N, sig, sl);
    if(bn_cmp(s, m, N) >= 0) return -1;
    mont_init(&c, m, N); mont_to(&c, sm, s); mont_exp(&c, x, sm, e, el); mont_from(&c, x, x);
    u8 full[BN_MAX * 4]; bn_to_be(x, N, full); memcpy(em, full + (N * 4 - nl), nl);
    return 0;
}
int rsa_pkcs1_verify(const u8 *n, usize nl, const u8 *e, usize el, int hash, const u8 *h, const u8 *sig, usize sl){
    static const u8 p256[] = {0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x01,0x05,0x00,0x04,0x20};
    static const u8 p384[] = {0x30,0x41,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x02,0x05,0x00,0x04,0x30};
    static const u8 p512[] = {0x30,0x51,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x03,0x05,0x00,0x04,0x40};
    const u8 *pre = hash == HASH_SHA256 ? p256 : hash == HASH_SHA384 ? p384 : p512; usize pl = 19, hl = hlen_of(hash);
    static u8 em[512]; while(nl && !*n){ n++; nl--; }
    if(rsa_pub(n, nl, e, el, sig, sl, em)) return -1;
    if(nl < pl + hl + 11 || em[0] != 0 || em[1] != 1) return -1;
    usize t = pl + hl, i = 2;
    while(i < nl - t - 1){ if(em[i] != 0xFF) return -1; i++; }
    if(i < 10 || em[i] != 0 || i + 1 + t != nl) return -1;
    if(memcmp(em + i + 1, pre, pl) || memcmp(em + i + 1 + pl, h, hl)) return -1;
    return 0;
}
static void mgf1(int hash, const u8 *seed, usize sl, u8 *out, usize ol){
    u8 buf[64 + 4], d[64]; usize hl = hlen_of(hash), done = 0; u32 ctr = 0;
    memcpy(buf, seed, sl);
    while(done < ol){ put32(buf + sl, ctr++); do_hash(hash, buf, sl + 4, d); usize k = ol - done < hl ? ol - done : hl; memcpy(out + done, d, k); done += k; }
}
int rsa_pss_verify(const u8 *n, usize nl, const u8 *e, usize el, int hash, const u8 *mhash, const u8 *sig, usize sl){
    static u8 em[512]; usize hl = hlen_of(hash);
    while(nl && !*n){ n++; nl--; }
    if(rsa_pub(n, nl, e, el, sig, sl, em)) return -1;
    int topbits = 0; for(u8 t = n[0]; t; t >>= 1) topbits++;              /* bit length of the top byte */
    usize embits = nl * 8 - (8 - (usize)topbits) - 1, emlen = (embits + 7) / 8;
    const u8 *p = em + (nl - emlen);
    for(const u8 *z = em; z < p; z++) if(*z) return -1;
    if(emlen < hl + 2 || p[emlen-1] != 0xBC) return -1;
    usize dbl = emlen - hl - 1; const u8 *H = p + dbl; static u8 db[512];
    unsigned clear = (unsigned)(8 * emlen - embits);
    if(clear && (p[0] >> (8 - clear))) return -1;
    mgf1(hash, H, hl, db, dbl);
    for(usize i=0;i<dbl;i++) db[i] ^= p[i];
    if(clear) db[0] &= (u8)(0xFF >> clear);
    usize i = 0; while(i < dbl && db[i] == 0) i++;
    if(i >= dbl || db[i] != 1) return -1;
    usize saltl = dbl - i - 1; static u8 mp[8 + 64 + 512]; u8 out[64];
    memset(mp, 0, 8); memcpy(mp + 8, mhash, hl); memcpy(mp + 8 + hl, db + i + 1, saltl);
    do_hash(hash, mp, 8 + hl + saltl, out);
    return memcmp(out, H, hl) ? -1 : 0;
}
