#include <fadal/kernel.h>
#include <fadal/netstack.h>

#define TCP_MAX   4
#define RXSZ      32768u
#define MSS       1360u
#define F_FIN 0x01
#define F_SYN 0x02
#define F_RST 0x04
#define F_PSH 0x08
#define F_ACK 0x10

enum { S_FREE, S_ALLOC, S_SYN_SENT, S_ESTAB, S_CLOSE_WAIT, S_FIN_WAIT, S_LAST_ACK, S_RESET };

struct conn {
    int state; u32 rip; u16 rport, lport;
    u32 iss, snd_una, snd_nxt, rcv_nxt, last_tx;
    u32 rhead, rcount; int peer_fin;
    u32 or_s[8], or_e[8]; int nor;                 /* out-of-order ranges, stored in place inside the ring */
    u32 fin_seq; int fin_pend;
    u8 rx[RXSZ];
};
static struct conn conns[TCP_MAX];
static u32 isn_ctr;

static void tx_seg(u32 dip, u16 sp, u16 dp, u32 seq, u32 ack, u8 flags, u16 win,
                   const u8 *opts, u32 optlen, const u8 *data, u32 dlen){
    static u8 b[1500];
    u32 hl = 20 + optlen;
    if(hl + dlen > sizeof b) return;
    put16(b,sp); put16(b+2,dp); put32(b+4,seq); put32(b+8,ack);
    b[12] = (u8)((hl/4) << 4); b[13] = flags; put16(b+14,win); put16(b+16,0); put16(b+18,0);
    if(optlen) memcpy(b+20, opts, optlen);
    if(dlen) memcpy(b+hl, data, dlen);
    u8 ph[12]; put32(ph,net_cfg.ip); put32(ph+4,dip); ph[8]=0; ph[9]=6; put16(ph+10,(u16)(hl+dlen));
    put16(b+16, net_csum_fin(net_csum_add(net_csum_add(0,ph,12), b, hl+dlen)));
    ip_send(6, dip, b, hl+dlen);
}
static u16 win_of(struct conn *c){ u32 f = RXSZ - c->rcount; return (u16)(f > 65535 ? 65535 : f); }
static void c_tx(struct conn *c, u8 flags, u32 seq, const u8 *data, u32 dlen){
    static const u8 mss_opt[4] = { 2, 4, (MSS >> 8) & 0xFF, MSS & 0xFF };
    int syn = flags & F_SYN;
    tx_seg(c->rip, c->lport, c->rport, seq, (flags & F_ACK) ? c->rcv_nxt : 0, flags, win_of(c),
           syn ? mss_opt : NULL, syn ? 4 : 0, data, dlen);
    c->last_tx = time_ms();
}
static struct conn *H(int h){ return (h>=0 && h<TCP_MAX && conns[h].state != S_FREE) ? &conns[h] : NULL; }
static u32 isn(void){ isn_ctr += 64013; return time_ms() * 250 + isn_ctr; }

int tcp_open(void){
    for(int i=0;i<TCP_MAX;i++) if(conns[i].state == S_FREE){
        memset(&conns[i], 0, sizeof conns[i]);
        conns[i].state = S_ALLOC; conns[i].lport = net_ephemeral_port();
        return i;
    }
    return -1;
}
int tcp_begin(int h, u32 ip, u16 port){
    struct conn *c = H(h); if(!c) return -1;
    c->rip = ip; c->rport = port; c->iss = isn(); c->snd_una = c->iss; c->snd_nxt = c->iss + 1;
    c->state = S_SYN_SENT;
    c_tx(c, F_SYN, c->iss, NULL, 0);
    return 0;
}
int tcp_connect_poll(int h){
    struct conn *c = H(h); if(!c) return -1;
    net_poll();
    if(c->state == S_ESTAB) return 1;
    if(c->state == S_RESET) return -1;
    if(c->state == S_SYN_SENT && (u32)(time_ms() - c->last_tx) >= 500) c_tx(c, F_SYN, c->iss, NULL, 0);
    return 0;
}
int tcp_connect(u32 ip, u16 port, u32 timeout_ms){
    int h = tcp_open(); if(h < 0) return -3;
    tcp_begin(h, ip, port);
    u32 t0 = time_ms();
    while((u32)(time_ms() - t0) < timeout_ms){
        int r = tcp_connect_poll(h);
        if(r > 0) return h;
        if(r < 0){ tcp_abort(h); return -2; }
        if(net_idle) net_idle();
    }
    tcp_abort(h); return -1;
}

