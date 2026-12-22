/* Network stack test against a fake Internet: gateway/DHCP/DNS/ICMP/TCP+HTTP server. */
#include <stdio.h>
#include <stdlib.h>
#include <fadal/kernel.h>
#include <fadal/net.h>
#include <fadal/netstack.h>
#include <fadal/fs.h>
#include <fadal/ui.h>
#include <fadal/web.h>

static int fails;
#define CHECK(c) do{ if(!(c)){ printf("  FAIL line %d: %s\n", __LINE__, #c); fails++; } }while(0)

/* ---------------- fake wire ---------------- */
static const u8 GWMAC[6] = {0x52,0x55,0x0a,0x00,0x02,0x02};
static const u8 CMAC[6]  = {0x52,0x54,0x00,0x12,0x34,0x56};
#define Q 4096
static u8 *q[Q]; static u32 ql[Q]; static int qh, qt;
static int bad_csum;                       /* checksum errors seen from the client */
static int drop_syn_once, drop_data_once, saw_retx;

static void enq(const u8 *f, u32 n){ q[qt%Q] = malloc(n); memcpy(q[qt%Q], f, n); ql[qt%Q] = n; qt++; }
static u16 csum(u32 s, const u8 *p, u32 n){ s = net_csum_add(s,p,n); return net_csum_fin(s); }
static void s_ip(u8 proto, u32 src, u32 dst, const u8 *pl, u32 n, int bcast){
    u8 f[1600]; memcpy(f, bcast ? (const u8[]){255,255,255,255,255,255} : CMAC, 6); memcpy(f+6, GWMAC, 6); put16(f+12, 0x0800);
    u8 *h = f+14; h[0]=0x45; h[1]=0; put16(h+2,(u16)(20+n)); put16(h+4,1); put16(h+6,0); h[8]=64; h[9]=proto;
    put16(h+10,0); put32(h+12,src); put32(h+16,dst); put16(h+10, csum(0,h,20));
    memcpy(h+20, pl, n); enq(f, 14+20+n);
}
static void s_udp(u32 src, u16 sp, u32 dst, u16 dp, const u8 *d, u32 n, int bc){
    u8 b[1500]; put16(b,sp); put16(b+2,dp); put16(b+4,(u16)(8+n)); put16(b+6,0); memcpy(b+8,d,n);
    s_ip(17, src, dst, b, 8+n, bc);
}

