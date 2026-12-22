#include <fadal/kernel.h>
#include <fadal/crypto.h>
#include "tables.h"
static u8 xt(u8 a){ return (u8)((a << 1) ^ ((a & 0x80) ? 0x1B : 0)); }
static void expand(u32 rk[44], const u8 key[16]){
    static const u8 rcon[10] = {1,2,4,8,16,32,64,128,0x1B,0x36};
    for(int i=0;i<4;i++) rk[i] = get32(key + 4*i);
    for(int i=4;i<44;i++){
        u32 t = rk[i-1];
        if(i % 4 == 0){
            t = (t << 8) | (t >> 24);
            t = ((u32)aes_sbox[t >> 24] << 24) | ((u32)aes_sbox[(t >> 16) & 255] << 16) | ((u32)aes_sbox[(t >> 8) & 255] << 8) | aes_sbox[t & 255];
            t ^= (u32)rcon[i/4 - 1] << 24;
        }
        rk[i] = rk[i-4] ^ t;
    }
}
static void encrypt_block(const u32 rk[44], const u8 in[16], u8 out[16]){
    u8 s[16];
    for(int i=0;i<16;i++) s[i] = in[i] ^ (u8)(rk[i/4] >> (24 - 8*(i%4)));
    for(int r=1;r<=10;r++){
        u8 t[16];
        for(int i=0;i<16;i++) t[i] = aes_sbox[s[i]];
        u8 u[16];                                              /* ShiftRows */
        for(int c=0;c<4;c++) for(int row=0;row<4;row++) u[4*c + row] = t[4*((c + row) % 4) + row];
        if(r < 10){
            for(int c=0;c<4;c++){
                u8 *a = u + 4*c, a0 = a[0], a1 = a[1], a2 = a[2], a3 = a[3];
                s[4*c+0] = xt(a0) ^ (xt(a1) ^ a1) ^ a2 ^ a3;
                s[4*c+1] = a0 ^ xt(a1) ^ (xt(a2) ^ a2) ^ a3;
                s[4*c+2] = a0 ^ a1 ^ xt(a2) ^ (xt(a3) ^ a3);
                s[4*c+3] = (xt(a0) ^ a0) ^ a1 ^ a2 ^ xt(a3);
            }
        } else memcpy(s, u, 16);
        for(int i=0;i<16;i++) s[i] ^= (u8)(rk[4*r + i/4] >> (24 - 8*(i%4)));
    }
    memcpy(out, s, 16);
}
void gcm_init(struct gcm *g, const u8 key[16]){
    u8 z[16] = {0}, h[16];
    expand(g->rk, key); encrypt_block(g->rk, z, h);
    g->hh = ((u64)get32(h) << 32) | get32(h + 4); g->hl = ((u64)get32(h + 8) << 32) | get32(h + 12);
}
static void ghash_mul(const struct gcm *g, u64 *xh, u64 *xl){
    u64 zh = 0, zl = 0, vh = g->hh, vl = g->hl;
    for(int i=0;i<128;i++){
        u64 bit = i < 64 ? (*xh >> (63 - i)) & 1 : (*xl >> (127 - i)) & 1;
        if(bit){ zh ^= vh; zl ^= vl; }
        u64 lsb = vl & 1;
        vl = (vl >> 1) | (vh << 63); vh >>= 1;
        if(lsb) vh ^= 0xE100000000000000ull;
    }
    *xh = zh; *xl = zl;
}
static void ghash_blk(const struct gcm *g, u64 *yh, u64 *yl, const u8 *b){
    *yh ^= ((u64)get32(b) << 32) | get32(b + 4); *yl ^= ((u64)get32(b + 8) << 32) | get32(b + 12);
    ghash_mul(g, yh, yl);
}
static void ghash_data(const struct gcm *g, u64 *yh, u64 *yl, const u8 *d, usize n){
    while(n >= 16){ ghash_blk(g, yh, yl, d); d += 16; n -= 16; }
    if(n){ u8 t[16] = {0}; memcpy(t, d, n); ghash_blk(g, yh, yl, t); }
}
static void ctr_xor(const struct gcm *g, const u8 iv[12], u32 ctr0, const u8 *in, u8 *out, usize n){
    u8 cb[16], ks[16]; u32 ctr = ctr0; memcpy(cb, iv, 12);
    for(usize off = 0; off < n; off += 16, ctr++){
        put32(cb + 12, ctr); encrypt_block(g->rk, cb, ks);
        usize k = n - off < 16 ? n - off : 16;
        for(usize i=0;i<k;i++) out[off + i] = in[off + i] ^ ks[i];
    }
}
static void tagcalc(const struct gcm *g, const u8 iv[12], const u8 *aad, usize al, const u8 *ct, usize n, u8 tag[16]){
    u64 yh = 0, yl = 0; u8 len[16], cb[16], ek[16];
    ghash_data(g, &yh, &yl, aad, al); ghash_data(g, &yh, &yl, ct, n);
    put32(len, (u32)((u64)al * 8 >> 32)); put32(len + 4, (u32)((u64)al * 8)); put32(len + 8, (u32)((u64)n * 8 >> 32)); put32(len + 12, (u32)((u64)n * 8));
    ghash_blk(g, &yh, &yl, len);
    memcpy(cb, iv, 12); put32(cb + 12, 1); encrypt_block(g->rk, cb, ek);
    put32(tag, (u32)(yh >> 32)); put32(tag + 4, (u32)yh); put32(tag + 8, (u32)(yl >> 32)); put32(tag + 12, (u32)yl);
    for(int i=0;i<16;i++) tag[i] ^= ek[i];
}
void gcm_seal(const struct gcm *g, const u8 iv[12], const u8 *aad, usize al, const u8 *pt, usize n, u8 *ct, u8 tag[16]){
    ctr_xor(g, iv, 2, pt, ct, n); tagcalc(g, iv, aad, al, ct, n, tag);
}
int gcm_open(const struct gcm *g, const u8 iv[12], const u8 *aad, usize al, const u8 *ct, usize n, const u8 tag[16], u8 *pt){
    u8 t[16]; tagcalc(g, iv, aad, al, ct, n, t);
    u8 d = 0; for(int i=0;i<16;i++) d |= t[i] ^ tag[i];
    if(d) return -1;
    ctr_xor(g, iv, 2, ct, pt, n); return 0;
}
