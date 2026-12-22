#include <fadal/stack.h>
#include <fadal/kernel.h>
struct netcfg netcfg;
struct netdev *netdev;

void net_attach(struct netdev *d){ netdev = d; }

u32 csum_add(u32 sum, const u8 *d, u16 n){
    u16 i;
    for(i = 0; i + 1 < n; i += 2) sum += (u32)d[i] << 8 | d[i+1];
    if(n & 1) sum += (u32)d[n-1] << 8;
    return sum;
}
u16 csum_fin(u32 sum){
    while(sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}
int ip4_parse(const char *s, u32 *out){
    u32 v = 0; int parts = 0;
    for(;;){
        u32 x = 0; int digits = 0;
        while(*s >= '0' && *s <= '9'){ x = x*10 + (u32)(*s - '0'); if(x > 255) return -1; s++; digits++; }
        if(!digits) return -1;
        v = v << 8 | x; parts++;
        if(*s == '.'){ s++; continue; }
        break;
    }
    if(*s || parts != 4) return -1;
    *out = v; return 0;
}
void net_poll(void){
    u8 buf[1600]; int n, cnt = 0;
    if(!netdev) return;
    while(cnt++ < 16 && (n = netdev->rx(buf, sizeof buf)) > 0){
        static const u8 bc[6] = {255,255,255,255,255,255};
        u16 t;
        if(n < 14) continue;
        if(memcmp(buf, netdev->mac, 6) && memcmp(buf, bc, 6)) continue;
        t = rd16(buf + 12);
        if(t == 0x0806) arp_rx(buf + 14, (u16)(n - 14));
        else if(t == 0x0800) ip_rx(buf + 14, (u16)(n - 14));
    }
}
