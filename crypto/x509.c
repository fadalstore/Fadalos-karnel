#include <fadal/kernel.h>
#include <fadal/crypto.h>
#include "../net/tls/roots.h"
/* Minimal X.509 path validation: DER parsing, RSA/ECDSA signatures, hostname (SAN), validity, CA flag. */
struct tlv { u8 tag; const u8 *v; u32 len; const u8 *raw; u32 rawlen; };
static int tlv_read(const u8 **p, const u8 *end, struct tlv *t){
    const u8 *s = *p; if(s + 2 > end) return -1;
    t->tag = s[0]; u32 l = s[1]; const u8 *q = s + 2;
    if(l & 0x80){
        u32 n = l & 0x7F; if(!n || n > 3 || q + n > end) return -1;
        l = 0; for(u32 i=0;i<n;i++) l = (l << 8) | *q++;
    }
    if(q + l > end) return -1;
    t->v = q; t->len = l; t->raw = s; t->rawlen = (u32)(q + l - s); *p = q + l; return 0;
}
struct cert {
    struct tlv tbs, issuer, subject, spki, sigalg;
    const u8 *sig; u32 siglen; u64 nb, na; int has_bc, is_ca;
    const u8 *san; u32 sanlen;
};
static const u8 O_RSA[]   = {0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x01};
static const u8 O_EC[]    = {0x2A,0x86,0x48,0xCE,0x3D,0x02,0x01};
static const u8 O_P256[]  = {0x2A,0x86,0x48,0xCE,0x3D,0x03,0x01,0x07};
static const u8 O_P384[]  = {0x2B,0x81,0x04,0x00,0x22};
static const u8 O_SHA256RSA[] = {0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x0B};
static const u8 O_SHA384RSA[] = {0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x0C};
static const u8 O_SHA512RSA[] = {0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x0D};
static const u8 O_ECDSA256[]  = {0x2A,0x86,0x48,0xCE,0x3D,0x04,0x03,0x02};
static const u8 O_ECDSA384[]  = {0x2A,0x86,0x48,0xCE,0x3D,0x04,0x03,0x03};
static const u8 O_ECDSA512[]  = {0x2A,0x86,0x48,0xCE,0x3D,0x04,0x03,0x04};
static const u8 O_SAN[] = {0x55,0x1D,0x11};
static const u8 O_BC[]  = {0x55,0x1D,0x13};
#define OIDEQ(t, o) ((t).len == sizeof(o) && !memcmp((t).v, o, sizeof(o)))

