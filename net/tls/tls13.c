#include <fadal/kernel.h>
#include <fadal/crypto.h>
#include <fadal/netstack.h>
#include <fadal/tls.h>

#define MAXREC (16384 + 256)
struct tls {
    int tcp, active, enc_r, enc_w, eof, failed;
    struct gcm wk, rk; u8 wiv[12], riv[12]; u64 wseq, rseq; u8 wsec[32], rsec[32];
    struct sha256 th;
    u8 rbuf[5 + MAXREC];
    u8 plain[MAXREC]; u32 pn, po;
    u8 hs[32768]; u32 hsn, hso;
};
static struct tls S;
static char tls_err[220];
static char rec_trace[160]; static u32 rec_count, rec_bytes;
static void trace_rec(u8 type, u32 n){
    rec_count++; rec_bytes += n;
    char t[24]; ksnprintf(t, sizeof t, "%u:%u ", type, n);
    usize l = strlen(rec_trace);
    if(l + strlen(t) + 1 < sizeof rec_trace) kstrlcpy(rec_trace + l, t, sizeof rec_trace - l);
}
static void lasterr(const char *m){ kstrlcpy(tls_err, m, sizeof tls_err); }
void tls_last_error(char *out, usize n){ kstrlcpy(out, tls_err, n); }

static int fail(char *err, usize n, const char *m){ if(err && n) kstrlcpy(err, m, n); return -1; }
static int rd_exact(struct tls *t, u8 *buf, u32 n, u32 timeout){
    u32 got = 0;
    while(got < n){
        int r = tcp_recv(t->tcp, buf + got, n - got, timeout);
        if(r == 0){
            char m[220]; ksnprintf(m, sizeof m, "server closed the connection (FIN) mid-record. got %u records, %u bytes; records type:len = %s", rec_count, rec_bytes, rec_trace);
            lasterr(m); return -1;
        }
        if(r == -2) return -2;
        if(r < 0){ lasterr("TCP connection reset by server (RST) during TLS"); return -1; }
        got += (u32)r;
    }
    return 0;
}
static void nonce(u8 out[12], const u8 iv[12], u64 seq){
    memcpy(out, iv, 12);
    for(int i=0;i<8;i++) out[11 - i] ^= (u8)(seq >> (8 * i));
}
static void set_keys(struct gcm *g, u8 iv[12], const u8 secret[32]){
    u8 key[16]; hkdf_expand_label(secret, "key", NULL, 0, key, 16); hkdf_expand_label(secret, "iv", NULL, 0, iv, 12); gcm_init(g, key);
}
static int send_raw(struct tls *t, u8 type, const u8 *d, u32 n){
    static u8 rec[5 + MAXREC];
    if(n > 16384) return -1;
    if(!t->enc_w){
        rec[0] = type; put16(rec + 1, 0x0303); put16(rec + 3, (u16)n); memcpy(rec + 5, d, n);
        return tcp_send(t->tcp, rec, 5 + n);
    }
    static u8 inner[16384 + 1];
    memcpy(inner, d, n); inner[n] = type;
    rec[0] = 23; put16(rec + 1, 0x0303); put16(rec + 3, (u16)(n + 1 + 16));
    u8 nc[12]; nonce(nc, t->wiv, t->wseq++);
    gcm_seal(&t->wk, nc, rec, 5, inner, n + 1, rec + 5, rec + 5 + n + 1);
    return tcp_send(t->tcp, rec, 5 + n + 1 + 16);
}
/* returns 0 and the (decrypted) record via the out parameters */
static int read_record(struct tls *t, u8 *type, u8 **body, u32 *len, u32 timeout){
    for(;;){
        int r = rd_exact(t, t->rbuf, 5, timeout); if(r) return r;
        u32 n = get16(t->rbuf + 3);
        if(n > MAXREC || n == 0){ lasterr("TLS record has an invalid length"); return -1; }
        trace_rec(t->rbuf[0], n);
        r = rd_exact(t, t->rbuf + 5, n, 10000); if(r) return r == -2 ? -1 : r;
        if(t->rbuf[0] == 20 && n == 1) continue;                      /* middlebox-compat ChangeCipherSpec */
        if(!t->enc_r || t->rbuf[0] != 23){ *type = t->rbuf[0]; *body = t->rbuf + 5; *len = n; return 0; }
        if(n < 17){ lasterr("TLS encrypted record too short"); return -1; }
        u8 nc[12]; nonce(nc, t->riv, t->rseq);
        if(gcm_open(&t->rk, nc, t->rbuf, 5, t->rbuf + 5, n - 16, t->rbuf + 5 + n - 16, t->rbuf + 5)){ lasterr("TLS record failed authentication (AES-GCM tag mismatch)"); return -1; }
        t->rseq++;
        u32 m = n - 16; while(m && t->rbuf[5 + m - 1] == 0) m--;
        if(!m){ lasterr("TLS record has no content type"); return -1; }
        *type = t->rbuf[5 + m - 1]; *body = t->rbuf + 5; *len = m - 1; return 0;
    }
}
/* next complete handshake message from the encrypted flight */
static int next_hs(struct tls *t, u8 *type, const u8 **raw, u32 *rawlen, const u8 **body, u32 *blen){
    for(;;){
        if(t->hsn - t->hso >= 4){
            u32 l = ((u32)t->hs[t->hso+1] << 16) | ((u32)t->hs[t->hso+2] << 8) | t->hs[t->hso+3];
            if(t->hsn - t->hso >= 4 + l){
                *type = t->hs[t->hso]; *raw = t->hs + t->hso; *rawlen = 4 + l; *body = t->hs + t->hso + 4; *blen = l;
                t->hso += 4 + l; return 0;
            }
        }
        u8 ty; u8 *b; u32 n;
        int r = read_record(t, &ty, &b, &n, 15000); if(r) return r;
        if(ty == 21) return -3;
        if(ty != 22) return -1;
        if(t->hsn + n > sizeof t->hs) return -4;
        memcpy(t->hs + t->hsn, b, n); t->hsn += n;
    }
}
static void th_hash(const struct sha256 *c, u8 out[32]){ struct sha256 x = *c; sha256_final(&x, out); }