/* ---------------- servers ---------------- */
#define SRV_IP IP4(93,184,216,34)
static void dhcp_srv(const u8 *p, u32 n){
    if(n < 241 || p[0] != 1 || get32(p+236) != 0x63825363) return;
    int t = 0; for(u32 i=240;i<n;){ u8 c=p[i++]; if(c==255)break; if(!c)continue; u8 l=p[i++]; if(c==53) t=p[i]; i+=l; }
    if(t != 1 && t != 3) return;
    u8 r[320]; memset(r,0,sizeof r);
    r[0]=2; r[1]=1; r[2]=6; memcpy(r+4,p+4,4); memcpy(r+10,p+10,2); put32(r+16, IP4(10,0,2,15)); put32(r+20, IP4(10,0,2,2));
    memcpy(r+28,p+28,6); put32(r+236,0x63825363);
    u8 *o = r+240; *o++=53;*o++=1;*o++=(t==1)?2:5;
    *o++=54;*o++=4;put32(o,IP4(10,0,2,2));o+=4; *o++=1;*o++=4;put32(o,0xFFFFFF00);o+=4;
    *o++=3;*o++=4;put32(o,IP4(10,0,2,2));o+=4; *o++=6;*o++=4;put32(o,IP4(10,0,2,3));o+=4; *o++=255;
    s_udp(IP4(10,0,2,2),67,0xFFFFFFFFu,68,r,(u32)(o-r),1);
}
static void dns_srv(u32 dst, u16 sport, const u8 *p, u32 n){
    if(n < 17) return;
    char name[128]; u32 o=12, k=0;
    while(p[o]){ u8 l=p[o++]; if(k) name[k++]='.'; memcpy(name+k,p+o,l); k+=l; o+=l; }
    name[k]=0; o++; u32 qend = o+4;
    u8 r[512]; memcpy(r,p,qend); r[2]=0x81; r[3]=0x80; put16(r+6,0); put16(r+8,0); put16(r+10,0);
    u32 w = qend; int cname = !strcmp(name,"cname.test");
    if(!strcmp(name,"example.test") || cname){
        if(cname){ r[w++]=0xC0; r[w++]=0x0C; put16(r+w,5); put16(r+w+2,1); put32(r+w+4,60); put16(r+w+8,14); w+=10;
                   memcpy(r+w,"\007example\004test\000",14); w+=14; }
        r[w++]=0xC0; r[w++]=0x0C; put16(r+w,1); put16(r+w+2,1); put32(r+w+4,60); put16(r+w+8,4); put32(r+w+10,SRV_IP); w+=14;
        put16(r+6, cname ? 2 : 1);
    } else r[3] = 0x83;                                 /* NXDOMAIN */
    s_udp(dst, 53, IP4(10,0,2,15), sport, r, w, 0);
}
/* TCP server: one connection, window-respecting sender */
static struct { int active; u16 cport, sport; u32 iss, rcv, una, win; u8 *resp; u32 rlen, roff; int fin_sent; char req[512]; u32 reqn; } T;
static void s_tcp(u8 fl, u32 seq, u32 ack, const u8 *d, u32 n, int syn){
    u8 b[1500]; u32 hl = syn ? 24 : 20;
    put16(b,T.sport); put16(b+2,T.cport); put32(b+4,seq); put32(b+8,ack); b[12]=(u8)((hl/4)<<4); b[13]=fl; put16(b+14,65535); put16(b+16,0); put16(b+18,0);
    if(syn){ b[20]=2;b[21]=4;put16(b+22,1460); }
    memcpy(b+hl,d,n);
    u8 ph[12]; put32(ph,SRV_IP); put32(ph+4,IP4(10,0,2,15)); ph[8]=0; ph[9]=6; put16(ph+10,(u16)(hl+n));
    put16(b+16, csum(net_csum_add(0,ph,12), b, hl+n));
    s_ip(6, SRV_IP, IP4(10,0,2,15), b, hl+n, 0);
}
static void pump(void){
    while(T.roff < T.rlen){
        u32 infl = (T.iss + 1 + T.roff) - T.una; u32 seg = T.rlen - T.roff; if(seg > 500) seg = 500;
        if(infl + seg > T.win) return;
        s_tcp(0x18, T.iss+1+T.roff, T.rcv, T.resp + T.roff, seg, 0); T.roff += seg;
    }
    if(T.resp && !T.fin_sent){ T.fin_sent = 1; s_tcp(0x11, T.iss+1+T.rlen, T.rcv, NULL, 0, 0); }
}
static u32 big_len = 300000;
static void build_resp(const char *path){
    char hdr[400]; u8 *body = NULL; u32 bl = 0; int chunked = 0, nolen = 0; const char *status = "200 OK", *loc = NULL;
    if(!strcmp(path,"/file.bin") || !strcmp(path,"/big.bin") || !strcmp(path,"/nolen")){
        bl = !strcmp(path,"/big.bin") ? big_len : 5000; body = malloc(bl); for(u32 i=0;i<bl;i++) body[i]=(u8)(i*7+3);
        nolen = !strcmp(path,"/nolen");
    } else if(!strcmp(path,"/page.html")){ const char *h = "<html><head><title>Fake</title></head><body><h1>Hi</h1><p>See <a href=\"/file.bin\">the file</a>.</p></body></html>"; body = (u8*)strdup(h); bl = (u32)strlen(h);
    } else if(!strcmp(path,"/chunked")){ chunked = 1; body = (u8*)strdup("Hello chunked world, FadalOS!"); bl = 29; }
    else if(!strcmp(path,"/redir")){ status = "302 Found"; loc = "http://example.test/file.bin"; body=malloc(1); }
    else { status = "404 Not Found"; body = (u8*)strdup("nope"); bl = 4; }
    int hn = snprintf(hdr, sizeof hdr, "HTTP/1.%d %s\r\n%s%s%s%sServer: fake\r\n\r\n", chunked?1:0, status,
        (!chunked && !nolen && !loc) ? "Content-Length: " : "", "", "", "");
    /* simpler explicit header assembly */
    hn = 0;
    hn += snprintf(hdr+hn, sizeof hdr-(u32)hn, "HTTP/1.%d %s\r\n", chunked?1:0, status);
    if(loc) hn += snprintf(hdr+hn, sizeof hdr-(u32)hn, "Location: %s\r\nContent-Length: 0\r\n", loc);
    else if(chunked) hn += snprintf(hdr+hn, sizeof hdr-(u32)hn, "Transfer-Encoding: chunked\r\n");
    else if(!nolen) hn += snprintf(hdr+hn, sizeof hdr-(u32)hn, "Content-Length: %u\r\n", bl);
    hn += snprintf(hdr+hn, sizeof hdr-(u32)hn, "Server: fake\r\n\r\n");
    u8 *r = malloc((usize)hn + bl*2 + 64); u32 n = 0; memcpy(r, hdr, (usize)hn); n = (u32)hn;
    if(loc) bl = 0;
    if(chunked){ n += (u32)sprintf((char*)r+n, "A\r\n"); memcpy(r+n, body, 10); n+=10; memcpy(r+n,"\r\n",2); n+=2;
                 n += (u32)sprintf((char*)r+n, "13\r\n"); memcpy(r+n, body+10, 19); n+=19; memcpy(r+n,"\r\n",2); n+=2;
                 n += (u32)sprintf((char*)r+n, "0\r\n\r\n"); }
    else { memcpy(r+n, body, bl); n += bl; }
    T.resp = r; T.rlen = n; T.roff = 0; T.fin_sent = 0; free(body);
}
static void tcp_srv(const u8 *s, u32 len){
    u16 sp = get16(s), dp = get16(s+2); u32 seq = get32(s+4), ack = get32(s+8); u8 fl = s[13]; u32 hl = (u32)(s[12]>>4)*4;
    u32 dl = len - hl; const u8 *d = s + hl;
    if(fl & 2){                                            /* SYN */
        if(dp == 81){ T.cport = sp; T.sport = dp; s_tcp(0x14, 0, seq+1, NULL, 0, 0); return; }
        if(dp == 82) return;                               /* black hole */
        if(drop_syn_once){ drop_syn_once = 0; saw_retx = 1; return; }
        memset(&T, 0, sizeof T); T.active=1; T.cport=sp; T.sport=dp; T.iss=1000; T.rcv=seq+1; T.una=T.iss; T.win=65535;
        s_tcp(0x12, T.iss, T.rcv, NULL, 0, 1); return;
    }
    if(!T.active || sp != T.cport) return;
    if((fl & 0x10) && (s32)(ack - T.una) > 0) T.una = ack;
    T.win = get16(s+14);
    if(dl){
        if(drop_data_once){ drop_data_once = 0; saw_retx = 1; return; }
        if(seq != T.rcv){ s_tcp(0x10, T.iss+1+T.roff, T.rcv, NULL, 0, 0); return; }
        if(T.reqn + dl < sizeof T.req){ memcpy(T.req+T.reqn, d, dl); T.reqn += dl; T.req[T.reqn] = 0; }
        T.rcv += dl; s_tcp(0x10, T.iss+1+T.roff, T.rcv, NULL, 0, 0);
        if(!T.resp && strstr(T.req,"\r\n\r\n")){
            char path[128]; sscanf(T.req, "GET %127s", path); build_resp(path);
        }
    }
    if(fl & 1){ T.rcv++; s_tcp(0x10, T.iss+1+T.rlen+(T.fin_sent?1:0), T.rcv, NULL, 0, 0); }
    pump();
}
static void srv_rx(const u8 *f, u32 n){
    u16 t = get16(f+12);
    if(t == 0x0806){
        const u8 *p = f+14; if(get16(p+6) != 1) return;
        u8 r[28]; memcpy(r,p,28); put16(r+6,2); memcpy(r+8,GWMAC,6); memcpy(r+14,p+24,4); memcpy(r+18,p+8,6); memcpy(r+24,p+14,4);
        u8 fr[60]; memset(fr,0,60); memcpy(fr,CMAC,6); memcpy(fr+6,GWMAC,6); put16(fr+12,0x0806); memcpy(fr+14,r,28); enq(fr,60); return;
    }
    if(t != 0x0800) return;
    const u8 *ip = f+14; u32 ihl = (u32)(ip[0]&15)*4, tot = get16(ip+2);
    if(csum(0, ip, ihl) != 0) bad_csum++;
    u32 src = get32(ip+12), dst = get32(ip+16); const u8 *pl = ip+ihl; u32 pn = tot-ihl;
    if(ip[9]==1 && pl[0]==8){ u8 r[200]; memcpy(r,pl,pn); r[0]=0; put16(r+2,0); put16(r+2,csum(0,r,pn)); s_ip(1,dst,src,r,pn,0); }
    else if(ip[9]==17){
        u16 dp = get16(pl+2);
        if(get16(pl+6)){ u8 ph[12]; put32(ph,src); put32(ph+4,dst); ph[8]=0; ph[9]=17; put16(ph+10,(u16)pn);
            if(csum(net_csum_add(0,ph,12), pl, pn) != 0) bad_csum++; }
        if(dp == 67) dhcp_srv(pl+8, pn-8); else if(dp == 53) dns_srv(src, get16(pl), pl+8, pn-8);
    } else if(ip[9]==6){
        u8 ph[12]; put32(ph,src); put32(ph+4,dst); ph[8]=0; ph[9]=6; put16(ph+10,(u16)pn);
        if(csum(net_csum_add(0,ph,12), pl, pn) != 0) bad_csum++;
        tcp_srv(pl, pn);
    }
    (void)n;
}
static int w_send(const void *f, u32 n){ srv_rx(f, n); return 0; }
static int w_recv(void *b, u32 max){
    if(qh == qt) return 0;
    u32 n = ql[qh%Q]; if(n > max) n = max; memcpy(b, q[qh%Q], n); free(q[qh%Q]); qh++; return (int)n;
}
static struct netdev nd = { "fakenic", {0x52,0x54,0x00,0x12,0x34,0x56}, w_send, w_recv };