static u64 parse_time(const struct tlv *t){
    const u8 *s = t->v; u32 n = t->len; u64 y, off;
    if(t->tag == 0x17 && n >= 12){ y = (u64)(s[0]-'0')*10 + (s[1]-'0'); y += y >= 50 ? 1900 : 2000; off = 2; }
    else if(t->tag == 0x18 && n >= 14){ y = (u64)(s[0]-'0')*1000 + (s[1]-'0')*100 + (s[2]-'0')*10 + (s[3]-'0'); off = 4; }
    else return 0;
    u64 v = y;
    for(int i=0;i<5;i++) v = v * 100 + (u64)(s[off + 2*i] - '0') * 10 + (s[off + 2*i + 1] - '0');
    return v;
}
static int parse_cert(const u8 *der, u32 len, struct cert *c){
    memset(c, 0, sizeof *c);
    const u8 *p = der, *end = der + len; struct tlv cert, t;
    if(tlv_read(&p, end, &cert) || cert.tag != 0x30) return -1;
    p = cert.v; end = cert.v + cert.len;
    if(tlv_read(&p, end, &c->tbs) || c->tbs.tag != 0x30) return -1;
    if(tlv_read(&p, end, &c->sigalg) || c->sigalg.tag != 0x30) return -1;
    if(tlv_read(&p, end, &t) || t.tag != 0x03 || t.len < 2 || t.v[0] != 0) return -1;
    c->sig = t.v + 1; c->siglen = t.len - 1;
    p = c->tbs.v; end = c->tbs.v + c->tbs.len;
    if(tlv_read(&p, end, &t)) return -1;
    if(t.tag == 0xA0 && tlv_read(&p, end, &t)) return -1;            /* version, then serial */
    if(tlv_read(&p, end, &t)) return -1;                              /* signature alg */
    if(tlv_read(&p, end, &c->issuer) || c->issuer.tag != 0x30) return -1;
    if(tlv_read(&p, end, &t) || t.tag != 0x30) return -1;             /* validity */
    { const u8 *q = t.v, *qe = t.v + t.len; struct tlv a, b;
      if(tlv_read(&q, qe, &a) || tlv_read(&q, qe, &b)) return -1;
      c->nb = parse_time(&a); c->na = parse_time(&b); }
    if(tlv_read(&p, end, &c->subject) || c->subject.tag != 0x30) return -1;
    if(tlv_read(&p, end, &c->spki) || c->spki.tag != 0x30) return -1;
    while(p < end){
        if(tlv_read(&p, end, &t)) return -1;
        if(t.tag != 0xA3) continue;
        const u8 *q = t.v, *qe = t.v + t.len; struct tlv seq;
        if(tlv_read(&q, qe, &seq) || seq.tag != 0x30) return -1;
        const u8 *x = seq.v, *xe = seq.v + seq.len;
        while(x < xe){
            struct tlv ext, oid, val;
            if(tlv_read(&x, xe, &ext) || ext.tag != 0x30) return -1;
            const u8 *e = ext.v, *ee = ext.v + ext.len;
            if(tlv_read(&e, ee, &oid) || oid.tag != 0x06) return -1;
            if(e < ee && *e == 0x01 && tlv_read(&e, ee, &val)) return -1;  /* critical flag */
            if(tlv_read(&e, ee, &val) || val.tag != 0x04) return -1;
            if(OIDEQ(oid, O_SAN)){ c->san = val.v; c->sanlen = val.len; }
            else if(OIDEQ(oid, O_BC)){
                c->has_bc = 1; const u8 *b = val.v, *be = val.v + val.len; struct tlv s2, f;
                if(tlv_read(&b, be, &s2) || s2.tag != 0x30) return -1;
                const u8 *bb = s2.v, *bbe = s2.v + s2.len;
                if(bb < bbe && tlv_read(&bb, bbe, &f) == 0 && f.tag == 0x01 && f.len == 1) c->is_ca = f.v[0] != 0;
            }
        }
    }
    return 0;
}
static int key_from_spki(const u8 *spki, u32 len, struct x509_key *k){
    const u8 *p = spki, *end = spki + len; struct tlv seq, alg, oid, bits;
    memset(k, 0, sizeof *k);
    if(tlv_read(&p, end, &seq) || seq.tag != 0x30) return -1;
    p = seq.v; end = seq.v + seq.len;
    if(tlv_read(&p, end, &alg) || alg.tag != 0x30 || tlv_read(&p, end, &bits) || bits.tag != 0x03 || bits.len < 2 || bits.v[0]) return -1;
    const u8 *a = alg.v, *ae = alg.v + alg.len;
    if(tlv_read(&a, ae, &oid) || oid.tag != 0x06) return -1;
    if(OIDEQ(oid, O_RSA)){
        const u8 *q = bits.v + 1, *qe = bits.v + bits.len; struct tlv s, n, e;
        if(tlv_read(&q, qe, &s) || s.tag != 0x30) return -1;
        const u8 *r = s.v, *re = s.v + s.len;
        if(tlv_read(&r, re, &n) || n.tag != 0x02 || tlv_read(&r, re, &e) || e.tag != 0x02) return -1;
        k->type = 1; k->n = n.v; k->nl = n.len; k->e = e.v; k->el = e.len; return 0;
    }
    if(OIDEQ(oid, O_EC)){
        struct tlv cv; if(tlv_read(&a, ae, &cv) || cv.tag != 0x06) return -1;
        k->type = 2; k->curve = OIDEQ(cv, O_P256) ? CURVE_P256 : OIDEQ(cv, O_P384) ? CURVE_P384 : 0;
        if(!k->curve) return -1;
        k->q = bits.v + 1; k->ql = bits.len - 1; return 0;
    }
    return -1;
}
static int hash_msg(int h, const u8 *d, usize n, u8 *out){
    if(h == HASH_SHA256){ sha256(d, n, out); return 32; }
    struct sha512 c; if(h == HASH_SHA384) sha384_init(&c); else sha512_init(&c);
    sha512_update(&c, d, n); sha512_final(&c, out); return h == HASH_SHA384 ? 48 : 64;
}
static int verify_cert_sig(const struct cert *c, const u8 *spki, u32 spkilen){
    struct x509_key k; if(key_from_spki(spki, spkilen, &k)) return -3;      /* unsupported key type (e.g. P-521) */
    struct tlv oid; const u8 *p = c->sigalg.v, *e = c->sigalg.v + c->sigalg.len;
    if(tlv_read(&p, e, &oid) || oid.tag != 0x06) return -1;
    u8 h[64]; int hl, alg;
    if(OIDEQ(oid, O_SHA256RSA)) alg = HASH_SHA256; else if(OIDEQ(oid, O_SHA384RSA)) alg = HASH_SHA384;
    else if(OIDEQ(oid, O_SHA512RSA)) alg = HASH_SHA512; else if(OIDEQ(oid, O_ECDSA256)) alg = HASH_SHA256;
    else if(OIDEQ(oid, O_ECDSA384)) alg = HASH_SHA384; else if(OIDEQ(oid, O_ECDSA512)) alg = HASH_SHA512;
    else return -3;                                   /* unsupported algorithm (e.g. SHA-1) */
    hl = hash_msg(alg, c->tbs.raw, c->tbs.rawlen, h);
    int rsa = OIDEQ(oid, O_SHA256RSA) || OIDEQ(oid, O_SHA384RSA) || OIDEQ(oid, O_SHA512RSA);
    if(rsa){ if(k.type != 1) return -1; return rsa_pkcs1_verify(k.n, k.nl, k.e, k.el, alg, h, c->sig, c->siglen); }
    if(k.type != 2) return -1;
    return ecdsa_verify(k.curve, k.q, k.ql, h, (usize)hl, c->sig, c->siglen);
}

