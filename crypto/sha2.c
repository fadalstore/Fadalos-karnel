#include <fadal/kernel.h>
#include <fadal/crypto.h>
#include "tables.h"
static inline u32 ror32(u32 x, int n){ return (x >> n) | (x << (32 - n)); }
static inline u64 ror64(u64 x, int n){ return (x >> n) | (x << (64 - n)); }

static void sha256_block(struct sha256 *c, const u8 *p){
    u32 w[64], a, b, cc, d, e, f, g, h;
    for(int i=0;i<16;i++) w[i] = get32(p + 4*i);
    for(int i=16;i<64;i++){
        u32 s0 = ror32(w[i-15],7) ^ ror32(w[i-15],18) ^ (w[i-15] >> 3);
        u32 s1 = ror32(w[i-2],17) ^ ror32(w[i-2],19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a=c->h[0]; b=c->h[1]; cc=c->h[2]; d=c->h[3]; e=c->h[4]; f=c->h[5]; g=c->h[6]; h=c->h[7];
    for(int i=0;i<64;i++){
        u32 t1 = h + (ror32(e,6) ^ ror32(e,11) ^ ror32(e,25)) + ((e & f) ^ (~e & g)) + sha256_k[i] + w[i];
        u32 t2 = (ror32(a,2) ^ ror32(a,13) ^ ror32(a,22)) + ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0]+=a; c->h[1]+=b; c->h[2]+=cc; c->h[3]+=d; c->h[4]+=e; c->h[5]+=f; c->h[6]+=g; c->h[7]+=h;
}
void sha256_init(struct sha256 *c){ memcpy(c->h, sha256_iv, 32); c->len = 0; c->n = 0; }
void sha256_update(struct sha256 *c, const void *d, usize n){
    const u8 *p = d; c->len += n;
    while(n){
        u32 k = 64 - c->n; if(k > n) k = (u32)n;
        memcpy(c->buf + c->n, p, k); c->n += k; p += k; n -= k;
        if(c->n == 64){ sha256_block(c, c->buf); c->n = 0; }
    }
}
void sha256_final(struct sha256 *c, u8 out[32]){
    u64 bits = c->len * 8; u8 pad = 0x80;
    sha256_update(c, &pad, 1); pad = 0;
    while(c->n != 56) sha256_update(c, &pad, 1);
    u8 l[8]; put32(l, (u32)(bits >> 32)); put32(l + 4, (u32)bits);
    sha256_update(c, l, 8);
    for(int i=0;i<8;i++) put32(out + 4*i, c->h[i]);
}
void sha256(const void *d, usize n, u8 out[32]){ struct sha256 c; sha256_init(&c); sha256_update(&c, d, n); sha256_final(&c, out); }

static u64 get64(const u8 *p){ return ((u64)get32(p) << 32) | get32(p + 4); }
static void put64(u8 *p, u64 v){ put32(p, (u32)(v >> 32)); put32(p + 4, (u32)v); }
static void sha512_block(struct sha512 *c, const u8 *p){
    u64 w[80], a, b, cc, d, e, f, g, h;
    for(int i=0;i<16;i++) w[i] = get64(p + 8*i);
    for(int i=16;i<80;i++){
        u64 s0 = ror64(w[i-15],1) ^ ror64(w[i-15],8) ^ (w[i-15] >> 7);
        u64 s1 = ror64(w[i-2],19) ^ ror64(w[i-2],61) ^ (w[i-2] >> 6);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a=c->h[0]; b=c->h[1]; cc=c->h[2]; d=c->h[3]; e=c->h[4]; f=c->h[5]; g=c->h[6]; h=c->h[7];
    for(int i=0;i<80;i++){
        u64 t1 = h + (ror64(e,14) ^ ror64(e,18) ^ ror64(e,41)) + ((e & f) ^ (~e & g)) + sha512_k[i] + w[i];
        u64 t2 = (ror64(a,28) ^ ror64(a,34) ^ ror64(a,39)) + ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0]+=a; c->h[1]+=b; c->h[2]+=cc; c->h[3]+=d; c->h[4]+=e; c->h[5]+=f; c->h[6]+=g; c->h[7]+=h;
}
void sha512_init(struct sha512 *c){ memcpy(c->h, sha512_iv, 64); c->len = 0; c->n = 0; c->is384 = 0; }
void sha384_init(struct sha512 *c){ memcpy(c->h, sha384_iv, 64); c->len = 0; c->n = 0; c->is384 = 1; }
void sha512_update(struct sha512 *c, const void *d, usize n){
    const u8 *p = d; c->len += n;
    while(n){
        u32 k = 128 - c->n; if(k > n) k = (u32)n;
        memcpy(c->buf + c->n, p, k); c->n += k; p += k; n -= k;
        if(c->n == 128){ sha512_block(c, c->buf); c->n = 0; }
    }
}
void sha512_final(struct sha512 *c, u8 *out){
    u64 bits = c->len * 8; u8 pad = 0x80;
    sha512_update(c, &pad, 1); pad = 0;
    while(c->n != 112) sha512_update(c, &pad, 1);
    u8 l[16]; memset(l, 0, 8); put64(l + 8, bits);
    sha512_update(c, l, 16);
    int words = c->is384 ? 6 : 8;
    for(int i=0;i<words;i++) put64(out + 8*i, c->h[i]);
}

void hmac_sha256(const u8 *key, usize kl, const u8 *msg, usize ml, u8 out[32]){
    u8 k[64], ip[64], op[64], inner[32]; struct sha256 c;
    memset(k, 0, 64);
    if(kl > 64) sha256(key, kl, k); else memcpy(k, key, kl);
    for(int i=0;i<64;i++){ ip[i] = k[i] ^ 0x36; op[i] = k[i] ^ 0x5c; }
    sha256_init(&c); sha256_update(&c, ip, 64); sha256_update(&c, msg, ml); sha256_final(&c, inner);
    sha256_init(&c); sha256_update(&c, op, 64); sha256_update(&c, inner, 32); sha256_final(&c, out);
}
void hkdf_extract(const u8 *salt, usize sl, const u8 *ikm, usize il, u8 out[32]){
    static const u8 zeros[32];
    if(!sl){ salt = zeros; sl = 32; }
    hmac_sha256(salt, sl, ikm, il, out);
}
static void hkdf_expand(const u8 prk[32], const u8 *info, usize il, u8 *out, usize ol){
    u8 t[32], buf[32 + 255 + 1]; usize tl = 0, done = 0; u8 ctr = 1;
    while(done < ol){
        memcpy(buf, t, tl); memcpy(buf + tl, info, il); buf[tl + il] = ctr++;
        hmac_sha256(prk, 32, buf, tl + il + 1, t); tl = 32;
        usize k = ol - done < 32 ? ol - done : 32; memcpy(out + done, t, k); done += k;
    }
}
void hkdf_expand_label(const u8 secret[32], const char *label, const u8 *ctx, usize cl, u8 *out, usize ol){
    u8 info[2 + 1 + 6 + 32 + 1 + 64]; usize p = 0, ll = strlen(label);
    info[p++] = (u8)(ol >> 8); info[p++] = (u8)ol;
    info[p++] = (u8)(6 + ll); memcpy(info + p, "tls13 ", 6); p += 6; memcpy(info + p, label, ll); p += ll;
    info[p++] = (u8)cl; if(cl) memcpy(info + p, ctx, cl); p += cl;
    hkdf_expand(secret, info, p, out, ol);
}
