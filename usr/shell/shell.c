#include <fadal/kernel.h>
#include <fadal/ui.h>
#include <fadal/fs.h>
#include <fadal/net.h>
#include <fadal/netstack.h>
#include <fadal/blk.h>
#include <fadal/web.h>

/* palette: 0 default,1 green,2 red,3 yellow,4 blue,5 magenta,6 cyan,7 grey */
#define C_DEF 0
#define C_GRN 1
#define C_RED 2
#define C_YEL 3
#define C_BLU 4
#define C_MAG 5
#define C_CYN 6
#define C_GRY 7

#define LINE 200
static char line[LINE]; static int len;
static char hist[8][LINE]; static int hn, hpos;
static struct rfile *redir;          /* active ">" target */
static char cwd[96] = RFS_HOME;
static int rp(const char *in, char *out){ return rfs_resolve(cwd, in, out, 96); }

static void out(const char *s){
    if(redir){ rfs_append(redir, s, (u32)strlen(s)); return; }
    term_puts(s);
}
static void pf(const char *fmt, ...) __attribute__((format(printf,1,2)));
static void pf(const char *fmt, ...){
    char b[512]; va_list ap; va_start(ap, fmt); kvsnprintf(b, sizeof b, fmt, ap); va_end(ap); out(b);
}
static void ipstr(char *b, u32 ip){ ksnprintf(b, 16, "%u.%u.%u.%u", ip>>24, (ip>>16)&255, (ip>>8)&255, ip&255); }
static void prompt(void){
    char p[100]; usize n = strlen(RFS_HOME);
    if(!strcmp(cwd, RFS_HOME)) kstrlcpy(p, "~", sizeof p);
    else if(!strncmp(cwd, RFS_HOME "/", n + 1)) ksnprintf(p, sizeof p, "~%s", cwd + n);
    else kstrlcpy(p, cwd, sizeof p);
    term_color(C_GRN); term_puts("fadal@laptop"); term_color(C_DEF); term_puts(":");
    term_color(C_BLU); term_puts(p); term_color(C_DEF); term_puts("$ ");
}

static u32 parse_u(const char *s){ u32 v=0; while(*s>='0'&&*s<='9') v=v*10+(u32)(*s++-'0'); return v; }
static int parse_port(const char *s){
    if(!s || !*s) return 0;
    u32 v = 0;
    while(*s >= '0' && *s <= '9') v = v*10u + (u32)(*s++-'0');
    if(*s || v == 0 || v > 65535) return -1;
    return (int)v;
}

#define SECURITY_SCAN_MAX 16
static int parse_scan_ports(const char *spec, u16 *ports){
    int count = 0;
    if(!spec){ static const u16 defaults[] = {22,25,53,80,443,8080}; for(u32 i=0;i<sizeof defaults/sizeof defaults[0];i++) ports[count++] = defaults[i]; return count; }
    const char *p = spec;
    while(*p){
        while(*p == ',') p++;
        if(!*p) break;
        char tmp[32]; u32 n=0;
        while(*p && *p != ',' && n+1<sizeof tmp) tmp[n++] = *p++;
        tmp[n]=0;
        char *dash = strchr(tmp, '-');
        if(dash){
            *dash=0;
            int first=parse_port(tmp), last=parse_port(dash+1);
            if(first < 0 || last < first || last-first > SECURITY_SCAN_MAX-count) return -1;
            for(int port=first; port<=last && count<SECURITY_SCAN_MAX; port++) ports[count++]=(u16)port;
        } else {
            int port=parse_port(tmp);
            if(port < 0 || count >= SECURITY_SCAN_MAX) return -1;
            ports[count++]=(u16)port;
        }
        if(*p==',') p++;
    }
    return count;
}