struct tls *tls_connect(int tcp, const char *host, char *err, usize errsz){
    struct tls *t = &S;
    memset(t, 0, sizeof *t); t->tcp = tcp;
    rec_trace[0] = 0; rec_count = 0; rec_bytes = 0;
    u8 priv[32], pub[32], crandom[32], sid[32], shared[32];
    random_bytes(priv, 32); random_bytes(crandom, 32); random_bytes(sid, 32);
    x25519_base(pub, priv);
    /* ---- ClientHello ---- */
    static u8 ch[600]; u32 p = 4; usize hl = strlen(host);
    if(hl == 0 || hl > 200){ fail(err, errsz, "bad host name"); return NULL; }
    put16(ch + p, 0x0303); p += 2; memcpy(ch + p, crandom, 32); p += 32;
    ch[p++] = 32; memcpy(ch + p, sid, 32); p += 32;
    put16(ch + p, 2); p += 2; put16(ch + p, 0x1301); p += 2; ch[p++] = 1; ch[p++] = 0;
    u32 extlen_at = p; p += 2; u32 ext0 = p;
    put16(ch + p, 0); put16(ch + p + 2, (u16)(hl + 5)); put16(ch + p + 4, (u16)(hl + 3)); ch[p + 6] = 0; put16(ch + p + 7, (u16)hl); memcpy(ch + p + 9, host, hl); p += 9 + (u32)hl;
    put16(ch + p, 10); put16(ch + p + 2, 4); put16(ch + p + 4, 2); put16(ch + p + 6, 0x001d); p += 8;
    put16(ch + p, 13); put16(ch + p + 2, 10); put16(ch + p + 4, 8); put16(ch + p + 6, 0x0804); put16(ch + p + 8, 0x0805); put16(ch + p + 10, 0x0403); put16(ch + p + 12, 0x0503); p += 14;
    put16(ch + p, 50); put16(ch + p + 2, 14); put16(ch + p + 4, 12);
    { static const u16 sa[6] = {0x0804,0x0805,0x0403,0x0503,0x0401,0x0501}; for(int i=0;i<6;i++) put16(ch + p + 6 + 2*i, sa[i]); } p += 18;
    put16(ch + p, 43); put16(ch + p + 2, 3); ch[p + 4] = 2; put16(ch + p + 5, 0x0304); p += 7;
    put16(ch + p, 51); put16(ch + p + 2, 38); put16(ch + p + 4, 36); put16(ch + p + 6, 0x001d); put16(ch + p + 8, 32); memcpy(ch + p + 10, pub, 32); p += 42;
    put16(ch + extlen_at, (u16)(p - ext0));
    ch[0] = 1; ch[1] = (u8)((p - 4) >> 16); ch[2] = (u8)((p - 4) >> 8); ch[3] = (u8)(p - 4);
    sha256_init(&t->th); sha256_update(&t->th, ch, p);
    if(send_raw(t, 22, ch, p) < 0){ fail(err, errsz, "send failed"); return NULL; }
    /* ---- ServerHello ---- */
    u8 ty; u8 *b; u32 n; int r;
    for(;;){
        r = read_record(t, &ty, &b, &n, 10000);
        if(r){ fail(err, errsz, r == -2 ? "TLS handshake timeout" : "TLS: no ServerHello"); return NULL; }
        if(ty == 21){ fail(err, errsz, "TLS alert from server (handshake refused)"); return NULL; }
        if(ty == 22) break;
    }
    if(n < 4 + 38 || b[0] != 2){ fail(err, errsz, "TLS: unexpected first message"); return NULL; }
    u32 sl = ((u32)b[1] << 16) | ((u32)b[2] << 8) | b[3];
    if(sl + 4 > n){ fail(err, errsz, "TLS: fragmented ServerHello"); return NULL; }
    sha256_update(&t->th, b, 4 + sl);
    static const u8 hrr[32] = {0xCF,0x21,0xAD,0x74,0xE5,0x9A,0x61,0x11,0xBE,0x1D,0x8C,0x02,0x1E,0x65,0xB8,0x91,0xC2,0xA2,0x11,0x16,0x7A,0xBB,0x8C,0x5E,0x07,0x9E,0x09,0xE2,0xC8,0xA8,0x33,0x9C};
    const u8 *sh = b + 4; u32 o = 2;
    if(!memcmp(sh + o, hrr, 32)){ fail(err, errsz, "TLS: HelloRetryRequest not supported"); return NULL; }
    o += 32; u32 sidl = sh[o++]; o += sidl;
    if(o + 5 > sl){ fail(err, errsz, "TLS: bad ServerHello"); return NULL; }
    if(get16(sh + o) != 0x1301){ fail(err, errsz, "TLS: server chose unsupported cipher"); return NULL; }
    o += 3; u32 el = get16(sh + o); o += 2;
    if(o + el > sl){ fail(err, errsz, "TLS: bad ServerHello extensions"); return NULL; }
    const u8 *spub = NULL; int ver13 = 0;
    for(u32 e = o; e + 4 <= o + el; ){
        u16 et = get16(sh + e), elen = get16(sh + e + 2); e += 4;
        if(e + elen > o + el) break;
        if(et == 43 && elen == 2 && get16(sh + e) == 0x0304) ver13 = 1;
        if(et == 51 && elen == 36 && get16(sh + e) == 0x001d && get16(sh + e + 2) == 32) spub = sh + e + 4;
        e += elen;
    }
    if(!ver13 || !spub){ fail(err, errsz, "TLS: server does not speak TLS 1.3 with X25519"); return NULL; }
    if(x25519(shared, priv, spub)){ fail(err, errsz, "TLS: invalid server key share"); return NULL; }
    /* ---- key schedule ---- */
    u8 zeros[32] = {0}, early[32], empty[32], derived[32], hs[32], th[32], c_hs[32], s_hs[32], master[32];
    sha256("", 0, empty);
    hkdf_extract(NULL, 0, zeros, 32, early);
    hkdf_expand_label(early, "derived", empty, 32, derived, 32);
    hkdf_extract(derived, 32, shared, 32, hs);
    th_hash(&t->th, th);
    hkdf_expand_label(hs, "c hs traffic", th, 32, c_hs, 32); hkdf_expand_label(hs, "s hs traffic", th, 32, s_hs, 32);
    hkdf_expand_label(hs, "derived", empty, 32, derived, 32); hkdf_extract(derived, 32, zeros, 32, master);
    set_keys(&t->rk, t->riv, s_hs); t->enc_r = 1; t->rseq = 0;
    memset(priv, 0, 32); memset(shared, 0, 32);
    /* ---- server flight ---- */
    const u8 *raw, *body; u32 rawlen, blen; int got_ee = 0, got_cert = 0, got_cv = 0; struct x509_key leaf; u8 th_cert[32];
    t->hsn = 0; t->hso = 0;
    for(;;){
        r = next_hs(t, &ty, &raw, &rawlen, &body, &blen);
        if(r){ fail(err, errsz, r == -3 ? "TLS alert during handshake" : r == -4 ? "TLS handshake too large" : r == -2 ? "TLS handshake timeout" : "TLS handshake failed (bad record)"); return NULL; }
        if(ty == 8 && !got_ee){ got_ee = 1; sha256_update(&t->th, raw, rawlen); continue; }
        if(ty == 13){ fail(err, errsz, "TLS: server asks for a client certificate (unsupported)"); return NULL; }
        if(ty == 11 && got_ee && !got_cert){
            u32 q = 0; if(blen < 4){ fail(err, errsz, "TLS: bad Certificate"); return NULL; }
            q = 1 + body[0];
            u32 listlen = ((u32)body[q] << 16) | ((u32)body[q+1] << 8) | body[q+2]; q += 3;
            if(q + listlen > blen){ fail(err, errsz, "TLS: bad Certificate list"); return NULL; }
            const u8 *der[8]; u32 dl[8]; int cnt = 0; u32 end = q + listlen;
            while(q + 3 <= end){
                u32 cl = ((u32)body[q] << 16) | ((u32)body[q+1] << 8) | body[q+2]; q += 3;
                if(q + cl + 2 > end || cnt >= 8){ if(cnt >= 8) break; fail(err, errsz, "TLS: bad certificate entry"); return NULL; }
                der[cnt] = body + q; dl[cnt++] = cl; q += cl; q += 2 + get16(body + q);
            }
            if(!cnt){ fail(err, errsz, "TLS: server sent no certificate"); return NULL; }
            char e2[96] = "";
            if(x509_verify_chain(der, dl, cnt, host, rtc_now(), e2, sizeof e2, &leaf)){ fail(err, errsz, e2); return NULL; }
            got_cert = 1; sha256_update(&t->th, raw, rawlen); th_hash(&t->th, th_cert); continue;
        }
        if(ty == 15 && got_cert && !got_cv){
            if(blen < 4){ fail(err, errsz, "TLS: bad CertificateVerify"); return NULL; }
            u16 scheme = get16(body), sigl = get16(body + 2);
            if(4u + sigl != blen){ fail(err, errsz, "TLS: bad CertificateVerify length"); return NULL; }
            u8 content[64 + 34 + 32]; memset(content, 0x20, 64); memcpy(content + 64, "TLS 1.3, server CertificateVerify", 33); content[97] = 0; memcpy(content + 98, th_cert, 32);
            if(x509_verify_sig_scheme(&leaf, scheme, content, sizeof content, body + 4, sigl)){ fail(err, errsz, "TLS: server signature (CertificateVerify) is invalid"); return NULL; }
            got_cv = 1; sha256_update(&t->th, raw, rawlen); continue;
        }
        if(ty == 20 && got_cv){
            if(blen != 32){ fail(err, errsz, "TLS: bad Finished"); return NULL; }
            u8 fk[32], exp[32]; th_hash(&t->th, th);
            hkdf_expand_label(s_hs, "finished", NULL, 0, fk, 32); hmac_sha256(fk, 32, th, 32, exp);
            u8 d = 0; for(int i=0;i<32;i++) d |= exp[i] ^ body[i];
            if(d){ fail(err, errsz, "TLS: server Finished does not verify"); return NULL; }
            sha256_update(&t->th, raw, rawlen); break;
        }
        fail(err, errsz, "TLS: unexpected handshake message"); return NULL;
    }
    u8 th_fin[32]; th_hash(&t->th, th_fin);
    u8 c_ap[32], s_ap[32];
    hkdf_expand_label(master, "c ap traffic", th_fin, 32, c_ap, 32); hkdf_expand_label(master, "s ap traffic", th_fin, 32, s_ap, 32);
    /* ---- client Finished (under handshake keys), then switch to application keys ---- */
    static const u8 ccs[1] = {1};
    t->enc_w = 0; if(send_raw(t, 20, ccs, 1) < 0){ fail(err, errsz, "send failed"); return NULL; }
    set_keys(&t->wk, t->wiv, c_hs); t->enc_w = 1; t->wseq = 0;
    u8 fk[32], fin[4 + 32]; hkdf_expand_label(c_hs, "finished", NULL, 0, fk, 32);
    fin[0] = 20; fin[1] = 0; fin[2] = 0; fin[3] = 32; hmac_sha256(fk, 32, th_fin, 32, fin + 4);
    if(send_raw(t, 22, fin, sizeof fin) < 0){ fail(err, errsz, "send failed"); return NULL; }
    set_keys(&t->wk, t->wiv, c_ap); t->wseq = 0; memcpy(t->wsec, c_ap, 32);
    set_keys(&t->rk, t->riv, s_ap); t->rseq = 0; memcpy(t->rsec, s_ap, 32);
    t->active = 1; t->pn = t->po = 0;
    return t;
}
int tls_send(struct tls *t, const void *d, u32 len){
    const u8 *p = d;
    if(!t || !t->active || t->failed) return -1;
    while(len){ u32 n = len > 16000 ? 16000 : len; if(send_raw(t, 23, p, n) < 0){ t->failed = 1; return -1; } p += n; len -= n; }
    return 0;
}
int tls_recv(struct tls *t, void *buf, u32 max, u32 timeout_ms){
    if(!t || !t->active) return -1;
    for(;;){
        if(t->po < t->pn){ u32 n = t->pn - t->po; if(n > max) n = max; memcpy(buf, t->plain + t->po, n); t->po += n; return (int)n; }
        if(t->eof) return 0;
        if(t->failed) return -1;
        u8 ty; u8 *b; u32 n; int r = read_record(t, &ty, &b, &n, timeout_ms);
        if(r == -2) return -2;
        if(r){ t->failed = 1; return -1; }
        if(ty == 23){ memcpy(t->plain, b, n); t->pn = n; t->po = 0; continue; }
        if(ty == 21){
            if(n >= 2 && b[1] == 0){ t->eof = 1; return 0; }
            char m[80]; ksnprintf(m, sizeof m, "server sent TLS alert: level %u, code %u", n >= 2 ? b[0] : 0, n >= 2 ? b[1] : 0); lasterr(m);
            t->failed = 1; return -1;
        }
        if(ty == 22){
            u32 q = 0;
            while(q + 4 <= n){
                u32 l = ((u32)b[q+1] << 16) | ((u32)b[q+2] << 8) | b[q+3];
                if(q + 4 + l > n) break;
                if(b[q] == 24 && l == 1){                                    /* KeyUpdate */
                    u8 ns[32]; hkdf_expand_label(t->rsec, "traffic upd", NULL, 0, ns, 32); memcpy(t->rsec, ns, 32);
                    set_keys(&t->rk, t->riv, t->rsec); t->rseq = 0;
                    if(b[q+4] == 1){
                        static const u8 ku[5] = {24, 0, 0, 1, 0}; send_raw(t, 22, ku, 5);
                        hkdf_expand_label(t->wsec, "traffic upd", NULL, 0, ns, 32); memcpy(t->wsec, ns, 32);
                        set_keys(&t->wk, t->wiv, t->wsec); t->wseq = 0;
                    }
                }                                                              /* NewSessionTicket etc.: ignored */
                q += 4 + l;
            }
            continue;
        }
        lasterr("unexpected TLS record type after handshake"); t->failed = 1; return -1;
    }
}
void tls_abort(struct tls *t){ if(!t) return; t->active = 0; tcp_abort(t->tcp); }
void tls_close(struct tls *t){
    if(!t) return;
    if(t->active && !t->failed){ static const u8 a[2] = {1, 0}; send_raw(t, 21, a, 2); }
    t->active = 0; tcp_close(t->tcp);
}
