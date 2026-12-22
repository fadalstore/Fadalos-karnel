/* Tiny CLI around the primitives so Python can cross-check them against OpenSSL/hashlib. */
#include <stdio.h>
#include <stdlib.h>
#include <fadal/kernel.h>
#include <fadal/crypto.h>
static int hx(const char *s, u8 *o){ int n = 0; for(; s[0] && s[1]; s += 2) o[n++] = (u8)strtol((char[]){s[0], s[1], 0}, 0, 16); return n; }
static void ph(const u8 *p, int n){ for(int i=0;i<n;i++) printf("%02x", p[i]); printf("\n"); }
int main(int argc, char **argv){
    static u8 a[1<<20], b[1<<20], c[1<<20]; int al, bl, cl; (void)cl;
    if(argc < 2) return 1;
    if(!strcmp(argv[1], "sha256")){ al = hx(argv[2], a); u8 o[32]; sha256(a, al, o); ph(o, 32); }
    else if(!strcmp(argv[1], "sha384") || !strcmp(argv[1], "sha512")){
        al = hx(argv[2], a); struct sha512 s; u8 o[64];
        if(argv[1][3] == '3') sha384_init(&s); else sha512_init(&s);
        sha512_update(&s, a, (usize)al); sha512_final(&s, o); ph(o, argv[1][3] == '3' ? 48 : 64);
    }
    else if(!strcmp(argv[1], "hmac")){ al = hx(argv[2], a); bl = hx(argv[3], b); u8 o[32]; hmac_sha256(a, (usize)al, b, (usize)bl, o); ph(o, 32); }
    else if(!strcmp(argv[1], "gcm")){            /* key iv aad pt */
        u8 key[16], iv[12], tag[16]; hx(argv[2], key); hx(argv[3], iv); al = hx(argv[4], a); bl = hx(argv[5], b);
        struct gcm g; gcm_init(&g, key); gcm_seal(&g, iv, a, (usize)al, b, (usize)bl, c, tag); ph(c, bl); ph(tag, 16);
        static u8 back[1<<16]; printf("%d\n", gcm_open(&g, iv, a, (usize)al, c, (usize)bl, tag, back) == 0 && !memcmp(back, b, (usize)bl));
        tag[0] ^= 1; printf("%d\n", gcm_open(&g, iv, a, (usize)al, c, (usize)bl, tag, back));
    }
    else if(!strcmp(argv[1], "x25519")){ u8 k[32], p[32], o[32]; hx(argv[2], k); hx(argv[3], p); x25519(o, k, p); ph(o, 32); }
    else if(!strcmp(argv[1], "x25519base")){ u8 k[32], o[32]; hx(argv[2], k); x25519_base(o, k); ph(o, 32); }
    else if(!strcmp(argv[1], "hkdflabel")){ u8 s[32], o[64]; hx(argv[2], s); al = hx(argv[4], a); hkdf_expand_label(s, argv[3], a, (usize)al, o, (usize)atoi(argv[5])); ph(o, atoi(argv[5])); }
    return 0;
}