/* ---------- commands ---------- */
static void c_help(void){
    term_color(C_YEL); out("FadalOS shell - commands\n"); term_color(C_DEF);
    out("  help                 this list\n  clear                clear screen (Ctrl-L)\n"
        "  echo TEXT [> FILE]   print / write text (>> appends)\n  ls [DIR]  cd DIR  pwd  mkdir DIR  touch FILE\n"
        "  cat FILE             show file    rm PATH   delete file/empty dir\n  whoami  hostname\n"
        "  edit FILE            text editor window (Ctrl-S saves)\n  browse [URL]         open the web browser\n  sync  disk           save to / show data disk\n  uname  uptime  free  neofetch\n  zoom 1|2|3           text size (now bigger)\n"
        "  ifconfig             network status\n  dhcp                 get an address\n"
        "  ping HOST            ICMP echo\n  nslookup HOST        DNS lookup\n"
        "  wget URL [FILE]      download to ~/Downloads (host names use HTTPS, then HTTP)\n"
        "  curl URL             print response body\n  curl -I URL          HTTP HEAD/status\n  curl -o FILE URL     save response\n"
        "  portcheck HOST PORT  TCP connect test\n"
        "  scan HOST [PORTS]    bounded TCP scan (up to 16 ports, 500 ms/port)\n"
        "  netstat              network counters and interface state\n"
        "  reboot\n");
}
static void c_ifconfig(void){
    char a[16], g[16], d[16], m[16];
    if(!net_present()){ term_color(C_RED); out("no network card found\n"); term_color(C_DEF); return; }
    ipstr(a,net_cfg.ip); ipstr(m,net_cfg.mask); ipstr(g,net_cfg.gw); ipstr(d,net_cfg.dns);
    pf("%s  link up\n  mac  %02x:%02x:%02x:%02x:%02x:%02x\n  ip   %s  mask %s\n  gw   %s  dns  %s\n  rx %u pkts (%u B)   tx %u pkts (%u B)\n",
       net_cfg.nic, net_cfg.mac[0],net_cfg.mac[1],net_cfg.mac[2],net_cfg.mac[3],net_cfg.mac[4],net_cfg.mac[5],
       a, m, g, d, net_rx_pkts, net_rx_bytes, net_tx_pkts, net_tx_bytes);
}
static void c_dhcp(void){
    if(!net_present()){ out("no network card\n"); return; }
    out("requesting address...\n");
    if(dhcp_start() == 0){ char a[16]; ipstr(a, net_cfg.ip); term_color(C_GRN); pf("ok: %s\n", a); term_color(C_DEF); }
    else {
        net_cfg.ip = IP4(10,0,2,15);
        net_cfg.mask = IP4(255,255,255,0);
        net_cfg.gw = IP4(10,0,2,2);
        net_cfg.dns = IP4(10,0,2,3);
        term_color(C_YEL);
        out("DHCP no reply - using UTM/QEMU NAT defaults\n");
        term_color(C_GRN);
        out("ok: 10.0.2.15 (gw 10.0.2.2, dns 10.0.2.3)\n");
        term_color(C_DEF);
    }
}
static u32 need_ip(const char *host){
    u32 ip = dns_resolve(host);
    if(!ip){ term_color(C_RED); pf("cannot resolve %s\n", host); term_color(C_DEF); }
    return ip;
}
static void c_ping(const char *host){
    if(!host){ out("usage: ping HOST\n"); return; }
    u32 ip = need_ip(host); if(!ip) return;
    char a[16]; ipstr(a, ip);
    int ok = 0;
    for(int i=0;i<4;i++){
        int r = net_ping(ip, 1500);
        if(r >= 0){ ok++; pf("reply from %s: time=%d ms\n", a, r); }
        else pf("%s: %s\n", a, r == -2 ? "no route (ARP failed)" : "timeout");
        if(r >= 0) delay_ms(300);
    }
    pf("%d/4 replies\n", ok);
}
static void c_nslookup(const char *host){
    if(!host){ out("usage: nslookup HOST\n"); return; }
    u32 ip = need_ip(host); if(!ip) return;
    char a[16]; ipstr(a, ip); pf("%s -> %s\n", host, a);
}
static void c_portcheck(const char *host, const char *port){
    if(!host || !port){ out("usage: portcheck HOST PORT\n"); return; }
    u32 ip = need_ip(host); if(!ip) return;
    tcp4_use_native();
    enum tcp4_result r = tcp4_connect(ip, (u16)parse_u(port), 2000);
    static const char *nm[] = { "open", "closed", "filtered/timeout", "unavailable", "error" };
    pf("%s:%s  %s\n", host, port, nm[r]);
}

