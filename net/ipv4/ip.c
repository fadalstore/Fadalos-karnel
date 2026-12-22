#include <fadal/stack.h>
#include <fadal/kernel.h>
static u16 ip_id;

static u16 build(u8 *f, u8 proto, u32 src, u32 dst, const u8 *pl, u16 n){
    f[0] = 0x45; f[1] = 0; wr16(f + 2, (u16)(20 + n)); wr16(f + 4, ++ip_id);
    wr16(f + 6, 0x4000); f[8] = 64; f[9] = proto; wr16(f + 10, 0);
    wr32(f + 12, src); wr32(f + 16, dst);
    wr16(f + 10, csum_fin(csum_add(0, f, 20)));
    memcpy(f + 20, pl, n);
    return (u16)(20 + n);
}
int ip_output(u8 proto, u32 dst, const u8 *pl, u16 n){
    u8 mac[6], f[1500]; u32 hop;
    if(n > 1480 || !netcfg.up) return -1;
    hop = ((dst & netcfg.mask) == (netcfg.ip & netcfg.mask)) ? dst : netcfg.gw;
    if(arp_resolve(hop, mac, 900) < 0) return -1;   /* resolve BEFORE using buffers */
    return eth_send(mac, 0x0800, f, build(f, proto, netcfg.ip, dst, pl, n));
}
int ip_output_bcast(u8 proto, const u8 *pl, u16 n){
    static const u8 bc[6] = {255,255,255,255,255,255};
    u8 f[1500];
    if(n > 1480) return -1;
    return eth_send(bc, 0x0800, f, build(f, proto, 0, 0xFFFFFFFFu, pl, n));
}
void ip_rx(const u8 *p, u16 n){
    u16 ihl, tl; u32 src, dst;
    if(n < 20 || (p[0] >> 4) != 4) return;
    ihl = (u16)((p[0] & 15) * 4); tl = rd16(p + 2);
    if(ihl < 20 || tl > n || tl < ihl) return;
    if(csum_fin(csum_add(0, p, ihl))) return;
    if(rd16(p + 6) & 0x3FFF) return;                 /* fragments unsupported */
    src = rd32(p + 12); dst = rd32(p + 16);
    if(netcfg.ip && dst != netcfg.ip && dst != 0xFFFFFFFFu) return;
    switch(p[9]){
    case 1:  icmp_rx(src, p + ihl, (u16)(tl - ihl)); break;
    case 6:  tcp_rx(src, p + ihl, (u16)(tl - ihl)); break;
    case 17: udp_rx(src, p + ihl, (u16)(tl - ihl)); break;
    }
}
