/* Our network stack on a Linux TAP device, talking to the real Linux TCP stack, with injected loss/reorder/duplication.
 * usage: taptest FD LOSS% REORDER% DUP% cmd...   cmd: "get URL" | "ping IP" | "trust FILE.der" */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <fadal/kernel.h>
#include <fadal/netstack.h>
#include <fadal/net.h>
#include <fadal/crypto.h>
static int tapfd; static int loss, reorder, dup_;
static int pct(int p){ return p > 0 && (rand() % 1000) < p * 10; }
static u8 held[1600]; static int hl; static u32 held_at;
static void flush_held(int force){ if(hl && (force || (u32)(time_ms() - held_at) >= 3)){ if(write(tapfd, held, (usize)hl) < 0) {} hl = 0; } }
static int w_send(const void *f, u32 n){
    if(pct(loss)) return 0;
    if(!hl && pct(reorder)){ memcpy(held, f, n); hl = (int)n; held_at = time_ms(); return 0; }
    if(write(tapfd, f, n) < 0) {}
    flush_held(1);
    if(pct(dup_)){ if(write(tapfd, f, n) < 0) {} }
    return 0;
}
#define Q 256
static u8 q[Q][1600]; static int ql[Q], qh, qt;
static void push(const u8 *f, int n, int front){
    if(qt - qh >= Q) return;
    if(front && qt > qh){ memcpy(q[(qt) % Q], q[(qt-1) % Q], (usize)ql[(qt-1) % Q]); ql[qt % Q] = ql[(qt-1) % Q]; memcpy(q[(qt-1) % Q], f, (usize)n); ql[(qt-1) % Q] = n; qt++; return; }
    memcpy(q[qt % Q], f, (usize)n); ql[qt % Q] = n; qt++;
}
static int w_recv(void *b, u32 max){
    u8 f[2048]; int n; flush_held(0);
    while((n = (int)read(tapfd, f, sizeof f)) > 0){
        if(pct(loss)) continue;
        push(f, n, pct(reorder));
        if(pct(dup_)) push(f, n, 0);
    }
    if(qh == qt) return 0;
    int l = ql[qh % Q]; if((u32)l > max) l = (int)max; memcpy(b, q[qh % Q], (usize)l); qh++; return l;
}
static struct netdev nd = { "tap", {0x02,0xfa,0xda,0x00,0x00,0x02}, w_send, w_recv };
static u8 *slurp(const char *p, u32 *n){ FILE *f = fopen(p, "rb"); if(!f) return NULL; fseek(f, 0, SEEK_END); *n = (u32)ftell(f); fseek(f, 0, SEEK_SET); u8 *b = malloc(*n); if(fread(b, 1, *n, f) != *n) return NULL; fclose(f); return b; }
struct dl { struct sha256 h; u32 n; };
static int sink(void *c, const u8 *d, u32 n){ struct dl *x = c; sha256_update(&x->h, d, n); x->n += n; return 0; }
int main(int argc, char **argv){
    if(argc < 6) return 2;
    tapfd = atoi(argv[1]); loss = atoi(argv[2]); reorder = atoi(argv[3]); dup_ = atoi(argv[4]);
    fcntl(tapfd, F_SETFL, fcntl(tapfd, F_GETFL) | O_NONBLOCK); srand(4242);
    net_init(&nd); tcp4_use_native();
    net_cfg.ip = IP4(10,77,0,2); net_cfg.mask = 0xFFFFFF00u; net_cfg.gw = IP4(10,77,0,1); net_cfg.dns = IP4(10,77,0,1);
    for(int i = 5; i < argc; i++){
        if(!strcmp(argv[i], "trust") && i + 1 < argc){ u32 n; u8 *t = slurp(argv[++i], &n); x509_trust_clear(); if(!t || x509_trust_add_cert(t, n)){ printf("bad trust\n"); return 2; } }
        else if(!strcmp(argv[i], "ping") && i + 1 < argc){ u32 ip = 0; int a, b, c, d; sscanf(argv[++i], "%d.%d.%d.%d", &a, &b, &c, &d); ip = IP4(a, b, c, d); printf("PING %d\n", net_ping(ip, 2000)); }
        else if(!strcmp(argv[i], "get") && i + 1 < argc){
            struct http_info hi; struct dl x; sha256_init(&x.h); x.n = 0; u32 t0 = time_ms();
            int r = http_get(argv[++i], sink, &x, &hi); u8 s[32]; sha256_final(&x.h, s);
            printf("GET r=%d status=%d bytes=%u ms=%u secure=[%s] err=[%s] sha=", r, hi.status, x.n, time_ms() - t0, hi.secure, hi.err);
            for(int k=0;k<32;k++) printf("%02x", s[k]);
            printf("\n"); fflush(stdout);
        }
    }
    return 0;
}
