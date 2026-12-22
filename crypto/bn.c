#include <fadal/kernel.h>
#include "bn.h"
void bn_from_be(u32 *r, u32 n, const u8 *b, usize len){
    for(u32 i=0;i<n;i++) r[i] = 0;
    for(usize i=0;i<len;i++){ usize pos = len - 1 - i; if(pos / 4 >= n) continue; r[pos/4] |= (u32)b[i] << (8 * (pos % 4)); }
}
void bn_to_be(const u32 *a, u32 n, u8 *out){
    for(u32 i=0;i<n*4;i++) out[n*4 - 1 - i] = (u8)(a[i/4] >> (8 * (i % 4)));
}
int bn_cmp(const u32 *a, const u32 *b, u32 n){
    for(u32 i=n;i-- > 0;){ if(a[i] != b[i]) return a[i] > b[i] ? 1 : -1; }
    return 0;
}
u32 bn_sub(u32 *r, const u32 *a, const u32 *b, u32 n){
    u64 borrow = 0;
    for(u32 i=0;i<n;i++){ u64 d = (u64)a[i] - b[i] - borrow; r[i] = (u32)d; borrow = (d >> 32) & 1; }
    return (u32)borrow;
}
u32 bn_add(u32 *r, const u32 *a, const u32 *b, u32 n){
    u64 c = 0;
    for(u32 i=0;i<n;i++){ u64 s = (u64)a[i] + b[i] + c; r[i] = (u32)s; c = s >> 32; }
    return (u32)c;
}
int bn_is_zero(const u32 *a, u32 n){ u32 x = 0; for(u32 i=0;i<n;i++) x |= a[i]; return x == 0; }

static void dbl_mod(u32 *x, const u32 *m, u32 n){
    u32 carry = 0;
    for(u32 i=0;i<n;i++){ u32 v = x[i]; x[i] = (v << 1) | carry; carry = v >> 31; }
    if(carry || bn_cmp(x, m, n) >= 0) bn_sub(x, x, m, n);
}
void mont_init(struct mont *c, const u32 *m, u32 n){
    c->n = n; for(u32 i=0;i<n;i++) c->m[i] = m[i];
    u32 inv = m[0];
    for(int i=0;i<5;i++) inv *= 2 - m[0] * inv;
    c->n0 = (u32)(0 - inv);
    u32 x[BN_MAX]; for(u32 i=0;i<n;i++) x[i] = 0; x[0] = 1;
    if(bn_cmp(x, m, n) >= 0) bn_sub(x, x, m, n);
    for(u32 i=0;i<32*n;i++) dbl_mod(x, m, n);
    for(u32 i=0;i<n;i++) c->one[i] = x[i];                 /* R mod m */
    for(u32 i=0;i<32*n;i++) dbl_mod(x, m, n);
    for(u32 i=0;i<n;i++) c->rr[i] = x[i];                  /* R^2 mod m */
}
void mont_mul(const struct mont *c, u32 *r, const u32 *a, const u32 *b){
    u32 n = c->n; u32 t[BN_MAX + 2];
    for(u32 i=0;i<n+2;i++) t[i] = 0;
    for(u32 i=0;i<n;i++){
        u64 carry = 0;
        for(u32 j=0;j<n;j++){ u64 x = (u64)t[j] + (u64)a[j] * b[i] + carry; t[j] = (u32)x; carry = x >> 32; }
        u64 x = (u64)t[n] + carry; t[n] = (u32)x; t[n+1] = (u32)(x >> 32);
        u32 m = t[0] * c->n0;
        carry = ((u64)t[0] + (u64)m * c->m[0]) >> 32;
        for(u32 j=1;j<n;j++){ u64 y = (u64)t[j] + (u64)m * c->m[j] + carry; t[j-1] = (u32)y; carry = y >> 32; }
        x = (u64)t[n] + carry; t[n-1] = (u32)x; t[n] = t[n+1] + (u32)(x >> 32);
    }
    if(t[n] || bn_cmp(t, c->m, n) >= 0) bn_sub(t, t, c->m, n);
    for(u32 i=0;i<n;i++) r[i] = t[i];
}
void mont_to(const struct mont *c, u32 *r, const u32 *a){ mont_mul(c, r, a, c->rr); }
void mont_from(const struct mont *c, u32 *r, const u32 *a){
    u32 one[BN_MAX]; for(u32 i=0;i<c->n;i++) one[i] = 0; one[0] = 1;
    mont_mul(c, r, a, one);
}
void mont_exp(const struct mont *c, u32 *r, const u32 *a_m, const u8 *e, usize el){
    u32 x[BN_MAX], base[BN_MAX]; u32 n = c->n;
    for(u32 i=0;i<n;i++){ x[i] = c->one[i]; base[i] = a_m[i]; }
    for(usize i=0;i<el;i++) for(int bit=7;bit>=0;bit--){
        mont_mul(c, x, x, x);
        if((e[i] >> bit) & 1) mont_mul(c, x, x, base);
    }
    for(u32 i=0;i<n;i++) r[i] = x[i];
}
