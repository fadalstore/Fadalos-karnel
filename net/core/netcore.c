#include <fadal/kernel.h>
#include <fadal/netstack.h>

struct netcfg net_cfg;
u32 net_rx_pkts, net_tx_pkts, net_rx_bytes, net_tx_bytes;
void (*net_idle)(void);

static struct netdev *dev;
static u8 rxbuf[2048], txbuf[1600], ipbuf[1600];
static u16 ip_id, eph_port = 49152;

struct arp_ent { u32 ip; u8 mac[6]; u8 valid; };
static struct arp_ent arp_tab[8];
static int arp_next, in_poll;

u32 net_csum_add(u32 sum, const u8 *p, u32 len){
    for(; len > 1; len -= 2, p += 2) sum += (u32)((p[0] << 8) | p[1]);
    if(len) sum += (u32)(p[0] << 8);
    return sum;
}
u16 net_csum_fin(u32 sum){
    while(sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}
u16 net_ephemeral_port(void){ if(++eph_port < 49152) eph_port = 49152; return eph_port; }
int net_present(void){ return dev != NULL; }

void net_init(struct netdev *nd){
    dev = nd;
    memset(&net_cfg, 0, sizeof net_cfg);
    memset(arp_tab, 0, sizeof arp_tab);
    if(nd){ memcpy(net_cfg.mac, nd->mac, 6); kstrlcpy(net_cfg.nic, nd->name, sizeof net_cfg.nic); }
}

static void wait_step(void){ net_poll(); if(net_idle) net_idle(); }

/* ---- Ethernet ---- */
static int eth_send(const u8 *dmac, u16 type, const u8 *payload, u32 len){
    if(!dev || len > 1500) return -1;
    memcpy(txbuf, dmac, 6); memcpy(txbuf+6, net_cfg.mac, 6); put16(txbuf+12, type);
    memcpy(txbuf+14, payload, len);
    u32 total = 14 + len; if(total < 60){ memset(txbuf+total, 0, 60-total); total = 60; }
    net_tx_pkts++; net_tx_bytes += total;
    return dev->send(txbuf, total);
}

/* ---- ARP ---- */
static void arp_learn(u32 ip, const u8 *mac){
    for(int i=0;i<8;i++) if(arp_tab[i].valid && arp_tab[i].ip==ip){ memcpy(arp_tab[i].mac,mac,6); return; }
    struct arp_ent *e = &arp_tab[arp_next++ & 7];
    e->ip=ip; e->valid=1; memcpy(e->mac,mac,6);
}
static int arp_lookup(u32 ip, u8 *mac){
    for(int i=0;i<8;i++) if(arp_tab[i].valid && arp_tab[i].ip==ip){ memcpy(mac,arp_tab[i].mac,6); return 1; }
    return 0;
}
static void arp_send(u16 op, const u8 *tha, u32 tpa){
    static const u8 bc[6] = {255,255,255,255,255,255};
    u8 p[28];
    put16(p,1); put16(p+2,0x0800); p[4]=6; p[5]=4; put16(p+6,op);
    memcpy(p+8,net_cfg.mac,6); put32(p+14,net_cfg.ip);
    if(op==1) memset(p+18,0,6); else memcpy(p+18,tha,6);
    put32(p+24,tpa);
    eth_send(op==1 ? bc : tha, 0x0806, p, 28);
}
static int arp_resolve(u32 ip, u8 *mac){
    if(arp_lookup(ip,mac)) return 1;
    if(in_poll) return 0;                 /* no nested receive while parsing a frame */
    for(int tries=0; tries<3; tries++){
        arp_send(1, NULL, ip);
        u32 t0 = time_ms();
        while((u32)(time_ms()-t0) < 300){
            wait_step();
            if(arp_lookup(ip,mac)) return 1;
        }
    }
    return 0;
}
static void arp_input(const u8 *p, u32 len){
    if(len < 28 || get16(p)!=1 || get16(p+2)!=0x0800 || p[4]!=6 || p[5]!=4) return;
    u16 op = get16(p+6); u32 spa = get32(p+14), tpa = get32(p+24);
    if(spa) arp_learn(spa, p+8);
    if(op==1 && net_cfg.ip && tpa==net_cfg.ip) arp_send(2, p+8, spa);
}

/* ---- IPv4 ---- */
int ip_send(u8 proto, u32 dst, const u8 *payload, u32 len){
    u8 dmac[6];
    if(!dev || len > 1480) return -1;
    if(dst == 0xFFFFFFFFu) memset(dmac, 0xFF, 6);
    else {
        u32 hop = ((dst & net_cfg.mask) == (net_cfg.ip & net_cfg.mask) && net_cfg.mask) ? dst : net_cfg.gw;
        if(!hop || !arp_resolve(hop, dmac)) return -2;
    }
    u8 *h = ipbuf;
    h[0]=0x45; h[1]=0; put16(h+2,(u16)(20+len)); put16(h+4,ip_id++); put16(h+6,0x4000);
    h[8]=64; h[9]=proto; put16(h+10,0); put32(h+12,net_cfg.ip); put32(h+16,dst);
    put16(h+10, net_csum_fin(net_csum_add(0,h,20)));
    memcpy(h+20, payload, len);
    return eth_send(dmac, 0x0800, h, 20+len);
}

/* ---- ICMP ---- */
static u16 ping_id = 0x4641, ping_seq; static int ping_got;
static void icmp_input(u32 src, const u8 *p, u32 len){
    if(len < 8) return;
    if(p[0]==8){                         /* echo request -> reply */
        u8 r[1480]; if(len > sizeof r) return;
        memcpy(r,p,len); r[0]=0; put16(r+2,0);
        put16(r+2, net_csum_fin(net_csum_add(0,r,len)));
        ip_send(1, src, r, len);
    } else if(p[0]==0 && get16(p+4)==ping_id && get16(p+6)==ping_seq) ping_got = 1;
}
int net_ping(u32 ip, u32 timeout_ms){
    u8 m[40]; memset(m,0,sizeof m);
    m[0]=8; put16(m+4,ping_id); put16(m+6,++ping_seq);
    for(int i=8;i<40;i++) m[i]=(u8)('a'+(i&15));
    put16(m+2, net_csum_fin(net_csum_add(0,m,40)));
    ping_got = 0;
    u32 t0 = time_ms();
    if(ip_send(1, ip, m, 40) < 0) return -2;
    while((u32)(time_ms()-t0) < timeout_ms){
        wait_step();
        if(ping_got) return (int)(time_ms()-t0);
    }
    return -1;
}

/* ---- UDP ---- */
static struct { int armed, got; u16 port; u8 *buf; u32 max, len, src; } mb;
int udp_send(u32 dst, u16 sport, u16 dport, const void *data, u32 len){
    u8 b[1480]; if(len > sizeof b - 8) return -1;
    put16(b,sport); put16(b+2,dport); put16(b+4,(u16)(8+len)); put16(b+6,0);
    memcpy(b+8,data,len);
    u8 ph[12]; put32(ph,net_cfg.ip); put32(ph+4,dst); ph[8]=0; ph[9]=17; put16(ph+10,(u16)(8+len));
    u16 c = net_csum_fin(net_csum_add(net_csum_add(0,ph,12), b, 8+len));
    put16(b+6, c ? c : 0xFFFF);
    return ip_send(17, dst, b, 8+len);
}
void udp_listen(u16 port, u8 *buf, u32 max){ mb.armed=1; mb.got=0; mb.port=port; mb.buf=buf; mb.max=max; mb.len=0; }
void udp_unlisten(void){ mb.armed=0; }
int udp_wait(u32 timeout_ms, u32 *src_ip, u32 *len){
    u32 t0 = time_ms();
    while((u32)(time_ms()-t0) < timeout_ms){
        wait_step();
        if(mb.got){ mb.got=0; if(src_ip) *src_ip=mb.src; if(len) *len=mb.len; return 1; }
    }
    return 0;
}
static void udp_input(u32 src, const u8 *p, u32 len){
    if(len < 8) return;
    u16 dport = get16(p+2), ulen = get16(p+4);
    if(ulen < 8 || ulen > len) return;
    if(mb.armed && dport == mb.port){
        u32 n = ulen - 8; if(n > mb.max) n = mb.max;
        memcpy(mb.buf, p+8, n); mb.len = n; mb.src = src; mb.got = 1;
    }
}

/* ---- receive path ---- */
static void ip_input(const u8 *p, u32 len){
    if(len < 20 || (p[0]>>4) != 4) return;
    u32 ihl = (u32)(p[0] & 15) * 4, tot = get16(p+2);
    if(ihl < 20 || tot < ihl || tot > len) return;
    if(get16(p+6) & 0x3FFF) return;                       /* fragments unsupported */
    u32 src = get32(p+12), dst = get32(p+16);
    int mine = dst == net_cfg.ip || dst == 0xFFFFFFFFu || net_cfg.ip == 0 ||
               (net_cfg.mask && dst == (net_cfg.ip | ~net_cfg.mask));
    if(!mine) return;
    const u8 *pl = p + ihl; u32 pn = tot - ihl;
    switch(p[9]){
    case 1:  icmp_input(src, pl, pn); break;
    case 6:  tcp_input(src, pl, pn); break;
    case 17: udp_input(src, pl, pn); break;
    }
}
void net_poll(void){
    if(!dev || in_poll) return;
    in_poll = 1;
    for(int i=0; i<16; i++){
        int n = dev->recv(rxbuf, sizeof rxbuf);
        if(n < 14) break;
        net_rx_pkts++; net_rx_bytes += (u32)n;
        static const u8 bc[6] = {255,255,255,255,255,255};
        if(memcmp(rxbuf,net_cfg.mac,6) && memcmp(rxbuf,bc,6)) continue;
        u16 t = get16(rxbuf+12);
        if(t==0x0806) arp_input(rxbuf+14, (u32)n-14);
        else if(t==0x0800) ip_input(rxbuf+14, (u32)n-14);
    }
    in_poll = 0;
}
