#include <fadal/stack.h>
#include <fadal/kernel.h>
static u16 seq; static int got;
void icmp_rx(u32 src, const u8 *p, u16 n){
    if(n < 8 || csum_fin(csum_add(0, p, n))) return;
    if(p[0] == 8){
        u8 r[1480];
        if(n > sizeof r) return;
        memcpy(r, p, n); r[0] = 0; wr16(r + 2, 0);
        wr16(r + 2, csum_fin(csum_add(0, r, n)));
        ip_output(1, src, r, n);
    } else if(p[0] == 0 && rd16(p + 4) == 0x4641 && rd16(p + 6) == seq) got = 1;
}
int ping(u32 ip, u32 to){
    u8 m[40]; u32 t0; int i;
    m[0] = 8; m[1] = 0; wr16(m + 2, 0); wr16(m + 4, 0x4641); wr16(m + 6, ++seq);
    for(i = 8; i < 40; i++) m[i] = (u8)i;
    wr16(m + 2, csum_fin(csum_add(0, m, 40)));
    got = 0; t0 = now_ms();
    if(ip_output(1, ip, m, 40) < 0) return -1;
    while(now_ms() - t0 < to){ net_poll(); if(got) return (int)(now_ms() - t0); }
    return -1;
}