/* ---------- trust anchors ---------- */
#define MAX_ANCHORS 16
static struct { const u8 *subj; u32 slen; const u8 *spki; u32 plen; } extra[MAX_ANCHORS];
static int nextra, builtin_on = 1;
void x509_trust_clear(void){ nextra = 0; builtin_on = 0; }
int x509_trust_add_cert(const u8 *der, u32 len){
    struct cert c; if(nextra >= MAX_ANCHORS || parse_cert(der, len, &c)) return -1;
    extra[nextra].subj = c.subject.raw; extra[nextra].slen = c.subject.rawlen;
    extra[nextra].spki = c.spki.raw; extra[nextra].plen = c.spki.rawlen; nextra++; return 0;
}
static int try_anchor(const struct cert *c){
    if(builtin_on) for(int i=0;i<NBUILTIN_ROOTS;i++)
        if(builtin_roots[i].slen == c->issuer.rawlen && !memcmp(builtin_roots[i].subj, c->issuer.raw, c->issuer.rawlen)
           && verify_cert_sig(c, builtin_roots[i].spki, builtin_roots[i].plen) == 0) return 0;
    for(int i=0;i<nextra;i++)
        if(extra[i].slen == c->issuer.rawlen && !memcmp(extra[i].subj, c->issuer.raw, c->issuer.rawlen)
           && verify_cert_sig(c, extra[i].spki, extra[i].plen) == 0) return 0;
    return -1;
}
static int is_anchor(const struct cert *c){          /* a self-delivered root that we already trust */
    if(builtin_on) for(int i=0;i<NBUILTIN_ROOTS;i++)
        if(builtin_roots[i].plen == c->spki.rawlen && !memcmp(builtin_roots[i].spki, c->spki.raw, c->spki.rawlen)
           && builtin_roots[i].slen == c->subject.rawlen && !memcmp(builtin_roots[i].subj, c->subject.raw, c->subject.rawlen)) return 1;
    for(int i=0;i<nextra;i++)
        if(extra[i].plen == c->spki.rawlen && !memcmp(extra[i].spki, c->spki.raw, c->spki.rawlen)) return 1;
    return 0;
}

