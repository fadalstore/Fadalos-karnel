#include <stdio.h>
#include <stdlib.h>
#include <fadal/kernel.h>
#include <fadal/crypto.h>
static u8 *slurp(const char *p, u32 *n){ FILE *f = fopen(p, "rb"); if(!f) return NULL; fseek(f, 0, SEEK_END); *n = (u32)ftell(f); fseek(f, 0, SEEK_SET); u8 *b = malloc(*n); if(fread(b, 1, *n, f) != *n) return NULL; fclose(f); return b; }
/* x509_t chain HOST NOW trust|- cert0.der cert1.der ... */
int main(int argc, char **argv){
    if(argc >= 3 && !strcmp(argv[1], "selfsig")){            /* x509_t selfsig a.der b.der ... */
        extern int x509_selfsig_test(const u8 *, u32); int ok = 0, unsup = 0, bad = 0;
        for(int i=2;i<argc;i++){ u32 n; u8 *d = slurp(argv[i], &n); int r = x509_selfsig_test(d, n); if(r == 0) ok++; else if(r == -1) bad++; else unsup++; }
        printf("%d %d %d\n", ok, bad, unsup); return 0;
    }
    if(argc < 6) return 2;
    const char *host = argv[2]; u64 now = strtoull(argv[3], 0, 10);
    if(strcmp(argv[4], "-")){ u32 n; u8 *t = slurp(argv[4], &n); x509_trust_clear(); if(x509_trust_add_cert(t, n)){ printf("bad trust cert\n"); return 2; } }
    int cnt = argc - 5; const u8 *der[8]; u32 len[8];
    for(int i=0;i<cnt;i++) der[i] = slurp(argv[5 + i], &len[i]);
    char err[96] = ""; struct x509_key k;
    int r = x509_verify_chain(der, len, cnt, host, now, err, sizeof err, &k);
    printf("%d %s\n", r, err); return 0;
}
