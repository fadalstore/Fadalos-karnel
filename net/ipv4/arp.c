#include <fadal/stack.h>
#include <fadal/kernel.h>
static struct { u32 ip; u8 mac[6]; int ok; } cache[8];
static int nxt, busy;

int eth_send(const u8 dst[6], u16 type, const u8 *pl, u16 n){
    u8 f[1514];
    if(!netdev || n > 1500) return -1;
    memcpy(f, dst, 6); memcpy(f + 6, netdev->mac, 6); wr16(f + 12, type);
    memcpy(f + 14, pl, n);
    return netdev->tx(f, (u16)(14 + n));
}
static void learn(u32 ip, const u8 *mac){
    int i;
    for(i = 0; i < 8; i++) if(cache[i].ok && cache[i].ip == ip){ memcpy(cache[i].mac, mac, 6); return; }
    i = nxt++ & 7; cache[i].ip = ip; memcpy(cache[i].mac, mac, 6); cache[i].ok = 1;
}
static int lookup(u32 ip, u8 *mac){
    int i;
    for(i = 0; i < 8; i++) if(cache[i].ok && cache[i].ip == ip){ memcpy(mac, cache[i].mac, 6); return 1; }
    return 0;
}
static void arp_pkt(u16 op, const u8 *dmac, u32 tip, const u8 *tmac){
    u8 b[28];
    wr16(b, 1); wr16(b + 2, 0x0800); b[4] = 6; b[5] = 4; wr16(b + 6, op);
    memcpy(b + 8, netdev->mac, 6); wr32(b + 14, netcfg.ip);
    memcpy(b + 18, tmac, 6); wr32(b + 24, tip);
    eth_send(dmac, 0x0806, b, 28);
}
void arp_rx(const u8 *p, u16 n){
    u16 op; u32 spa, tpa;
    if(n < 28 || rd16(p) != 1 || rd16(p + 2) != 0x0800) return;
    op = rd16(p + 6); spa = rd32(p + 14); tpa = rd32(p + 24);
    if(spa) learn(spa, p + 8);
    if(op == 1 && netcfg.ip && tpa == netcfg.ip) arp_pkt(2, p + 8, spa, p + 8);
}
int arp_resolve(u32 ip, u8 mac[6], u32 to){
    static const u8 bc[6] = {255,255,255,255,255,255}, zero[6] = {0};
    int t;
    if(lookup(ip, mac)) return 0;
    if(busy) return -1;
    busy = 1;
    for(t = 0; t < 3; t++){
        u32 t0 = now_ms();
        arp_pkt(1, bc, ip, zero);
        while(now_ms() - t0 < to / 3){
            net_poll();
            if(lookup(ip, mac)){ busy = 0; return 0; }
        }
    }
    busy = 0; return -1;
}