static void c_netstat(void){
    if(!net_present()){ out("no network interface\n"); return; }
    char a[16], g[16], d[16];
    ipstr(a, net_cfg.ip); ipstr(g, net_cfg.gw); ipstr(d, net_cfg.dns);
    pf("interface %s  ip %s  gw %s  dns %s\n", net_cfg.nic, a, g, d);
    pf("rx %u packets / %u bytes\n", net_rx_pkts, net_rx_bytes);
    pf("tx %u packets / %u bytes\n", net_tx_pkts, net_tx_bytes);
    pf("tcp clients bounded by kernel (max 4 concurrent)\n");
}

static void c_scan(const char *host, const char *spec){
    if(!host){ out("usage: scan HOST [PORTS]\n"); out("example: scan 192.168.1.10 22,80,443\n"); return; }
    u32 ip = need_ip(host); if(!ip) return;
    u16 ports[SECURITY_SCAN_MAX];
    int count = parse_scan_ports(spec, ports);
    if(count <= 0){ out("scan: invalid ports (use 1-65535, up to 16 ports)\n"); return; }
    tcp4_use_native();
    pf("TCP scan %s (%u ports, 500 ms/port)\n", host, (u32)count);
    int open_count = 0;
    for(int i=0;i<count;i++){
        enum tcp4_result r = tcp4_connect(ip, ports[i], 500);
        if(r == TCP4_OPEN){ term_color(C_GRN); pf("  %u/tcp open\n", (u32)ports[i]); term_color(C_DEF); open_count++; }
        else if(r == TCP4_CLOSED) pf("  %u/tcp closed\n", (u32)ports[i]);
        else if(r == TCP4_TIMEOUT) pf("  %u/tcp filtered/timeout\n", (u32)ports[i]);
    }
    pf("scan complete: %d open\n", open_count);
}

