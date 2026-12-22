#include <fadal/kernel.h>
#include <fadal/netstack.h>
#include <fadal/tls.h>

static int ieq(const char *a, const char *b, u32 n){      /* case-insensitive prefix compare */
    for(u32 i=0;i<n;i++){
        char x=a[i], y=b[i];
        if(x>='A'&&x<='Z') x+=32;
        if(y>='A'&&y<='Z') y+=32;
        if(x!=y) return 0;
    }
    return 1;
}
static void seterr(struct http_info *i, const char *m){ kstrlcpy(i->err, m, sizeof i->err); }
void tls_last_error(char *out, usize n);
/* plain TCP or TLS transport */
struct xport { int tcp; struct tls *tls; };
static int x_send(struct xport *x, const void *d, u32 n){ return x->tls ? tls_send(x->tls, d, n) : tcp_send(x->tcp, d, n); }
static int x_recv(struct xport *x, void *b, u32 max, u32 to){ return x->tls ? tls_recv(x->tls, b, max, to) : tcp_recv(x->tcp, b, max, to); }
static void x_close(struct xport *x){ if(x->tls) tls_close(x->tls); else tcp_close(x->tcp); }
static void x_abort(struct xport *x){ if(x->tls) tls_abort(x->tls); else tcp_abort(x->tcp); }

/* chunked-transfer decoder */
struct chunk { int st; u32 left; u32 size; };       /* st: 0 size,1 ext,2 lf,3 data,4 datacr,5 datalf,6 done */
static int feed_chunked(struct chunk *c, const u8 *d, u32 n, http_sink sink, void *ctx, u32 *got){
    u32 i = 0;
    while(i < n && c->st != 6){
        switch(c->st){
        case 0: { u8 ch = d[i++];
            if(ch>='0'&&ch<='9') c->size = c->size*16 + (u32)(ch-'0');
            else if(ch>='a'&&ch<='f') c->size = c->size*16 + (u32)(ch-'a'+10);
            else if(ch>='A'&&ch<='F') c->size = c->size*16 + (u32)(ch-'A'+10);
            else if(ch=='\r') c->st = 2; else c->st = 1;
            break; }
        case 1: if(d[i++]=='\r') c->st = 2; break;
        case 2: i++; if(c->size==0) c->st = 6; else { c->left = c->size; c->st = 3; } break;
        case 3: { u32 k = n - i < c->left ? n - i : c->left;
            if(sink(ctx, d+i, k)) return -1;
            *got += k; i += k; c->left -= k; if(!c->left) c->st = 4; break; }
        case 4: i++; c->st = 5; break;           /* CR */
        case 5: i++; c->st = 0; c->size = 0; break; /* LF */
        }
    }
    return c->st == 6;
}

