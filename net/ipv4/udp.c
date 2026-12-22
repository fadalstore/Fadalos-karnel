#include <fadal/stack.h>
#include <fadal/kernel.h>
static struct { u16 port; udp_handler h; } binds[4];
void udp_bind(u16 port, udp_handler h){
    int i;
    for(i = 0; i < 4; i++) if(!binds[i].port || binds[i].port == port){ binds[i].port = port; binds[i].h = h; return; }
}
void udp_unbind(u16 port){ int i; for(i = 0; i < 4; i++) if(binds[i].port == port) binds[i].port = 0; }
static u16 mk(u8 *b, u16 sp, u16 dp, const u8 *d, u16 n){
    wr16(b, sp); wr16(b + 2, dp); wr16(b + 4, (u16)(8 + n)); wr16(b + 6, 0);
    memcpy(b + 8, d, n); return (u16)(8 + n);
}
int udp_send(u16 sp, u32 dst, u16 dp, const u8 *d, u16 n){
    u8 b[1480]; if(n > 1472) return -1;
    return ip_output(17, dst, b, mk(b, sp, dp, d, n));
}
int udp_send_bcast(u16 sp, u16 dp, const u8 *d, u16 n){
    u8 b[1480]; if(n > 1472) return -1;
    return ip_output_bcast(17, b, mk(b, sp, dp, d, n));
}
void udp_rx(u32 src, const u8 *p, u16 n){
    u16 len, dp; int i;
    if(n < 8) return;
    len = rd16(p + 4); dp = rd16(p + 2);
    if(len < 8 || len > n) return;
    for(i = 0; i < 4; i++) if(binds[i].port == dp && binds[i].h){ binds[i].h(src, rd16(p), p + 8, (u16)(len - 8)); return; }
}