struct dl { struct rfile *f; u32 shown; int print; u32 printed; };
static int sink(void *ctx, const u8 *d, u32 n){
    struct dl *x = ctx;
    if(x->f){ if(rfs_append(x->f, d, n) < 0) return 1; }
    else if(x->printed < 4000){
        for(u32 i=0; i<n && x->printed < 4000; i++, x->printed++){
            char c = (char)d[i]; if(c=='\n' || c=='\t' || (c>=32 && c<127)) term_putc(c); else term_putc('.');
        }
    }
    x->shown += n;
    if(x->f && (x->shown >> 16) != ((x->shown - n) >> 16)) term_putc('.');
    return 0;
}
static void c_get(const char *url, const char *name, int save){
    if(!url){ out(save ? "usage: wget URL [FILE]\n" : "usage: curl URL\n"); return; }
    if(!net_cfg.ip){ term_color(C_RED); out("offline - run: dhcp\n"); term_color(C_DEF); return; }
    struct dl x = {0};
    char fn[96] = "";
    if(save){
        if(name){ if(rp(name, fn) < 0){ out("bad file name\n"); return; } }
        else {
            const char *last = NULL; char base[32] = "index.html";
            for(const char *q = url; *q; q++) if(*q == '/') last = q;
            if(last && last > url + 7 && last[1] && last[1] != '?'){
                kstrlcpy(base, last + 1, sizeof base);
                char *qm = strchr(base, '?'); if(qm) *qm = 0;
            }
            rfs_mkdir(RFS_HOME "/Downloads");
            ksnprintf(fn, sizeof fn, "%s/Downloads/%s", RFS_HOME, base);
        }
        x.f = rfs_create(fn);
        if(!x.f){ out("cannot create file (does the folder exist?)\n"); return; }
    }
    char normalized[256];
    kstrlcpy(normalized, url, sizeof normalized);
    if(!strstr(normalized, "://")){
        ksnprintf(normalized, sizeof normalized, "https://%s", url);
    }
    struct http_info hi;
    int r = http_get(normalized, sink, &x, &hi);
    if(r < 0 && !strstr(url, "://")){
        ksnprintf(normalized, sizeof normalized, "http://%s", url);
        r = http_get(normalized, sink, &x, &hi);
    }
    if(save) term_putc('\n');
    if(r < 0){ term_color(C_RED); pf("\nfailed: %s\n", hi.err); term_color(C_DEF); if(save) rfs_delete(fn); return; }
    if(hi.secure[0]){ term_color(C_CYN); pf("\n[%s]", hi.secure); }
    term_color(hi.status/100==2 ? C_GRN : C_YEL);
    if(save) pf("HTTP %d - saved %u bytes to %s\n", hi.status, hi.received, fn);
    else pf("\nHTTP %d - %u bytes\n", hi.status, hi.received);
    term_color(C_DEF);
    if(save && hi.status/100 != 2) rfs_delete(fn);
}
static void c_ls(const char *arg){
    char path[96]; struct rfile *d;
    if(rp(arg ? arg : ".", path) < 0 || !(d = rfs_find(path))){ out("ls: no such file or directory\n"); return; }
    if(!d->isdir){ pf("%8u  %s\n", d->size, rfs_base(d->name)); return; }
    struct rfile *f; int i = 0;
    for(; (f = rfs_child(path, i)); i++){
        if(f->isdir){ term_color(C_BLU); pf("%8s  %s/\n", "<dir>", rfs_base(f->name)); term_color(C_DEF); }
        else pf("%8u  %s\n", f->size, rfs_base(f->name));
    }
    if(!i) out("(empty)\n");
}
static void c_cat(const char *n){
    char path[96]; struct rfile *f = (n && rp(n, path) == 0) ? rfs_find(path) : NULL;
    if(!f || f->isdir){ out("cat: no such file\n"); return; }
    for(u32 i=0;i<f->size && i<20000;i++){ char c=(char)f->data[i]; char s2[2]={ (c=='\n'||c=='\t'||(c>=32&&c<127))?c:'.',0 }; out(s2); }
    if(f->size && f->data[f->size-1] != '\n') out("\n");
}
static void c_cd(const char *a){
    char path[96]; struct rfile *d;
    if(rp(a ? a : "~", path) < 0 || !(d = rfs_find(path)) || !d->isdir){ out("cd: no such directory\n"); return; }
    kstrlcpy(cwd, path, sizeof cwd);
}
static void c_mkdir(const char *a){
    char path[96]; if(!a || rp(a, path) < 0 || !rfs_mkdir(path)) out("mkdir: cannot create directory\n");
}
static void c_touch(const char *a){
    char path[96]; if(!a || rp(a, path) < 0) { out("usage: touch FILE\n"); return; }
    if(!rfs_find(path) && !rfs_create(path)) out("touch: cannot create file\n");
}
static void c_rm(const char *a){
    char path[96]; if(!a || rp(a, path) < 0){ out("usage: rm PATH\n"); return; }
    int r = rfs_delete(path);
    if(r == -1) out("rm: no such file\n"); else if(r == -2) out("rm: directory not empty\n");
}
static void c_zoom(const char *a){
    int n = a ? (int)parse_u(a) : 0;
    if(!a || gui_set_scale(n) < 0){ pf("usage: zoom 1|2|3   (current %d)\n", gui_scale()); return; }
    pf("zoom %d\n", n);
}
static void c_edit(const char *a){
    char path[96]; if(!a || rp(a, path) < 0){ out("usage: edit FILE\n"); return; }
    struct rfile *f = rfs_find(path);
    if(f && f->isdir){ out("edit: is a directory\n"); return; }
    if(!f && !rfs_create(path)){ out("edit: cannot create file\n"); return; }
    gui_open_editor(path);
}
static void c_sync(void){
    if(!persist_present()){ out("no data disk: files live in RAM only\n"); return; }
    int r = persist_sync();
    if(r == 0) pf("saved to disk (snapshot #%u)\n", persist_seq()); else out(r == -2 ? "disk full\n" : "disk write failed\n");
}
static void c_free(void){ pf("heap: %u KB used / %u KB total\n", (u32)(heap_used()>>10), (u32)(heap_total()>>10)); }
static void c_uptime(void){ u32 s = time_ms()/1000; pf("up %u:%02u:%02u\n", s/3600, (s/60)%60, s%60); }
static void c_neofetch(void){
    char a[16]; ipstr(a, net_cfg.ip);
    u32 s = time_ms()/1000;
    term_color(C_CYN);
    out("   _____         _     _\n  |  ___|_ _  __| | __| |  ");
    term_color(C_GRN); out("fadal"); term_color(C_DEF); out("@"); term_color(C_GRN); out("laptop\n"); term_color(C_CYN);
    out("  | |_ / _` |/ _` |/ _` |  "); term_color(C_DEF); out("----------------\n"); term_color(C_CYN);
    out("  |  _| (_| | (_| | (_| |  "); term_color(C_YEL); out("OS     "); term_color(C_DEF); out("FadalOS 0.1\n"); term_color(C_CYN);
    out("  |_|  \\__,_|\\__,_|\\__,_|  "); term_color(C_YEL); out("Uptime "); term_color(C_DEF); pf("%u min\n", s/60); term_color(C_CYN);
    out("                           "); term_color(C_YEL); out("Shell  "); term_color(C_DEF); out("fsh\n");
    out("                           "); term_color(C_YEL); out("Memory "); term_color(C_DEF); pf("%u/%u MB\n", (u32)(heap_used()>>20), (u32)(heap_total()>>20));
    out("                           "); term_color(C_YEL); out("Net    "); term_color(C_DEF); pf("%s %s\n", net_present()?net_cfg.nic:"none", net_cfg.ip?"online":"offline");
    term_color(C_DEF);
}
static void c_curl(int argc, char **argv){
    if(argc < 2){ out("usage: curl [-I] [-o FILE] URL\n"); return; }
    int head = 0, save = 0;
    const char *url = NULL, *name = NULL;
    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i], "-I") || !strcmp(argv[i], "--head")) head = 1;
        else if(!strcmp(argv[i], "-o") || !strcmp(argv[i], "--output")){
            if(i+1 >= argc){ out("curl: missing output file\n"); return; }
            name = argv[++i]; save = 1;
        } else if(argv[i][0] != '-' && !url) url = argv[i];
        else if(argv[i][0] == '-') pf("curl: unknown option %s\n", argv[i]);
    }
    if(!url){ out("usage: curl [-I] [-o FILE] URL\n"); return; }
    if(save){ c_get(url, name, 1); return; }
    if(!head){ c_get(url, NULL, 0); return; }
    if(!net_cfg.ip){ term_color(C_RED); out("offline - run: dhcp\n"); term_color(C_DEF); return; }
    char normalized[256];
    kstrlcpy(normalized, url, sizeof normalized);
    if(!strstr(normalized, "://")) ksnprintf(normalized, sizeof normalized, "https://%s", url);
    struct http_info hi;
    int r = http_request("HEAD", normalized, sink, NULL, &hi);
    if(r < 0 && !strstr(url, "://")){
        ksnprintf(normalized, sizeof normalized, "http://%s", url);
        r = http_request("HEAD", normalized, sink, NULL, &hi);
    }
    if(r < 0){ term_color(C_RED); pf("failed: %s\n", hi.err); term_color(C_DEF); return; }
    term_color(C_GRN); pf("HTTP %d", hi.status); term_color(C_DEF);
    if(hi.secure[0]) pf("  %s", hi.secure);
    pf("  content-length %u\n", hi.content_length);
}

