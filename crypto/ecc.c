#include <fadal/kernel.h>
#include <fadal/crypto.h>
#include "bn.h"
#include "curves.h"
/* ECDSA verification for NIST P-256 / P-384 (a = -3), Jacobian coordinates in the Montgomery domain. */
struct curve { u32 n; const u32 *p, *order, *b, *gx, *gy; struct mont fp, fn; u32 gxm[12], gym[12], bm[12]; int ready; };
struct pt { u32 x[12], y[12], z[12]; };
static struct curve curves[3];
static struct curve *get_curve(int id){
    if(id != CURVE_P256 && id != CURVE_P384) return NULL;
    struct curve *c = &curves[id];
    if(!c->ready){
        if(id == CURVE_P256){ c->n = 8; c->p = p256_p; c->order = p256_n; c->b = p256_b; c->gx = p256_gx; c->gy = p256_gy; }
        else { c->n = 12; c->p = p384_p; c->order = p384_n; c->b = p384_b; c->gx = p384_gx; c->gy = p384_gy; }
        mont_init(&c->fp, c->p, c->n); mont_init(&c->fn, c->order, c->n);
        mont_to(&c->fp, c->gxm, c->gx); mont_to(&c->fp, c->gym, c->gy); mont_to(&c->fp, c->bm, c->b);
        c->ready = 1;
    }
    return c;
}
static void fadd(const struct curve *c, u32 *r, const u32 *a, const u32 *b){
    u32 carry = bn_add(r, a, b, c->n); if(carry || bn_cmp(r, c->p, c->n) >= 0) bn_sub(r, r, c->p, c->n);
}
static void fsub(const struct curve *c, u32 *r, const u32 *a, const u32 *b){
    u32 borrow = bn_sub(r, a, b, c->n); if(borrow) bn_add(r, r, c->p, c->n);
}
#define fmul(c, r, a, b) mont_mul(&(c)->fp, r, a, b)
static int is_inf(const struct curve *c, const struct pt *p){ return bn_is_zero(p->z, c->n); }
static void set_inf(const struct curve *c, struct pt *p){ for(u32 i=0;i<12;i++){ p->x[i] = 0; p->y[i] = 0; p->z[i] = 0; } p->x[0] = 0; (void)c; }
static void pdbl(const struct curve *c, struct pt *r, const struct pt *p){
    if(is_inf(c, p)){ *r = *p; return; }
    u32 delta[12], gamma[12], beta[12], alpha[12], t1[12], t2[12]; struct pt o;
    fmul(c, delta, p->z, p->z); fmul(c, gamma, p->y, p->y); fmul(c, beta, p->x, gamma);
    fsub(c, t1, p->x, delta); fadd(c, t2, p->x, delta); fmul(c, alpha, t1, t2);
    fadd(c, t1, alpha, alpha); fadd(c, alpha, t1, alpha);
    fmul(c, t1, alpha, alpha); fadd(c, t2, beta, beta); fadd(c, t2, t2, t2); fadd(c, t2, t2, t2);
    fsub(c, o.x, t1, t2);
    fadd(c, t1, p->y, p->z); fmul(c, t1, t1, t1); fsub(c, t1, t1, gamma); fsub(c, o.z, t1, delta);
    fadd(c, t1, beta, beta); fadd(c, t1, t1, t1); fsub(c, t1, t1, o.x); fmul(c, t1, alpha, t1);
    fmul(c, t2, gamma, gamma); fadd(c, t2, t2, t2); fadd(c, t2, t2, t2); fadd(c, t2, t2, t2);
    fsub(c, o.y, t1, t2);
    *r = o;
}
static void padd(const struct curve *c, struct pt *r, const struct pt *p, const struct pt *q){
    if(is_inf(c, p)){ *r = *q; return; }
    if(is_inf(c, q)){ *r = *p; return; }
    u32 z1z1[12], z2z2[12], u1[12], u2[12], s1[12], s2[12], h[12], rr[12], h2[12], h3[12], v[12], t[12]; struct pt o;
    fmul(c, z1z1, p->z, p->z); fmul(c, z2z2, q->z, q->z);
    fmul(c, u1, p->x, z2z2); fmul(c, u2, q->x, z1z1);
    fmul(c, t, q->z, z2z2); fmul(c, s1, p->y, t);
    fmul(c, t, p->z, z1z1); fmul(c, s2, q->y, t);
    if(!bn_cmp(u1, u2, c->n)){
        if(!bn_cmp(s1, s2, c->n)){ pdbl(c, r, p); return; }
        set_inf(c, r); return;
    }
    fsub(c, h, u2, u1); fsub(c, rr, s2, s1);
    fmul(c, h2, h, h); fmul(c, h3, h, h2); fmul(c, v, u1, h2);
    fmul(c, t, rr, rr); fsub(c, t, t, h3); fsub(c, t, t, v); fsub(c, o.x, t, v);
    fsub(c, t, v, o.x); fmul(c, t, rr, t); fmul(c, h2, s1, h3); fsub(c, o.y, t, h2);
    fmul(c, t, p->z, q->z); fmul(c, o.z, t, h);
    *r = o;
}
static void pmul(const struct curve *c, struct pt *r, const u8 *k, usize kl, const struct pt *p){
    struct pt acc; set_inf(c, &acc);
    for(usize i=0;i<kl;i++) for(int bit=7;bit>=0;bit--){
        pdbl(c, &acc, &acc);
        if((k[i] >> bit) & 1) padd(c, &acc, &acc, p);
    }
    *r = acc;
}
/* DER: SEQUENCE { INTEGER r, INTEGER s } */
static int der_int(const u8 **p, const u8 *end, const u8 **v, usize *l){
    if(*p + 2 > end || **p != 0x02) return -1;
    usize len = (*p)[1]; *p += 2;
    if(len & 0x80 || *p + len > end || !len) return -1;
    *v = *p; *l = len; *p += len;
    while(*l > 1 && **v == 0){ (*v)++; (*l)--; }
    return 0;
}
int ecdsa_verify(int curve, const u8 *q, usize ql, const u8 *hash, usize hl, const u8 *sig, usize sl){
    struct curve *c = get_curve(curve); if(!c) return -1;
    u32 N = c->n; usize nb = N * 4;
    if(ql != 1 + 2*nb || q[0] != 4) return -1;
    const u8 *p = sig, *end = sig + sl, *rv, *sv; usize rl, sl2;
    if(sl < 8 || *p++ != 0x30) return -1;
    usize seql = *p++; if(seql & 0x80){ if(seql != 0x81 || p >= end) return -1; seql = *p++; }
    if(p + seql != end) return -1;
    if(der_int(&p, end, &rv, &rl) || der_int(&p, end, &sv, &sl2) || p != end || rl > nb || sl2 > nb) return -1;
    u32 r[12], s[12], z[12], qx[12], qy[12];
    bn_from_be(r, N, rv, rl); bn_from_be(s, N, sv, sl2);
    if(bn_is_zero(r, N) || bn_is_zero(s, N) || bn_cmp(r, c->order, N) >= 0 || bn_cmp(s, c->order, N) >= 0) return -1;
    bn_from_be(z, N, hash, hl < nb ? hl : nb);
    if(bn_cmp(z, c->order, N) >= 0) bn_sub(z, z, c->order, N);
    bn_from_be(qx, N, q + 1, nb); bn_from_be(qy, N, q + 1 + nb, nb);
    if(bn_cmp(qx, c->p, N) >= 0 || bn_cmp(qy, c->p, N) >= 0) return -1;
    struct pt Q, G, P1, P2, S; u32 t1[12], t2[12];
    mont_to(&c->fp, Q.x, qx); mont_to(&c->fp, Q.y, qy); for(u32 i=0;i<12;i++) Q.z[i] = 0;
    for(u32 i=0;i<N;i++) Q.z[i] = c->fp.one[i];
    /* on-curve check: y^2 == x^3 - 3x + b */
    fmul(c, t1, Q.y, Q.y); fmul(c, t2, Q.x, Q.x); fmul(c, t2, t2, Q.x);
    u32 t3[12]; fadd(c, t3, Q.x, Q.x); fadd(c, t3, t3, Q.x); fsub(c, t2, t2, t3); fadd(c, t2, t2, c->bm);
    if(bn_cmp(t1, t2, N)) return -1;
    for(u32 i=0;i<12;i++){ G.x[i] = c->gxm[i]; G.y[i] = c->gym[i]; G.z[i] = 0; }
    for(u32 i=0;i<N;i++) G.z[i] = c->fp.one[i];
    /* w = s^-1 mod n ; u1 = z*w ; u2 = r*w */
    u32 sm[12], wm[12], zm[12], rm[12], u1[12], u2[12], nm2[12];
    for(u32 i=0;i<N;i++) nm2[i] = c->order[i];
    nm2[0] -= 2;
    u8 e[48]; bn_to_be(nm2, N, e);
    mont_to(&c->fn, sm, s); mont_exp(&c->fn, wm, sm, e, nb);
    mont_to(&c->fn, zm, z); mont_mul(&c->fn, u1, zm, wm); mont_from(&c->fn, u1, u1);
    mont_to(&c->fn, rm, r); mont_mul(&c->fn, u2, rm, wm); mont_from(&c->fn, u2, u2);
    u8 k1[48], k2[48]; bn_to_be(u1, N, k1); bn_to_be(u2, N, k2);
    pmul(c, &P1, k1, nb, &G); pmul(c, &P2, k2, nb, &Q); padd(c, &S, &P1, &P2);
    if(is_inf(c, &S)) return -1;
    u32 pm2[12], zi[12], zi2[12], xa[12]; for(u32 i=0;i<N;i++) pm2[i] = c->p[i];
    pm2[0] -= 2; bn_to_be(pm2, N, e);
    mont_exp(&c->fp, zi, S.z, e, nb); fmul(c, zi2, zi, zi); fmul(c, xa, S.x, zi2);
    mont_from(&c->fp, xa, xa);
    if(bn_cmp(xa, c->order, N) >= 0) bn_sub(xa, xa, c->order, N);
    return bn_cmp(xa, r, N) == 0 ? 0 : -1;
}
