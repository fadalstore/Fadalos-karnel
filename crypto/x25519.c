#include <fadal/kernel.h>
#include <fadal/crypto.h>
/* Curve25519 scalar multiplication, field arithmetic on 16 x 16-bit limbs (public-domain TweetNaCl design). */
typedef s64 gf[16];
static const gf c121665 = {0xDB41, 1};
static void car(gf o){
    for(int i=0;i<16;i++){
        o[i] += (1LL << 16); s64 c = o[i] >> 16;
        o[(i+1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}
static void sel(gf p, gf q, int b){ s64 c = ~(s64)(b - 1); for(int i=0;i<16;i++){ s64 t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; } }
static void pack(u8 *o, const gf n){
    gf m, t; for(int i=0;i<16;i++) t[i] = n[i];
    car(t); car(t); car(t);
    for(int j=0;j<2;j++){
        m[0] = t[0] - 0xffed;
        for(int i=1;i<15;i++){ m[i] = t[i] - 0xffff - ((m[i-1] >> 16) & 1); m[i-1] &= 0xffff; }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1); m[14] &= 0xffff; sel(t, m, 1 - b);
    }
    for(int i=0;i<16;i++){ o[2*i] = (u8)(t[i] & 0xff); o[2*i+1] = (u8)(t[i] >> 8); }
}
static void unpack(gf o, const u8 *n){ for(int i=0;i<16;i++) o[i] = n[2*i] + ((s64)n[2*i+1] << 8); o[15] &= 0x7fff; }
static void fa(gf o, const gf a, const gf b){ for(int i=0;i<16;i++) o[i] = a[i] + b[i]; }
static void fz(gf o, const gf a, const gf b){ for(int i=0;i<16;i++) o[i] = a[i] - b[i]; }
static void fm(gf o, const gf a, const gf b){
    s64 t[31]; for(int i=0;i<31;i++) t[i] = 0;
    for(int i=0;i<16;i++) for(int j=0;j<16;j++) t[i+j] += a[i] * b[j];
    for(int i=0;i<15;i++) t[i] += 38 * t[i+16];
    for(int i=0;i<16;i++) o[i] = t[i];
    car(o); car(o);
}
static void fs(gf o, const gf a){ fm(o, a, a); }
static void finv(gf o, const gf in){
    gf c; for(int a=0;a<16;a++) c[a] = in[a];
    for(int a=253;a>=0;a--){ fs(c, c); if(a != 2 && a != 4) fm(c, c, in); }
    for(int a=0;a<16;a++) o[a] = c[a];
}
int x25519(u8 q[32], const u8 n[32], const u8 p[32]){
    u8 z[32]; s64 x[80]; gf a, b, c, d, e, f;
    for(int i=0;i<31;i++) z[i] = n[i];
    z[31] = (n[31] & 127) | 64; z[0] &= 248;
    unpack(x, p);
    for(int i=0;i<16;i++){ b[i] = x[i]; d[i] = a[i] = c[i] = 0; }
    a[0] = d[0] = 1;
    for(int i=254;i>=0;--i){
        int r = (z[i >> 3] >> (i & 7)) & 1;
        sel(a, b, r); sel(c, d, r);
        fa(e, a, c); fz(a, a, c); fa(c, b, d); fz(b, b, d);
        fs(d, e); fs(f, a); fm(a, c, a); fm(c, b, e);
        fa(e, a, c); fz(a, a, c); fs(b, a); fz(c, d, f);
        fm(a, c, c121665); fa(a, a, d); fm(c, c, a);
        fm(a, d, f); fm(d, b, x); fs(b, e);
        sel(a, b, r); sel(c, d, r);
    }
    for(int i=0;i<16;i++){ x[i+16] = a[i]; x[i+32] = c[i]; x[i+48] = b[i]; x[i+64] = d[i]; }
    finv(x + 32, x + 32); fm(x + 16, x + 16, x + 32); pack(q, x + 16);
    u8 acc = 0; for(int i=0;i<32;i++) acc |= q[i];
    return acc ? 0 : -1;                       /* all-zero output = low-order point */
}
void x25519_base(u8 out[32], const u8 scalar[32]){ u8 base[32] = {9}; x25519(out, scalar, base); }