/* ---------- parser ---------- */
static void run(char *l){
    char *argv[12]; int argc = 0;
    for(char *p = l; *p && argc < 11; ){
        while(*p == ' ') p++;
        if(!*p) break;
        if(*p == '"'){ argv[argc++] = ++p; while(*p && *p != '"') p++; if(*p) *p++ = 0; }
        else { argv[argc++] = p; while(*p && *p != ' ') p++; if(*p) *p++ = 0; }
    }
    argv[argc] = NULL;
    if(!argc) return;
    int cut = argc; redir = NULL;
    for(int i=0;i<argc;i++) if(!strcmp(argv[i],">") || !strcmp(argv[i],">>")){
        if(i+1 >= argc){ out("syntax error\n"); return; }
        char rpth[96]; if(rp(argv[i+1], rpth) < 0){ out("bad path\n"); return; }
        redir = !strcmp(argv[i],">>") && rfs_find(rpth) && !rfs_find(rpth)->isdir ? rfs_find(rpth) : rfs_create(rpth);
        if(!redir){ out("ram disk full\n"); return; }
        cut = i; break;
    }
    argc = cut; argv[argc] = NULL;
    const char *c = argv[0];
    if(!strcmp(c,"help")) c_help();
    else if(!strcmp(c,"clear")) term_clear();
    else if(!strcmp(c,"echo")){ for(int i=1;i<argc;i++){ out(argv[i]); if(i+1<argc) out(" "); } out("\n"); }
    else if(!strcmp(c,"ls")) c_ls(argv[1]);
    else if(!strcmp(c,"cd")) c_cd(argv[1]);
    else if(!strcmp(c,"pwd")) pf("%s\n", cwd);
    else if(!strcmp(c,"mkdir")) c_mkdir(argv[1]);
    else if(!strcmp(c,"touch")) c_touch(argv[1]);
    else if(!strcmp(c,"whoami")) out("fadal\n");
    else if(!strcmp(c,"hostname")) out("laptop\n");
    else if(!strcmp(c,"cat")) c_cat(argv[1]);
    else if(!strcmp(c,"rm")) c_rm(argv[1]);
    else if(!strcmp(c,"uname")) out("FadalOS 0.1 x86_64\n");
    else if(!strcmp(c,"uptime")) c_uptime();
    else if(!strcmp(c,"free")) c_free();
    else if(!strcmp(c,"edit") || !strcmp(c,"nano")) c_edit(argv[1]);
    else if(!strcmp(c,"sync")) c_sync();
    else if(!strcmp(c,"browse") || !strcmp(c,"web")) gui_open_browser(argv[1] ? argv[1] : "about:home");
    else if(!strcmp(c,"disk")){ if(persist_present()) pf("data disk: %u MB, snapshot #%u\n", (u32)(blk_sectors() >> 11), persist_seq()); else out("no data disk (RAM only)\n"); }
    else if(!strcmp(c,"zoom")) c_zoom(argv[1]);
    else if(!strcmp(c,"neofetch")) c_neofetch();
    else if(!strcmp(c,"ifconfig") || !strcmp(c,"ip")) c_ifconfig();
    else if(!strcmp(c,"dhcp")) c_dhcp();
    else if(!strcmp(c,"ping")) c_ping(argv[1]);
    else if(!strcmp(c,"nslookup")) c_nslookup(argv[1]);
    else if(!strcmp(c,"wget")) c_get(argv[1], argv[2], 1);
    else if(!strcmp(c,"curl")) c_curl(argc, argv);
    else if(!strcmp(c,"portcheck")) c_portcheck(argv[1], argv[2]);
    else if(!strcmp(c,"scan")) c_scan(argv[1], argv[2]);
    else if(!strcmp(c,"netstat")) c_netstat();
    else if(!strcmp(c,"reboot")) arch_reboot();
    else { term_color(C_RED); pf("%s: command not found (try: help)\n", c); term_color(C_DEF); }
    redir = NULL;
}