static int get_once(const char *method, const char *url, http_sink sink, void *ctx, struct http_info *info, char *loc, u32 locsz){
    static char host[96]; static char path[200];
    u16 port = 80;
    loc[0] = 0;
    int https = !strncmp(url, "https://", 8);
    if(!https && strncmp(url, "http://", 7)){ seterr(info, "URL must start with http:// or https://"); return -1; }
    if(https) port = 443;
    const char *h = url + (https ? 8 : 7), *e = h;
    while(*e && *e!='/' && *e!=':') e++;
    u32 hl = (u32)(e - h);
    if(!hl || hl >= sizeof host){ seterr(info,"bad host"); return -1; }
    memcpy(host,h,hl); host[hl]=0;
    if(*e==':'){ port = 0; e++; while(*e>='0'&&*e<='9') port = (u16)(port*10 + (*e++ - '0')); }
    if(*e=='/') kstrlcpy(path, e, sizeof path); else kstrlcpy(path, "/", sizeof path);

    u32 ip = dns_resolve(host);
    if(!ip){ seterr(info,"DNS lookup failed"); return -1; }
    int c = tcp_connect(ip, port, 5000);
    if(c < 0){ seterr(info, c==-2 ? "connection refused" : "connect timeout"); return -1; }
    struct xport xp = { c, NULL };
    info->secure[0] = 0;
    if(https){
        char terr[96] = "";
        xp.tls = tls_connect(c, host, terr, sizeof terr);
        if(!xp.tls){ tcp_abort(c); seterr(info, terr[0] ? terr : "TLS handshake failed"); return -1; }
        kstrlcpy(info->secure, "TLS 1.3, AES-128-GCM, certificate verified", sizeof info->secure);
    }

    char req[400];
    int rl = ksnprintf(req, sizeof req, "%s %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: FadalOS/0.1\r\nAccept: */*\r\nConnection: close\r\n\r\n", method, path, host);
    if(rl <= 0 || (usize)rl >= sizeof req || x_send(&xp, req, (u32)rl) < 0){ x_abort(&xp); seterr(info,"send failed"); return -1; }

    static u8 hb[4096], rb[2048];
    u32 hn = 0; int hdone = 0, chunked = 0, rc = 0, fin = 0;
    struct chunk ck = {0,0,0};
    info->status = 0; info->content_length = 0xFFFFFFFFu; info->received = 0;
    while(!fin){
        int n = x_recv(&xp, rb, sizeof rb, 8000);
        if(n == 0) break;
        if(n < 0){ if(hdone && info->content_length == 0xFFFFFFFFu && n==-2) break; if(n==-2) seterr(info,"receive timeout"); else if(xp.tls) tls_last_error(info->err, sizeof info->err); else seterr(info,"connection reset by server"); rc = -1; break; }
        const u8 *body = rb; u32 bn = (u32)n;
        if(!hdone){
            if(hn + bn > sizeof hb) bn = (u32)(sizeof hb - hn);
            memcpy(hb+hn, rb, bn); hn += bn;
            int end = -1;
            for(u32 i=0; i+3<hn; i++) if(hb[i]=='\r'&&hb[i+1]=='\n'&&hb[i+2]=='\r'&&hb[i+3]=='\n'){ end = (int)i+4; break; }
            if(end < 0){ if(hn >= sizeof hb){ seterr(info,"headers too large"); rc=-1; break; } continue; }
            hdone = 1;
            if(hn > 12 && ieq((char*)hb,"HTTP/1.",7)) info->status = (hb[9]-'0')*100 + (hb[10]-'0')*10 + (hb[11]-'0');
            for(int i=0;i<end;i++) if(i==0 || hb[i-1]=='\n'){
                const char *l = (char*)hb + i;
                if(ieq(l,"content-length:",15)){ u32 v=0; const char *q=l+15; while(*q==' ')q++; while(*q>='0'&&*q<='9') v=v*10+(u32)(*q++-'0'); info->content_length=v; }
                else if(ieq(l,"transfer-encoding:",18)){ const char *q=l+18; while(*q&&*q!='\r'){ if(ieq(q,"chunked",7)) chunked=1; q++; } }
                else if(ieq(l,"location:",9)){ const char *q=l+9; u32 k=0; while(*q==' ')q++; while(*q&&*q!='\r'&&k+1<locsz) loc[k++]=*q++; loc[k]=0; }
            }
            body = hb + end; bn = hn - (u32)end;
        }
        int redirect = info->status>=301 && info->status<=308 && loc[0];
        if(bn && !redirect){
            if(chunked){ int r = feed_chunked(&ck, body, bn, sink, ctx, &info->received); if(r < 0){ rc = -1; seterr(info,"aborted"); break; } if(r == 1) fin = 1; }
            else { if(sink(ctx, body, bn)){ rc=-1; seterr(info,"aborted"); break; } info->received += bn; }
        }
        if(!chunked && info->content_length != 0xFFFFFFFFu && info->received >= info->content_length) fin = 1;
        if(redirect) fin = 1;
    }
    if(rc == 0) x_close(&xp); else x_abort(&xp);
    if(rc == 0 && !hdone){ seterr(info,"no HTTP response"); rc = -1; }
    return rc;
}

int http_request(const char *method, const char *url, http_sink sink, void *ctx, struct http_info *info){
    if(!method || (!method[0])) method = "GET";
    static char cur[256], loc[256];
    memset(info, 0, sizeof *info);
    kstrlcpy(cur, url, sizeof cur);
    for(int hop = 0; hop < 5; hop++){
        info->received = 0; kstrlcpy(info->url, cur, sizeof info->url);
        int r = get_once(method, cur, sink, ctx, info, loc, sizeof loc);
        if(r < 0) return -1;
        if(info->status>=301 && info->status<=308 && loc[0]){
            info->redirects++;
            if(!strncmp(loc,"http://",7) || !strncmp(loc,"https://",8)) kstrlcpy(cur, loc, sizeof cur);
            else if(loc[0]=='/' && loc[1]=='/') {
                const char *scheme_end = strstr(cur, "://");
                if(!scheme_end){ seterr(info,"unsupported redirect"); return -1; }
                u32 sl = (u32)(scheme_end - cur) + 3;
                static char tmp[256];
                if(sl + strlen(loc) > sizeof tmp){ seterr(info,"redirect too long"); return -1; }
                memcpy(tmp, cur, sl); kstrlcpy(tmp + sl, loc + 2, sizeof tmp - sl); kstrlcpy(cur, tmp, sizeof cur);
            }
            else if(loc[0]=='/'){
                const char *h = cur + 7, *e = h; while(*e && *e!='/') e++;
                u32 hl = (u32)(e - cur); static char tmp[256];
                if(hl + strlen(loc) + 1 > sizeof tmp){ seterr(info,"redirect too long"); return -1; }
                memcpy(tmp, cur, hl); tmp[hl]=0; kstrlcpy(tmp+hl, loc, sizeof tmp - hl); kstrlcpy(cur, tmp, sizeof cur);
            } else {
                const char *slash = NULL;
                for(const char *q = cur; *q; q++) if(*q == '/') slash = q;
                if(!slash || slash < cur + 8){ seterr(info,"unsupported redirect"); return -1; }
                static char tmp[256];
                u32 bl = (u32)(slash - cur) + 1;
                if(bl + strlen(loc) + 1 > sizeof tmp){ seterr(info,"redirect too long"); return -1; }
                memcpy(tmp, cur, bl); kstrlcpy(tmp + bl, loc, sizeof tmp - bl); kstrlcpy(cur, tmp, sizeof cur);
            }
            continue;
        }
        return 0;
    }
    seterr(info,"too many redirects"); return -1;
}

int http_get(const char *url, http_sink sink, void *ctx, struct http_info *info){
    return http_request("GET", url, sink, ctx, info);
}