/* ring invariant: sequence number rcv_nxt + k lives at index (rhead + rcount + k) % RXSZ */
static void ooo_add(struct conn *c, u32 s, u32 e){
    for(int i = 0; i < c->nor; ){
        if((s32)(s - c->or_e[i]) <= 0 && (s32)(e - c->or_s[i]) >= 0){          /* overlaps or touches */
            if((s32)(c->or_s[i] - s) < 0) s = c->or_s[i];
            if((s32)(c->or_e[i] - e) > 0) e = c->or_e[i];
            c->or_s[i] = c->or_s[c->nor - 1]; c->or_e[i] = c->or_e[c->nor - 1]; c->nor--; continue;
        }
        i++;
    }
    if(c->nor < 8){ c->or_s[c->nor] = s; c->or_e[c->nor] = e; c->nor++; }
}
static void ooo_merge(struct conn *c){
    for(;;){
        int hit = 0;
        for(int i = 0; i < c->nor; i++) if((s32)(c->or_s[i] - c->rcv_nxt) <= 0){
            s32 adv = (s32)(c->or_e[i] - c->rcv_nxt);
            if(adv > 0){ c->rcount += (u32)adv; c->rcv_nxt += (u32)adv; }
            c->or_s[i] = c->or_s[c->nor - 1]; c->or_e[i] = c->or_e[c->nor - 1]; c->nor--; hit = 1; break;
        }
        if(!hit) break;
    }
    if(c->fin_pend && c->fin_seq == c->rcv_nxt){
        c->rcv_nxt++; c->peer_fin = 1; c->fin_pend = 0;
        if(c->state == S_ESTAB) c->state = S_CLOSE_WAIT;
    }
}
void tcp_input(u32 src, const u8 *s, u32 len){
    if(len < 20) return;
    u16 sp = get16(s), dp = get16(s+2); u32 seq = get32(s+4), ack = get32(s+8);
    u32 hl = (u32)(s[12] >> 4) * 4; u8 fl = s[13];
    if(hl < 20 || hl > len) return;
    const u8 *d = s + hl; u32 dl = len - hl;
    struct conn *c = NULL;
    for(int i=0;i<TCP_MAX;i++)
        if(conns[i].state != S_FREE && conns[i].state != S_ALLOC &&
           conns[i].rip==src && conns[i].rport==sp && conns[i].lport==dp){ c = &conns[i]; break; }
    if(!c){
        if(fl & F_RST) return;
        if(fl & F_ACK) tx_seg(src, dp, sp, ack, 0, F_RST, 0, NULL, 0, NULL, 0);
        else tx_seg(src, dp, sp, 0, seq + dl + ((fl&F_SYN)?1:0) + ((fl&F_FIN)?1:0), F_RST|F_ACK, 0, NULL, 0, NULL, 0);
        return;
    }
    if(fl & F_RST){ c->state = S_RESET; return; }
    if(c->state == S_RESET) return;
    if(c->state == S_SYN_SENT){
        if((fl & (F_SYN|F_ACK)) == (F_SYN|F_ACK) && ack == c->iss + 1){
            c->rcv_nxt = seq + 1; c->snd_una = ack; c->state = S_ESTAB;
            c_tx(c, F_ACK, c->snd_nxt, NULL, 0);
        }
        return;
    }
    if((fl & F_ACK) && (s32)(ack - c->snd_una) > 0 && (s32)(ack - c->snd_nxt) <= 0) c->snd_una = ack;
    int need_ack = 0;
    u32 fin_at = seq + dl;                                      /* sequence number of the FIN, if any */
    if(dl){
        need_ack = 1;
        s32 over = (s32)(c->rcv_nxt - seq);                     /* bytes at the front we already have */
        if(over > 0){ if((u32)over >= dl) dl = 0; else { seq += (u32)over; d += over; dl -= (u32)over; } }
        if(dl && (c->state == S_ESTAB || c->state == S_FIN_WAIT)){
            u32 room = RXSZ - c->rcount; s32 rel = (s32)(seq - c->rcv_nxt);
            if(rel >= 0 && (u32)rel < room){
                u32 n = dl; if((u32)rel + n > room) n = room - (u32)rel;
                u32 base = (c->rhead + c->rcount + (u32)rel) % RXSZ;
                for(u32 i=0;i<n;i++) c->rx[(base + i) % RXSZ] = d[i];
                if(rel == 0){ c->rcount += n; c->rcv_nxt += n; ooo_merge(c); }
                else ooo_add(c, seq, seq + n);
            }
        }
    }
    if(fl & F_FIN){
        need_ack = 1;
        if(fin_at == c->rcv_nxt){ c->rcv_nxt++; c->peer_fin = 1; if(c->state == S_ESTAB) c->state = S_CLOSE_WAIT; }
        else if((s32)(fin_at - c->rcv_nxt) > 0){ c->fin_pend = 1; c->fin_seq = fin_at; }
    }
    if(need_ack) c_tx(c, F_ACK, c->snd_nxt, NULL, 0);
}