void shell_init(void){
    term_clear();
    term_color(C_CYN); term_puts("FadalOS 0.1");
    term_color(C_DEF); term_puts("  -  type "); term_color(C_YEL); term_puts("help"); term_color(C_DEF); term_puts(" for commands\n\n");
    prompt();
}
void shell_autostart(void){
    if(net_present()){
        term_puts("\n"); c_dhcp(); term_puts("\n");
    } else {
        term_color(C_YEL); term_puts("\nno network card detected (use UTM: e1000 or virtio-net)\n\n"); term_color(C_DEF);
    }
    prompt();
}
void shell_key(int c){
    if(c == '\n'){
        term_putc('\n'); line[len] = 0;
        if(len){ memcpy(hist[hn & 7], line, (usize)len + 1); hn++; }
        hpos = hn; run(line); len = 0; prompt(); return;
    }
    if(c == '\b'){ if(len){ len--; term_putc('\b'); } return; }
    if(c == 0x0C){ term_clear(); prompt(); term_puts(line); return; }
    if(c == 0x03){ term_puts("^C\n"); len = 0; prompt(); return; }
    if(c == KEY_UP || c == KEY_DOWN){
        if(c == KEY_UP && hpos > 0 && hpos > hn - 8) hpos--;
        else if(c == KEY_DOWN && hpos < hn) hpos++;
        while(len){ len--; term_putc('\b'); }
        if(hpos < hn){ kstrlcpy(line, hist[hpos & 7], LINE); len = (int)strlen(line); term_puts(line); }
        return;
    }
    if(c >= 32 && c < 127 && len < LINE - 1){ line[len++] = (char)c; term_putc((char)c); }
}
