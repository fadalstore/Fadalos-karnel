#include <fadal/kernel.h>
#include <fadal/netstack.h>

static u8 pkt[400], rx[600];
static u32 xid;

static u32 build(u8 type, u32 req_ip, u32 srv){
    memset(pkt,0,sizeof pkt);
    pkt[0]=1; pkt[1]=1; pkt[2]=6; put32(pkt+4,xid); put16(pkt+10,0x8000);
    memcpy(pkt+28, net_cfg.mac, 6);
    put32(pkt+236, 0x63825363);
    u8 *o = pkt+240;
    *o++=53; *o++=1; *o++=type;
    if(req_ip){ *o++=50; *o++=4; put32(o,req_ip); o+=4; }
    if(srv)   { *o++=54; *o++=4; put32(o,srv);    o+=4; }
    *o++=55; *o++=3; *o++=1; *o++=3; *o++=6;
    *o++=255;
    return (u32)(o - pkt);
}
/* returns message type, fills yiaddr/server/mask/gw/dns when present */
static int parse(u32 len, u32 *yi, u32 *srv, u32 *mask, u32 *gw, u32 *dns){
    if(len < 241 || rx[0]!=2 || get32(rx+4)!=xid || get32(rx+236)!=0x63825363) return -1;
    *yi = get32(rx+16);
    int type = -1;
    for(u32 i=240; i<len; ){
        u8 c = rx[i++]; if(c==255) break; if(c==0) continue;
        if(i>=len) break;
        u8 l = rx[i++]; if(i+l > len) break;
        switch(c){
        case 53: if(l>=1) type = rx[i]; break;
        case 54: if(l>=4) *srv = get32(rx+i); break;
        case 1:  if(l>=4) *mask = get32(rx+i); break;
        case 3:  if(l>=4) *gw = get32(rx+i); break;
        case 6:  if(l>=4) *dns = get32(rx+i); break;
        }
        i += l;
    }
    return type;
}
static int exchange(u8 type, u32 req, u32 srv, u8 expect, u32 *yi, u32 *sid, u32 *mask, u32 *gw, u32 *dns){
    for(int attempt=0; attempt<3; attempt++){
        u32 n = build(type, req, srv);
        udp_listen(68, rx, sizeof rx);
        if(udp_send(0xFFFFFFFFu, 68, 67, pkt, n) < 0){ udp_unlisten(); continue; }
        u32 t0 = time_ms();
        while((u32)(time_ms()-t0) < 2000){
            u32 len;
            if(!udp_wait(500, NULL, &len)) continue;
            udp_listen(68, rx, sizeof rx);                    /* re-arm */
            int t = parse(len, yi, sid, mask, gw, dns);
            if(t == expect){ udp_unlisten(); return 1; }
            if(t == 6){ udp_unlisten(); return 0; }           /* NAK */
        }
    }
    udp_unlisten(); return 0;
}
int dhcp_start(void){
    if(!net_present()) return -1;
    net_cfg.ip = 0; net_cfg.mask = 0; net_cfg.gw = 0;
    xid = time_ms() ^ 0x46414441u;
    u32 yi=0, sid=0, mask=0, gw=0, dns=0;
    if(!exchange(1, 0, 0, 2, &yi, &sid, &mask, &gw, &dns)) goto fail;
    u32 offer = yi, srv = sid;
    yi=0; mask=0; gw=0; dns=0;
    if(!exchange(3, offer, srv, 5, &yi, &sid, &mask, &gw, &dns)) goto fail;
    net_cfg.ip = yi; net_cfg.mask = mask ? mask : IP4(255,255,255,0);
    net_cfg.gw = gw; net_cfg.dns = dns ? dns : gw;
    return 0;
fail:
    net_cfg.ip=IP4(10,0,2,15);
    net_cfg.mask=IP4(255,255,255,0);
    net_cfg.gw=IP4(10,0,2,2);
    net_cfg.dns=IP4(10,0,2,3);
    return 0;
}