/* ---------------- tests ---------------- */
struct cap { u8 *d; u32 n; };
static int collect(void *c, const u8 *d, u32 n){ struct cap *x=c; x->d = realloc(x->d, x->n+n); memcpy(x->d+x->n,d,n); x->n += n; return 0; }
static int body_ok(const struct cap *c, u32 len){
    if(c->n != len) return 0;
    for(u32 i=0;i<len;i++) if(c->d[i] != (u8)(i*7+3)) return 0;
    return 1;
}
static int screen_has(const char *s){
    for(int r=0;r<term_rows;r++){ char line[TERM_MAXC+1]; memcpy(line, term_ch[r], TERM_MAXC); line[TERM_MAXC]=0; if(strstr(line,s)) return 1; }
    return 0;
}
static void type(const char *s){ for(; *s; s++) shell_key(*s); shell_key('\n'); }

int main(void){
    struct http_info hi; struct cap c;
    net_init(&nd); tcp4_use_native();
    printf("[dhcp]\n");
    CHECK(dhcp_start() == 0);
    CHECK(net_cfg.ip == IP4(10,0,2,15) && net_cfg.gw == IP4(10,0,2,2) && net_cfg.dns == IP4(10,0,2,3) && net_cfg.mask == 0xFFFFFF00u);
    printf("[dns]\n");
    CHECK(dns_resolve("example.test") == SRV_IP);
    CHECK(dns_resolve("cname.test") == SRV_IP);
    CHECK(dns_resolve("1.2.3.4") == IP4(1,2,3,4));
    CHECK(dns_resolve("nonexist.test") == 0);
    CHECK(dns_resolve("999.1.1.1") == 0);
    printf("[icmp]\n");
    CHECK(net_ping(IP4(10,0,2,2), 1000) >= 0);
    CHECK(net_ping(IP4(8,8,8,8), 1000) >= 0);
    printf("[tcp4 connect]\n");
    CHECK(tcp4_connect(SRV_IP, 80, 1000) == TCP4_OPEN);
    CHECK(tcp4_connect(SRV_IP, 81, 1000) == TCP4_CLOSED);
    CHECK(tcp4_connect(SRV_IP, 82, 600)  == TCP4_TIMEOUT);
    printf("[http]\n");
    memset(&c,0,sizeof c);
    CHECK(http_get("http://example.test/file.bin", collect, &c, &hi) == 0);
    CHECK(hi.status == 200 && hi.received == 5000 && body_ok(&c, 5000));
    free(c.d); memset(&c,0,sizeof c);
    CHECK(http_get("http://example.test/big.bin", collect, &c, &hi) == 0);
    CHECK(hi.status == 200 && hi.received == big_len && body_ok(&c, big_len));
    free(c.d); memset(&c,0,sizeof c);
    CHECK(http_get("http://example.test/chunked", collect, &c, &hi) == 0);
    CHECK(c.n == 29 && !memcmp(c.d, "Hello chunked world, FadalOS!", 29));
    free(c.d); memset(&c,0,sizeof c);
    CHECK(http_get("http://example.test/redir", collect, &c, &hi) == 0);
    CHECK(hi.redirects == 1 && hi.status == 200 && body_ok(&c, 5000));
    free(c.d); memset(&c,0,sizeof c);
    CHECK(http_get("http://example.test/nolen", collect, &c, &hi) == 0);
    CHECK(body_ok(&c, 5000));
    free(c.d); memset(&c,0,sizeof c);
    CHECK(http_get("http://example.test/missing", collect, &c, &hi) == 0 && hi.status == 404);
    free(c.d); memset(&c,0,sizeof c);
    CHECK(http_get("https://example.test/", collect, &c, &hi) < 0 && strstr(hi.err, "TLS"));
    CHECK(http_get("http://nonexist.test/", collect, &c, &hi) < 0);
    printf("[browser]\n");
    web_init(); CHECK(web.w != NULL);
    web_navigate("http://example.test/page.html", 1);
    CHECK(!strcmp(web.title, "Fake") && web.nlinks == 1 && !strcmp(web.links[0], "http://example.test/file.bin") && web.code == 200 && !web.secure);
    web_navigate(web.links[0], 1); CHECK(!strcmp(web.title, "Binary file"));
    web_back(); CHECK(!strcmp(web.url, "http://example.test/page.html") && !strcmp(web.title, "Fake"));
    web_navigate("example.test/page.html", 1);                    /* no scheme: https first (fails), then http */
    CHECK(!strcmp(web.title, "Fake") && !strcmp(web.url, "http://example.test/page.html"));
    web_navigate("http://example.test/chunked", 1); CHECK(web.nlines >= 1 && web.w[0].ch == 'H' && web.nlinks == 0);
    web_navigate("http://example.test/redir", 1); CHECK(!strcmp(web.url, "http://example.test/file.bin"));
    web_navigate("http://nonexist.test/", 1); CHECK(!strcmp(web.title, "Error") && strstr(web.status, "Failed"));
    { char before[256]; kstrlcpy(before, web.url, sizeof before); web_navigate("mailto:x@y.z", 1); CHECK(strstr(web.status, "Unsupported") && !strcmp(web.url, before)); }
    web_navigate("about:home", 1); CHECK(strstr(web.title, "FadalOS") && web.nlinks >= 4);
    printf("[loss/retransmit]\n");
    drop_syn_once = 1; saw_retx = 0;
    CHECK(http_get("http://example.test/file.bin", collect, &c, &hi) == 0 && saw_retx);
    free(c.d); memset(&c,0,sizeof c);
    drop_data_once = 1; saw_retx = 0;
    CHECK(http_get("http://example.test/file.bin", collect, &c, &hi) == 0 && saw_retx && hi.received == 5000);
    free(c.d); memset(&c,0,sizeof c);
    printf("[checksums seen by server]\n");
    CHECK(bad_csum == 0);
    printf("[shell]\n");
    rfs_init(); term_resize(100, 40);
    shell_init();
    type("ifconfig"); CHECK(screen_has("10.0.2.15") && screen_has("fakenic"));
    type("ping example.test"); CHECK(screen_has("4/4 replies"));
    type("nslookup example.test"); CHECK(screen_has("93.184.216.34"));
    type("wget http://example.test/file.bin"); CHECK(screen_has("saved 5000 bytes to /home/fadal/Downloads/file.bin"));
    type("ls Downloads"); CHECK(screen_has("5000  file.bin"));
    type("cd Downloads"); type("pwd"); CHECK(screen_has("/home/fadal/Downloads")); type("cd ~");
    type("mkdir proj"); type("cd proj"); type("echo x > a.txt"); type("ls"); CHECK(screen_has("a.txt")); type("cd .."); type("rm proj"); CHECK(screen_has("directory not empty"));
    type("rm proj/a.txt"); type("rm proj"); type("ls /home/fadal"); CHECK(screen_has("Documents"));
    type("echo hello fadal > note.txt"); type("cat note.txt"); CHECK(screen_has("hello fadal"));
    type("curl http://example.test/chunked"); CHECK(screen_has("Hello chunked world"));
    type("curl example.test/chunked"); CHECK(screen_has("Hello chunked world"));
    type("portcheck example.test 80"); CHECK(screen_has("open"));
    type("portcheck example.test 81"); CHECK(screen_has("closed"));
    type("scan example.test 80,81"); CHECK(screen_has("1 open"));
    type("netstat"); CHECK(screen_has("10.0.2.15") && screen_has("tcp clients bounded"));
    type("wget https://example.test/x"); CHECK(screen_has("TLS"));
    type("bogus"); CHECK(screen_has("command not found"));
    CHECK(bad_csum == 0);
    printf(fails ? "nettest: %d FAILED\n" : "nettest: all passed\n", fails);
    return fails != 0;
}
