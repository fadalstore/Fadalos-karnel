#include <stdio.h>
#include <stdlib.h>
#include <fadal/kernel.h>
#include <fadal/crypto.h>
static int hx(const char *s, u8 *o){ int n = 0; for(; s[0] && s[1]; s += 2){ char t[3] = {s[0], s[1], 0}; o[n++] = (u8)strtol(t, 0, 16); } return n; }
int main(int argc, char **argv){
    static u8 a[1<<14], b[1<<14], c[1<<14], d[1<<14]; (void)argc;
    if(!strcmp(argv[1], "ecdsa")){ int cv = atoi(argv[2]); int ql = hx(argv[3], a), hl = hx(argv[4], b), sl = hx(argv[5], c); printf("%d\n", ecdsa_verify(cv, a, (usize)ql, b, (usize)hl, c, (usize)sl)); }
    else if(!strcmp(argv[1], "pkcs1") || !strcmp(argv[1], "pss")){        /* n e hashalg hash sig */
        int nl = hx(argv[2], a), el = hx(argv[3], b), h = atoi(argv[4]); hx(argv[5], c); int sl = hx(argv[6], d);
        printf("%d\n", argv[1][1] == 'k' ? rsa_pkcs1_verify(a, (usize)nl, b, (usize)el, h, c, d, (usize)sl) : rsa_pss_verify(a, (usize)nl, b, (usize)el, h, c, d, (usize)sl));
    }
    return 0;
}