/* ---------- hostname ---------- */
static int lc(int c){ return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int name_match(const u8 *pat, u32 pl, const char *host){
    u32 hl = (u32)strlen(host);
    if(pl > 2 && pat[0] == '*' && pat[1] == '.'){
        const char *dot = strchr(host, '.'); if(!dot || dot == host) return 0;
        u32 rest = hl - (u32)(dot + 1 - host);
        if(rest != pl - 2) return 0;
        for(u32 i=0;i<rest;i++) if(lc(dot[1 + i]) != lc(pat[2 + i])) return 0;
        return 1;
    }
    if(pl != hl) return 0;
    for(u32 i=0;i<pl;i++) if(lc(pat[i]) != lc((u8)host[i])) return 0;
    return 1;
}
static int host_ok(const struct cert *c, const char *host){
    if(!c->san) return 0;
    const u8 *p = c->san, *end = c->san + c->sanlen; struct tlv seq, n;
    if(tlv_read(&p, end, &seq) || seq.tag != 0x30) return 0;
    const u8 *q = seq.v, *qe = seq.v + seq.len;
    while(q < qe){ if(tlv_read(&q, qe, &n)) return 0; if(n.tag == 0x82 && name_match(n.v, n.len, host)) return 1; }
    return 0;
}
static void seterr(char *e, usize n, const char *m){ if(e && n) kstrlcpy(e, m, n); }

int x509_verify_chain(const u8 *const *der, const u32 *len, int count, const char *host, u64 now, char *err, usize errsz, struct x509_key *leaf){
    static struct cert certs[8];
    if(count < 1 || count > 8){ seterr(err, errsz, "bad certificate count"); return -1; }
    for(int i=0;i<count;i++) if(parse_cert(der[i], len[i], &certs[i])){ seterr(err, errsz, "malformed certificate"); return -1; }
    if(!host_ok(&certs[0], host)){ seterr(err, errsz, "certificate does not match host name"); return -1; }
    if(now > 20240000000000ull)                      /* RTC looks sane: enforce validity */
        for(int i=0;i<count;i++) if(certs[i].nb > now || certs[i].na < now){ seterr(err, errsz, "certificate expired or not yet valid"); return -1; }
    int cur = 0, used[8] = {0};
    for(int depth=0; depth<7; depth++){
        const struct cert *c = &certs[cur];
        if(is_anchor(c)) goto ok;
        if(try_anchor(c) == 0) goto ok;
        int next = -1;
        for(int j=0;j<count;j++){
            if(j == cur || used[j]) continue;
            if(certs[j].subject.rawlen != c->issuer.rawlen || memcmp(certs[j].subject.raw, c->issuer.raw, c->issuer.rawlen)) continue;
            if(!certs[j].is_ca){ continue; }
            if(verify_cert_sig(c, certs[j].spki.raw, certs[j].spki.rawlen) == 0){ next = j; break; }
        }
        if(next < 0){ seterr(err, errsz, "certificate chain not trusted (unknown issuer)"); return -1; }
        used[cur] = 1; cur = next;
    }
    seterr(err, errsz, "certificate chain too long"); return -1;
ok:
    if(leaf && key_from_spki(certs[0].spki.raw, certs[0].spki.rawlen, leaf)){ seterr(err, errsz, "unsupported server key type"); return -1; }
    return 0;
}
int x509_verify_sig_scheme(const struct x509_key *k, u16 scheme, const u8 *msg, usize ml, const u8 *sig, usize sl){
    u8 h[64];
    if(scheme == 0x0804 || scheme == 0x0805){
        if(k->type != 1) return -1;
        int alg = scheme == 0x0804 ? HASH_SHA256 : HASH_SHA384; hash_msg(alg, msg, ml, h);
        return rsa_pss_verify(k->n, k->nl, k->e, k->el, alg, h, sig, sl);
    }
    if(scheme == 0x0403 || scheme == 0x0503){
        int cv = scheme == 0x0403 ? CURVE_P256 : CURVE_P384;
        if(k->type != 2 || k->curve != cv) return -1;
        int alg = scheme == 0x0403 ? HASH_SHA256 : HASH_SHA384; int hl = hash_msg(alg, msg, ml, h);
        return ecdsa_verify(cv, k->q, k->ql, h, (usize)hl, sig, sl);
    }
    return -1;
}
#ifdef HOST_TEST
int x509_selfsig_test(const u8 *der, u32 len){ struct cert c; if(parse_cert(der, len, &c)) return -2; int r = verify_cert_sig(&c, c.spki.raw, c.spki.rawlen); return r == -3 ? -2 : r; }
#endif