int tcp_send(int h, const void *data, u32 len){
    struct conn *c = H(h); const u8 *p = data;
    if(!c || (c->state != S_ESTAB && c->state != S_CLOSE_WAIT)) return -1;
    while(len){
        u32 n = len < MSS ? len : MSS, seq = c->snd_nxt;
        c->snd_nxt += n;
        c_tx(c, F_PSH|F_ACK, seq, p, n);
        int tries = 0;
        while((s32)(c->snd_nxt - c->snd_una) > 0){
            net_poll();
            if(c->state == S_RESET) return -1;
            if((u32)(time_ms() - c->last_tx) >= 400){
                if(++tries > 8) return -1;
                c_tx(c, F_PSH|F_ACK, c->snd_una, p + (c->snd_una - seq), n - (c->snd_una - seq));
            }
            if(net_idle) net_idle();
        }
        p += n; len -= n;
    }
    return 0;
}
int tcp_recv(int h, void *buf, u32 max, u32 timeout_ms){
    struct conn *c = H(h); u8 *o = buf;
    if(!c) return -1;
    u32 t0 = time_ms();
    for(;;){
        net_poll();
        if(c->rcount){
            u32 n = c->rcount < max ? c->rcount : max, was_free = RXSZ - c->rcount;
            for(u32 i=0;i<n;i++) o[i] = c->rx[(c->rhead + i) % RXSZ];
            c->rhead = (c->rhead + n) % RXSZ; c->rcount -= n;
            if(was_free < 2*MSS && c->state != S_RESET) c_tx(c, F_ACK, c->snd_nxt, NULL, 0);  /* window update */
            return (int)n;
        }
        if(c->peer_fin) return 0;
        if(c->state == S_RESET) return -1;
        if((u32)(time_ms() - t0) >= timeout_ms) return -2;
        if(net_idle) net_idle();
    }
}
int tcp_close(int h){
    struct conn *c = H(h); if(!c) return -1;
    if(c->state == S_ESTAB || c->state == S_CLOSE_WAIT){
        u32 seq = c->snd_nxt; c->snd_nxt++;
        c->state = (c->state == S_ESTAB) ? S_FIN_WAIT : S_LAST_ACK;
        c_tx(c, F_FIN|F_ACK, seq, NULL, 0);
        u32 t0 = time_ms(); int resent = 0;
        while((s32)(c->snd_nxt - c->snd_una) > 0 && (u32)(time_ms() - t0) < 1200 && c->state != S_RESET){
            net_poll();
            if(!resent && (u32)(time_ms() - t0) >= 500){ resent = 1; c_tx(c, F_FIN|F_ACK, seq, NULL, 0); }
            if(net_idle) net_idle();
        }
    }
    c->state = S_FREE;
    return 0;
}
void tcp_abort(int h){
    struct conn *c = H(h); if(!c) return;
    if(c->state == S_ESTAB || c->state == S_CLOSE_WAIT || c->state == S_FIN_WAIT)
        c_tx(c, F_RST|F_ACK, c->snd_nxt, NULL, 0);
    c->state = S_FREE;
}
