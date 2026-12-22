#include <fadal/kernel.h>
#include <fadal/netstack.h>

static int parse_ip(const char *s, u32 *out){
    u32 v = 0, part = 0; int dots = 0, digits = 0;
    for(;; s++){
        if(*s>='0' && *s<='9'){ part = part*10 + (u32)(*s-'0'); if(part>255 || ++digits>3) return 0; }
        else if(*s=='.' || !*s){
            if(!digits) return 0;
            v = (v<<8) | part; part = 0; digits = 0;
            if(!*s) break;
            if(++dots > 3) return 0;
        } else return 0;
    }
    if(dots != 3) return 0;
    *out = v; return 1;
}
static u32 skip_name(const u8 *m, u32 len, u32 off){
    while(off < len){
        u8 c = m[off];
        if(c == 0) return off + 1;
        if((c & 0xC0) == 0xC0) return off + 2;
        off += 1u + c;
    }
    return len + 1;
}
static u32 build_query(u8 *q, u16 id, const char *name){
    memset(q,0,12); put16(q,id); put16(q+2,0x0100); put16(q+4,1);
    u32 o = 12; const char *s = name;
    while(*s){
        const char *dot = strchr(s,'.'); u32 l = dot ? (u32)(dot - s) : (u32)strlen(s);
        if(l==0 || l>63 || o+l+1 > 270) return 0;
        q[o++] = (u8)l; memcpy(q+o,s,l); o += l; s += l; if(dot) s++;
    }
    q[o++]=0; put16(q+o,1); put16(q+o+2,1);
    return o + 4;
}
u32 dns_resolve(const char *name){
    u32 ip;
    if(parse_ip(name,&ip)) return ip;
    if(!net_present()) return 0;
    u32 server = net_cfg.dns ? net_cfg.dns : net_cfg.gw;
    if(!server || strlen(name) > 253) return 0;
    static u8 q[300], r[600];
    u16 id = (u16)(time_ms() * 7 + 0x1234), sport = net_ephemeral_port();
    u32 qn = build_query(q, id, name);
    if(!qn) return 0;
    for(int attempt=0; attempt<3; attempt++){
        udp_listen(sport, r, sizeof r);
        if(udp_send(server, sport, 53, q, qn) < 0) continue;
        u32 len;
        if(!udp_wait(2000, NULL, &len)){ continue; }
        udp_unlisten();
        if(len < 12 || get16(r)!=id || !(r[2]&0x80) || (r[3]&15)) return 0;
        u32 an = get16(r+6), off = 12;
        for(u32 i=get16(r+4); i && off<len; i--) off = skip_name(r,len,off) + 4;
        for(u32 i=0; i<an && off<len; i++){
            off = skip_name(r,len,off);
            if(off+10 > len) break;
            u16 type = get16(r+off), cls = get16(r+off+2), rl = get16(r+off+8);
            off += 10;
            if(off+rl > len) break;
            if(type==1 && cls==1 && rl==4) return get32(r+off);
            off += rl;
        }
        return 0;
    }
    udp_unlisten();
    return 0;
}
