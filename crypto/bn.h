#ifndef CRYPTO_BN_H
#define CRYPTO_BN_H
#include <fadal/types.h>
#define BN_MAX 132                         /* 4224 bits: enough for RSA-4096 */
struct mont { u32 n; u32 m[BN_MAX]; u32 n0; u32 rr[BN_MAX]; u32 one[BN_MAX]; };
void bn_from_be(u32 *r, u32 n, const u8 *b, usize len);     /* little-endian limbs, zero extended */
void bn_to_be(const u32 *a, u32 n, u8 *out);                /* 4n bytes */
int  bn_cmp(const u32 *a, const u32 *b, u32 n);
u32  bn_sub(u32 *r, const u32 *a, const u32 *b, u32 n);
u32  bn_add(u32 *r, const u32 *a, const u32 *b, u32 n);
int  bn_is_zero(const u32 *a, u32 n);
void mont_init(struct mont *c, const u32 *m, u32 n);        /* m odd */
void mont_mul(const struct mont *c, u32 *r, const u32 *a, const u32 *b);
void mont_to(const struct mont *c, u32 *r, const u32 *a);   /* a < m */
void mont_from(const struct mont *c, u32 *r, const u32 *a);
void mont_exp(const struct mont *c, u32 *r, const u32 *a_m, const u8 *e, usize el);   /* r, a_m in Montgomery form */
#endif
