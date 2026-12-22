#include <fadal/kernel.h>
#include <fadal/ui.h>
#include <fadal/netstack.h>
#include <fadal/fs.h>
#include <fadal/blk.h>
#include <fadal/web.h>
#include "../../drivers/video/font8x16.h"

/* ============================================================ framebuffer */
static u32 *front, *back, *wall;
static int W, H;                 /* logical drawing size (physical / SC) */
static int PW, PH, PITCH, BGR;   /* physical framebuffer */
static int SC = 1;               /* integer UI scale */
static int clx0, cly0, clx1, cly1;

static void fb_setup(const struct boot_info *bi){
    front = (u32*)(usize)bi->fb_base; PW = (int)bi->fb_width; PH = (int)bi->fb_height;
    PITCH = (int)bi->fb_pitch_px; BGR = (int)bi->fb_bgr; W = PW; H = PH; SC = 1;
}
static inline u32 swaprb(u32 c){ return (c & 0xFF00FF00u) | ((c & 0xFF) << 16) | ((c >> 16) & 0xFF); }
static u32 line_buf[4096] __attribute__((aligned(8)));
static void present_rows(const u32 *src, int sy0, int sy1){
    if(sy0 < 0) sy0 = 0;
    if(sy1 > H) sy1 = H;
    int pw = W * SC; if(pw > PW) pw = PW; if(pw > 4096) pw = 4096;
    for(int sy = sy0; sy < sy1; sy++){
        int y0 = sy * SC; if(y0 >= PH) break;
        const u32 *r = src + (usize)sy * W;
        if(SC == 1){
            if(BGR){ memcpy(front + (usize)y0*PITCH, r, (usize)pw*4); continue; }
            for(int x=0;x<pw;x++) line_buf[x] = swaprb(r[x]);
        } else if(SC == 2){
            u64 *l = (u64*)line_buf;
            for(int x=0;x<W && 2*x+1<4096;x++){ u32 c = BGR ? r[x] : swaprb(r[x]); l[x] = ((u64)c << 32) | c; }
        } else {
            for(int x=0;x<W && 3*x+2<4096;x++){ u32 c = BGR ? r[x] : swaprb(r[x]); line_buf[3*x] = c; line_buf[3*x+1] = c; line_buf[3*x+2] = c; }
        }
        for(int k=0; k<SC && y0+k < PH; k++) memcpy(front + (usize)(y0+k)*PITCH, line_buf, (usize)pw*4);
    }
}
static void clip_reset(void){ clx0 = 0; cly0 = 0; clx1 = W; cly1 = H; }
static void clip_set(int x, int y, int w, int h){
    clx0 = x < 0 ? 0 : x;  cly0 = y < 0 ? 0 : y;
    clx1 = x + w > W ? W : x + w;  cly1 = y + h > H ? H : y + h;
}
static void fill(u32 *b, int x, int y, int w, int h, u32 c){
    int x1 = x + w, y1 = y + h;
    if(x < clx0) x = clx0;
    if(y < cly0) y = cly0;
    if(x1 > clx1) x1 = clx1;
    if(y1 > cly1) y1 = cly1;
    if(x1 <= x || y1 <= y) return;
    for(int j=y; j<y1; j++){
        u32 *p = b + (usize)j*W + x; int n = x1 - x;
        __asm__ volatile("rep stosl":"+D"(p),"+c"(n):"a"(c):"memory");
    }
}
static void rrect(u32 *b, int x, int y, int w, int h, int r, u32 c){
    fill(b, x+r, y, w-2*r, h, c); fill(b, x, y+r, r, h-2*r, c); fill(b, x+w-r, y+r, r, h-2*r, c);
    for(int j=0;j<r;j++) for(int i=0;i<r;i++){
        int dx = r-i-1, dy = r-j-1;
        if(dx*dx + dy*dy <= r*r){
            fill(b, x+i, y+j, 1, 1, c); fill(b, x+w-1-i, y+j, 1, 1, c);
            fill(b, x+i, y+h-1-j, 1, 1, c); fill(b, x+w-1-i, y+h-1-j, 1, 1, c);
        }
    }
}
static void disc(u32 *b, int cx, int cy, int r, u32 c){
    for(int y=-r;y<=r;y++) for(int x=-r;x<=r;x++) if(x*x+y*y <= r*r) fill(b, cx+x, cy+y, 1, 1, c);
}
static void glyph(u32 *b, int x, int y, char ch, u32 c){
    if(ch < 32 || ch > 126) return;
    const unsigned char *g = font8x16[ch - 32];
    for(int j=0;j<16;j++){
        unsigned bits = g[j]; int yy = y + j;
        if(!bits || yy < cly0 || yy >= cly1) continue;
        for(int i=0;i<8;i++){
            int xx = x + i;
            if((bits & (0x80u>>i)) && xx >= clx0 && xx < clx1) b[(usize)yy*W + xx] = c;
        }
    }
}
static void text(u32 *b, int x, int y, const char *s, u32 c){ for(; *s; s++, x += 8) glyph(b, x, y, *s, c); }
static void textc(u32 *b, int x, int y, int w, const char *s, u32 c){      /* centered in w */
    int tw = (int)strlen(s) * 8; text(b, x + (w - tw)/2, y, s, c);
}

/* ============================================================ theme */
#define C_BG1   0x11111B
#define C_BAR   0x181825
#define C_WIN   0x1E1E2E
#define C_TERM  0x11111B
#define C_TITLE 0x2A2B3C
#define C_TITLEF 0x3A3C54
#define C_TEXT  0xCDD6F4
#define C_DIM   0x7F849C
#define C_ACC   0x89B4FA
#define C_GOOD  0xA6E3A1
#define C_BAD   0xF38BA8
#define C_WARN  0xF9E2AF
static const u32 pal[8] = { 0xCDD6F4, 0xA6E3A1, 0xF38BA8, 0xF9E2AF, 0x89B4FA, 0xCBA6F7, 0x94E2D5, 0x7F849C };

static void make_wall(void){
    clip_reset();
    for(int y=0;y<H;y++){
        int t = y * 255 / (H ? H : 1);
        u32 r = (0x26 * (255-t) + 0x11 * t) / 255, g = (0x27 * (255-t) + 0x11 * t) / 255, bl = (0x3B * (255-t) + 0x1B * t) / 255;
        fill(wall, 0, y, W, 1, (r<<16)|(g<<8)|bl);
    }
}
static void ipfmt(char *o, u32 ip){ ksnprintf(o, 16, "%u.%u.%u.%u", ip>>24, (ip>>16)&255, (ip>>8)&255, ip&255); }

/* ============================================================ state */
enum { A_TERM = 1, A_FILES, A_SET, A_MON, A_VIEW, A_EDIT, A_WEB };
enum { ACT_NONE, ACT_TERM, ACT_FILES, ACT_VIEW, ACT_SET, ACT_MON, ACT_SCALE, ACT_DHCP, ACT_REBOOT, ACT_POWEROFF, ACT_EDIT, ACT_NEWEDIT, ACT_WEB, ACT_WEBLOAD, ACT_WEBBACK };
#define MAXW 8
#define TB   24          /* title bar height */
#define TASK 28          /* taskbar height */
struct win {
    int used, type, x, y, w, h, min, max, rx, ry, rw, rh;
    char title[40];
    char path[96]; int sel, scroll; char status[44];      /* files */
    char vfile[96]; int vscroll;                          /* viewer */
    u8 *ebuf; u32 elen, ecur; int etop, eleft, emod, ewarn, eslot; char efile[96];   /* editor */
};
static struct win wins[MAXW];
static int zord[MAXW], nz, focus = -1;
static int mx_, my_, mb_, drag = -1, dragx, dragy;
static int menu_open, menu_sel;
static int dirty = 1, in_render, cur_win = -1;
static u32 last_render, last_click_t; static int last_cx, last_cy;
static int click_pending, click_win, click_x, click_y, click_dbl, key_pending;
static int act, act_n; static char act_arg[96];

static void request(int a, const char *arg, int n){ act = a; act_n = n; kstrlcpy(act_arg, arg ? arg : "", sizeof act_arg); }
static int inside(int px, int py, int x, int y, int w, int h){ return px >= x && px < x + w && py >= y && py < y + h; }

/* ---------- window list ---------- */
static void term_fit(struct win *w){ term_resize((w->w - 16) / 8, (w->h - TB - 12) / 16); }
static void z_remove(int i){
    int k = 0;
    for(int j=0;j<nz;j++) if(zord[j] != i) zord[k++] = zord[j];
    nz = k;
}
static void win_raise(int i){
    z_remove(i); zord[nz++] = i; wins[i].min = 0; focus = i;
}
static void focus_top(void){
    focus = -1;
    for(int k = nz - 1; k >= 0; k--) if(!wins[zord[k]].min){ focus = zord[k]; break; }
}
#define EMAX 65536
static u8 epool[4][EMAX]; static int eused[4];
static void win_close(int i){
    if(wins[i].type == A_EDIT && wins[i].ebuf) eused[wins[i].eslot] = 0;
    wins[i].used = 0; z_remove(i); focus_top();
}
static int find_type(int type){ for(int i=0;i<MAXW;i++) if(wins[i].used && wins[i].type == type) return i; return -1; }
static int win_new(int type, const char *title, int w, int h, int x, int y){
    int i; for(i=0;i<MAXW && wins[i].used;i++) ;
    if(i == MAXW) return -1;
    memset(&wins[i], 0, sizeof wins[i]);
    wins[i].used = 1; wins[i].type = type;
    if(w > W - 4) w = W - 4;
    if(h > H - TASK - 4) h = H - TASK - 4;
    if(x + w > W) x = W - w;
    if(y + h > H - TASK) y = H - TASK - h;
    if(x < 0) x = 0;
    if(y < 0) y = 0;
    wins[i].x = x; wins[i].y = y; wins[i].w = w; wins[i].h = h;
    kstrlcpy(wins[i].title, title, sizeof wins[i].title);
    win_raise(i); return i;
}
static int cascade;
static void open_term(void){
    int i = find_type(A_TERM);
    if(i >= 0){ win_raise(i); return; }
    i = win_new(A_TERM, "fadal@laptop: ~", W * 60 / 100, H - TASK - 12, 6, 6);
    if(i >= 0) term_fit(&wins[i]);
}
static void open_mon(void){
    int i = find_type(A_MON);
    if(i >= 0){ win_raise(i); return; }
    int t = find_type(A_TERM), x = t >= 0 ? wins[t].x + wins[t].w + 8 : W - 240;
    win_new(A_MON, "System Monitor", W - x - 6, 190, x, 6);
}
static void open_set(void){
    int i = find_type(A_SET);
    if(i >= 0){ win_raise(i); return; }
    win_new(A_SET, "System Settings", 340, 290, 40, 20);
}
static void open_files(const char *path){
    cascade = (cascade + 1) % 5;
    int i = win_new(A_FILES, "Files", 400, 250, 20 + cascade * 22, 16 + cascade * 22);
    if(i < 0) return;
    kstrlcpy(wins[i].path, path, sizeof wins[i].path); wins[i].sel = -1;
}
static void open_view(const char *path){
    cascade = (cascade + 1) % 5;
    int i = win_new(A_VIEW, rfs_base(path), 380, 240, 50 + cascade * 22, 30 + cascade * 22);
    if(i >= 0) kstrlcpy(wins[i].vfile, path, sizeof wins[i].vfile);
}
static void open_edit(const char *path){
    for(int i=0;i<MAXW;i++) if(wins[i].used && wins[i].type == A_EDIT && !strcmp(wins[i].efile, path)){ win_raise(i); return; }
    struct rfile *f = rfs_find(path);
    if(!f || f->isdir) return;
    if(f->size > EMAX - 2){ open_view(path); return; }
    int sl = -1; for(int k=0;k<4;k++) if(!eused[k]){ sl = k; break; }
    if(sl < 0) return;
    cascade = (cascade + 1) % 5;
    int i = win_new(A_EDIT, rfs_base(path), 460, 270, 24 + cascade * 20, 14 + cascade * 20);
    if(i < 0) return;
    eused[sl] = 1; wins[i].eslot = sl; wins[i].ebuf = epool[sl];
    memcpy(wins[i].ebuf, f->data, f->size); wins[i].elen = f->size; wins[i].ecur = 0;
    kstrlcpy(wins[i].efile, path, sizeof wins[i].efile);
}
static char urlbuf[WEB_URLMAX]; static int urllen, urlfocus, urlsel, wscroll;
static void web_progress(void);
static void web_sync_url(void){ kstrlcpy(urlbuf, web.url, sizeof urlbuf); urllen = (int)strlen(urlbuf); wscroll = 0; urlsel = 0; }
static void open_web(void){
    int i = find_type(A_WEB);
    if(i >= 0){ win_raise(i); return; }
    web_init(); web_redraw = web_progress;
    win_new(A_WEB, "Web Browser", W - 12, H - TASK - 12, 6, 6);
    if(!web.url[0]) web_navigate("about:home", 0);
    web_sync_url();
}
void gui_open_browser(const char *url){ request(ACT_WEB, url, 0); dirty = 1; }
static void open_new_edit(void){
    char p[96];
    rfs_mkdir(RFS_HOME "/Documents");
    for(int k = 1; k < 200; k++){
        if(k == 1) kstrlcpy(p, RFS_HOME "/Documents/untitled.txt", sizeof p);
        else ksnprintf(p, sizeof p, RFS_HOME "/Documents/untitled%d.txt", k);
        if(!rfs_find(p)) break;
    }
    if(rfs_create(p)) open_edit(p);
}
void gui_open_editor(const char *path){ request(ACT_EDIT, path, 0); dirty = 1; }
static void clamp_windows(void){
    for(int i=0;i<MAXW;i++) if(wins[i].used){
        struct win *w = &wins[i];
        if(w->max){ w->x = 0; w->y = 0; w->w = W; w->h = H - TASK; }
        else {
            if(w->w > W - 4) w->w = W - 4;
            if(w->h > H - TASK - 4) w->h = H - TASK - 4;
            if(w->x + w->w > W) w->x = W - w->w;
            if(w->y + w->h > H - TASK) w->y = H - TASK - w->h;
            if(w->x < 0) w->x = 0;
            if(w->y < 0) w->y = 0;
        }
        if(w->type == A_TERM) term_fit(w);
    }
}

/* ============================================================ widgets (immediate mode) */
static int hit(int x, int y, int w, int h){
    return click_pending && cur_win == click_win && inside(click_x, click_y, x, y, w, h);
}
static int button(u32 *b, int x, int y, int w, int h, const char *label, int active){
    int over = inside(mx_, my_, x, y, w, h);
    rrect(b, x, y, w, h, 3, active ? C_ACC : over ? 0x45475A : 0x313244);
    textc(b, x, y + (h - 16) / 2, w, label, active ? C_BG1 : C_TEXT);
    if(hit(x, y, w, h)){ click_pending = 0; return 1; }
    return 0;
}

/* ============================================================ app: terminal / monitor / settings / viewer / files */
static void draw_term(u32 *b, int x, int y, int w, int h){
    fill(b, x + 3, y, w - 6, h - 3, C_TERM);
    int ox = x + 8, oy = y + 6;
    for(int r=0;r<term_rows;r++) for(int c=0;c<term_cols;c++){
        char ch = term_ch[r][c]; if(ch == ' ') continue;
        glyph(b, ox + c*8, oy + r*16, ch, pal[term_fg[r][c] & 7]);
    }
    fill(b, ox + term_cx*8, oy + term_cy*16 + 2, 8, 13, C_TEXT);
}
static void kv(u32 *b, int x, int y, const char *k, const char *v, u32 vc){ text(b, x, y, k, C_DIM); text(b, x + 80, y, v, vc); }
static void draw_mon(u32 *b, int x, int y, int w, int h){
    (void)h; char s[64], ip[16]; u32 sec = time_ms() / 1000; int px = x + 12, py = y + 10;
    kv(b, px, py, "OS", "FadalOS 0.1", C_TEXT); py += 18;
    kv(b, px, py, "Arch", "x86_64 / UEFI", C_TEXT); py += 18;
    ksnprintf(s, sizeof s, "%u:%02u:%02u", sec/3600, (sec/60)%60, sec%60); kv(b, px, py, "Uptime", s, C_TEXT); py += 18;
    ksnprintf(s, sizeof s, "%u / %u MB", (u32)(heap_used()>>20), (u32)(heap_total()>>20)); kv(b, px, py, "Memory", s, C_TEXT); py += 20;
    fill(b, px, py, w - 24, 6, 0x313244);
    u32 frac = heap_total() ? (u32)((heap_used() >> 10) * (u32)(w - 24) / (heap_total() >> 10)) : 0;
    fill(b, px, py, (int)frac + 2, 6, C_ACC); py += 16;
    int online = net_cfg.ip != 0;
    disc(b, px + 4, py + 8, 4, online ? C_GOOD : C_BAD);
    text(b, px + 16, py, online ? "online" : "offline (dhcp?)", online ? C_GOOD : C_BAD); py += 20;
    ipfmt(ip, net_cfg.ip); kv(b, px, py, "IP", ip, C_TEXT); py += 18;
    ksnprintf(s, sizeof s, "%u / %u pkts", net_rx_pkts, net_tx_pkts); kv(b, px, py, "RX/TX", s, C_TEXT);
}
static void draw_settings(u32 *b, int x, int y, int w, int h){
    (void)h; char s[64], ip[16]; u32 sec = time_ms() / 1000; int px = x + 12, py = y + 8;
    text(b, px, py, "Display", C_ACC); py += 22;
    text(b, px, py + 2, "Text size", C_DIM);
    for(int n = 1; n <= 3; n++){
        char l[4] = { (char)('0' + n), 'x', 0, 0 };
        if(button(b, px + 96 + (n-1) * 44, py, 38, 20, l, SC == n)) request(ACT_SCALE, NULL, n);
    }
    py += 36;
    text(b, px, py, "Network", C_ACC); py += 20;
    int online = net_cfg.ip != 0; ipfmt(ip, net_cfg.ip);
    disc(b, px + 4, py + 8, 4, online ? C_GOOD : C_BAD);
    ksnprintf(s, sizeof s, online ? "online  %s" : "offline", ip); text(b, px + 16, py, s, online ? C_GOOD : C_BAD); py += 22;
    if(button(b, px, py, 112, 20, "Renew DHCP", 0)) request(ACT_DHCP, NULL, 0);
    text(b, px + 124, py + 2, net_present() ? net_cfg.nic : "no NIC", C_DIM);
    py += 36;
    text(b, px, py, "System", C_ACC); py += 20;
    ksnprintf(s, sizeof s, "FadalOS 0.1  up %u:%02u:%02u", sec/3600, (sec/60)%60, sec%60); text(b, px, py, s, C_TEXT); py += 18;
    ksnprintf(s, sizeof s, "RAM %u/%u MB  screen %dx%d", (u32)(heap_used()>>20), (u32)(heap_total()>>20), PW, PH); text(b, px, py, s, C_DIM); py += 18;
    if(persist_present()) ksnprintf(s, sizeof s, "Disk: %u MB, saved #%u", (u32)(blk_sectors() >> 11), persist_seq()); else kstrlcpy(s, "Disk: none (files in RAM only)", sizeof s);
    text(b, px, py, s, persist_present() ? C_GOOD : C_WARN); py += 26;
    if(button(b, px, py, 90, 22, "Restart", 0)) request(ACT_REBOOT, NULL, 0);
    if(button(b, px + 100, py, 100, 22, "Shut down", 0)) request(ACT_POWEROFF, NULL, 0);
    (void)w;
}
static void draw_view(u32 *b, struct win *wn, int x, int y, int w, int h){
    struct rfile *f = rfs_find(wn->vfile);
    fill(b, x + 3, y, w - 6, h - 3, C_TERM);
    if(!f){ text(b, x + 10, y + 8, "(file no longer exists)", C_BAD); return; }
    int cols = (w - 36) / 8, rows = (h - 12) / 16, line = 0, col = 0;
    if(cols < 8) return;
    if(key_pending && cur_win == focus){
        if(key_pending == KEY_DOWN) wn->vscroll++; else if(key_pending == KEY_UP && wn->vscroll > 0) wn->vscroll--;
        else if(key_pending == KEY_PGDN) wn->vscroll += rows - 1; else if(key_pending == KEY_PGUP) wn->vscroll = wn->vscroll > rows ? wn->vscroll - rows : 0;
    }
    if(button(b, x + w - 26, y + 6, 20, 18, "^", 0) && wn->vscroll > 0) wn->vscroll--;
    if(button(b, x + w - 26, y + h - 28, 20, 18, "v", 0)) wn->vscroll++;
    u32 n = f->size > 65536 ? 65536 : f->size; int total = 0;
    for(u32 i=0; i<n; i++){
        char c = (char)f->data[i];
        if(c == '\n'){ line++; col = 0; continue; }
        if(c == '\r') continue;
        if(col >= cols){ line++; col = 0; }
        if(line >= wn->vscroll && line < wn->vscroll + rows){
            if(c == '\t') c = ' ';
            glyph(b, x + 10 + col*8, y + 6 + (line - wn->vscroll)*16, (c >= 32 && c < 127) ? c : '.', C_TEXT);
        }
        col++;
    }
    total = line + 1;
    if(wn->vscroll > total) wn->vscroll = total > 0 ? total - 1 : 0;
}

/* ---- file manager ---- */
static void join(char *out, usize n, const char *dir, const char *name){
    if(!strcmp(dir, "/")) ksnprintf(out, n, "/%s", name); else ksnprintf(out, n, "%s/%s", dir, name);
}
static void files_up(struct win *w){ char p[96]; rfs_parent(w->path, p, sizeof p); kstrlcpy(w->path, p, sizeof w->path); w->sel = -1; w->scroll = 0; }
static void files_open_sel(struct win *w, struct rfile *c){
    if(c->isdir){ kstrlcpy(w->path, c->name, sizeof w->path); w->sel = -1; w->scroll = 0; dirty = 1; }
    else request(ACT_EDIT, c->name, 0);
}
static void draw_files(u32 *b, struct win *w, int x, int y, int cw, int ch){
    char p[96]; int n = 0;
    while(rfs_child(w->path, n)) n++;
    int rows = (ch - 66) / 16; if(rows < 1) rows = 1;
    if(key_pending && cur_win == focus && n > 0){
        int k = key_pending;
        if(k == KEY_DOWN && w->sel < n - 1) w->sel++;
        else if(k == KEY_UP && w->sel > 0) w->sel--;
        else if(k == KEY_UP && w->sel < 0) w->sel = 0;
        else if(k == '\n' && w->sel >= 0){ struct rfile *c = rfs_child(w->path, w->sel); if(c) files_open_sel(w, c); return; }
        else if(k == '\b'){ files_up(w); return; }
        else if(k == KEY_DEL && w->sel >= 0){ struct rfile *c = rfs_child(w->path, w->sel); if(c){ int r = rfs_delete(c->name); kstrlcpy(w->status, r == -2 ? "Folder is not empty" : "Deleted", sizeof w->status); if(w->sel >= n - 1) w->sel = n - 2; } return; }
        if(w->sel < w->scroll) w->scroll = w->sel;
        if(w->sel >= w->scroll + rows) w->scroll = w->sel - rows + 1;
    } else if(key_pending == '\b' && cur_win == focus){ files_up(w); return; }
    /* toolbar */
    int bx = x + 4, by = y + 3;
    if(button(b, bx, by, 34, 18, "Up", 0)){ files_up(w); dirty = 1; return; } bx += 38;
    if(button(b, bx, by, 88, 18, "New Folder", 0)){
        for(int k = 1; k < 100; k++){
            char nm[40]; if(k == 1) kstrlcpy(nm, "New Folder", sizeof nm); else ksnprintf(nm, sizeof nm, "New Folder %d", k);
            join(p, sizeof p, w->path, nm);
            if(!rfs_find(p)){ kstrlcpy(w->status, rfs_mkdir(p) ? "Folder created" : "Cannot create here", sizeof w->status); break; }
        }
        dirty = 1; return;
    }
    bx += 92;
    if(button(b, bx, by, 76, 18, "New File", 0)){
        for(int k = 1; k < 100; k++){
            char nm[40]; if(k == 1) kstrlcpy(nm, "New File.txt", sizeof nm); else ksnprintf(nm, sizeof nm, "New File %d.txt", k);
            join(p, sizeof p, w->path, nm);
            if(!rfs_find(p)){ if(rfs_create(p)) request(ACT_EDIT, p, 0); else kstrlcpy(w->status, "Cannot create here", sizeof w->status); break; }
        }
        dirty = 1; return;
    }
    bx += 80;
    if(button(b, bx, by, 56, 18, "Delete", 0)){
        struct rfile *c = w->sel >= 0 ? rfs_child(w->path, w->sel) : NULL;
        if(c){ int r = rfs_delete(c->name); kstrlcpy(w->status, r == -2 ? "Folder is not empty" : "Deleted", sizeof w->status); w->sel = -1; }
        else kstrlcpy(w->status, "Select something first", sizeof w->status);
        dirty = 1; return;
    }
    /* path bar */
    fill(b, x + 4, y + 24, cw - 8, 18, C_BG1); clip_set(x + 4, y + 24, cw - 8, 18);
    text(b, x + 8, y + 25, w->path, C_ACC); clip_set(x, y, cw, ch);
    /* sidebar */
    static const char *pl[4][2] = { {"Home", RFS_HOME}, {"Documents", RFS_HOME "/Documents"}, {"Downloads", RFS_HOME "/Downloads"}, {"Root /", "/"} };
    for(int k=0;k<4;k++){
        int sy = y + 46 + k * 20, cur = !strcmp(w->path, pl[k][1]);
        if(cur) rrect(b, x + 4, sy, 78, 18, 3, 0x313244);
        text(b, x + 10, sy + 1, pl[k][0], cur ? C_ACC : C_TEXT);
        if(hit(x + 4, sy, 78, 18)){ click_pending = 0; kstrlcpy(w->path, pl[k][1], sizeof w->path); w->sel = -1; w->scroll = 0; dirty = 1; return; }
    }
    fill(b, x + 85, y + 46, 1, ch - 66, 0x313244);
    /* list */
    int lx = x + 90, lw = cw - 96;
    for(int r = 0; r < rows; r++){
        int idx = w->scroll + r; struct rfile *c = rfs_child(w->path, idx); if(!c) break;
        int ry = y + 46 + r * 16;
        if(idx == w->sel) fill(b, lx, ry, lw, 16, 0x313244);
        if(c->isdir){ fill(b, lx + 2, ry + 4, 12, 9, C_ACC); fill(b, lx + 2, ry + 2, 5, 3, C_ACC); }
        else { fill(b, lx + 4, ry + 2, 9, 12, C_TEXT); fill(b, lx + 6, ry + 5, 5, 1, 0x7F849C); fill(b, lx + 6, ry + 8, 5, 1, 0x7F849C); }
        char sz[16]; if(c->isdir) kstrlcpy(sz, "folder", sizeof sz); else ksnprintf(sz, sizeof sz, "%u B", c->size);
        int szw = (int)strlen(sz) * 8;
        clip_set(lx + 18, ry, lw - szw - 24, 16); text(b, lx + 18, ry, rfs_base(c->name), c->isdir ? C_ACC : C_TEXT);
        clip_set(x, y, cw, ch); text(b, lx + lw - szw - 4, ry, sz, C_DIM);
        if(hit(lx, ry, lw, 16)){
            click_pending = 0; w->sel = idx;
            if(click_dbl){ files_open_sel(w, c); return; }
        }
    }
    if(n == 0) text(b, lx + 8, y + 52, "(empty folder)", C_DIM);
    if(w->status[0]) text(b, x + 90, y + ch - 20, w->status, C_DIM);
    else { char s[40]; ksnprintf(s, sizeof s, "%d item%s", n, n == 1 ? "" : "s"); text(b, x + 90, y + ch - 20, s, C_DIM); }
}


/* ---- text editor ---- */
static u32 e_ls(const u8 *e, u32 p){ while(p > 0 && e[p-1] != '\n') p--; return p; }
static u32 e_le(const u8 *e, u32 len, u32 p){ while(p < len && e[p] != '\n') p++; return p; }
static void e_ins(struct win *w, u8 c){
    if(w->elen >= EMAX - 2) return;
    memmove(w->ebuf + w->ecur + 1, w->ebuf + w->ecur, w->elen - w->ecur);
    w->ebuf[w->ecur++] = c; w->elen++; w->emod = 1;
}
static void e_del(struct win *w, u32 at){
    if(at >= w->elen) return;
    memmove(w->ebuf + at, w->ebuf + at + 1, w->elen - at - 1); w->elen--; w->emod = 1;
}
static void e_up(struct win *w){
    u32 ls = e_ls(w->ebuf, w->ecur), col = w->ecur - ls;
    if(!ls) return;
    u32 pls = e_ls(w->ebuf, ls - 1), plen = ls - 1 - pls;
    w->ecur = pls + (col < plen ? col : plen);
}
static void e_down(struct win *w){
    u32 ls = e_ls(w->ebuf, w->ecur), col = w->ecur - ls, le = e_le(w->ebuf, w->elen, w->ecur);
    if(le >= w->elen) return;
    u32 nls = le + 1, nle = e_le(w->ebuf, w->elen, nls);
    w->ecur = nls + (col < nle - nls ? col : nle - nls);
}
static int e_save(struct win *w){
    struct rfile *f = rfs_create(w->efile);
    if(!f || (w->elen && rfs_append(f, w->ebuf, w->elen) < 0)){ kstrlcpy(w->status, "Save failed", sizeof w->status); return -1; }
    w->emod = 0; w->ewarn = 0; kstrlcpy(w->status, "Saved", sizeof w->status); return 0;
}
static void draw_edit(u32 *b, struct win *w, int x, int y, int cw, int ch){
    u8 *e = w->ebuf;
    int ty = y + 24, th = ch - 24 - 22, rows = th / 16, gut = 44, tx = x + 3 + gut, cols = (cw - 6 - gut) / 8;
    if(rows < 1) rows = 1;
    if(cols < 4) cols = 4;
    if(key_pending && cur_win == focus){
        int k = key_pending;
        if(k == KEY_LEFT && w->ecur > 0) w->ecur--;
        else if(k == KEY_RIGHT && w->ecur < w->elen) w->ecur++;
        else if(k == KEY_UP) e_up(w);
        else if(k == KEY_DOWN) e_down(w);
        else if(k == KEY_PGUP){ for(int i=0;i<rows;i++) e_up(w); }
        else if(k == KEY_PGDN){ for(int i=0;i<rows;i++) e_down(w); }
        else if(k == KEY_HOME) w->ecur = e_ls(e, w->ecur);
        else if(k == KEY_END) w->ecur = e_le(e, w->elen, w->ecur);
        else if(k == '\b'){ if(w->ecur > 0){ w->ecur--; e_del(w, w->ecur); } }
        else if(k == KEY_DEL) e_del(w, w->ecur);
        else if(k == '\n') e_ins(w, '\n');
        else if(k == '\t'){ for(int i=0;i<4;i++) e_ins(w, ' '); }
        else if(k == 19) e_save(w);
        else if(k >= 32 && k < 127) e_ins(w, (u8)k);
        if(k != 19 && w->status[0] && k != KEY_LEFT && k != KEY_RIGHT) w->status[0] = 0;
    }
    /* toolbar */
    if(button(b, x + 4, y + 3, 54, 18, "Save", 0)) e_save(w);
    clip_set(x + 62, y + 3, cw - 70, 18); text(b, x + 64, y + 4, rfs_base(w->efile), C_ACC); clip_set(x, y, cw, ch);
    /* cursor line/col and scrolling */
    int cl = 0; u32 cs = 0;
    for(u32 i=0;i<w->ecur;i++) if(e[i] == '\n'){ cl++; cs = i + 1; }
    int cc = (int)(w->ecur - cs);
    if(cl < w->etop) w->etop = cl;
    if(cl >= w->etop + rows) w->etop = cl - rows + 1;
    if(cc < w->eleft) w->eleft = cc;
    if(cc >= w->eleft + cols) w->eleft = cc - cols + 1;
    /* click to place cursor */
    if(hit(tx, ty, cols * 8, rows * 16)){
        click_pending = 0;
        int tl = w->etop + (click_y - ty) / 16, tc = w->eleft + (click_x - tx) / 8; u32 p = 0; int line = 0;
        while(line < tl){ u32 le2 = e_le(e, w->elen, p); if(le2 >= w->elen) break; p = le2 + 1; line++; }
        u32 le2 = e_le(e, w->elen, p); u32 np = p + (u32)tc; w->ecur = np > le2 ? le2 : np;
    }
    /* text */
    fill(b, x + 3, ty, cw - 6, th, C_TERM); fill(b, x + 3 + gut - 4, ty, 1, th, 0x313244);
    u32 pos = 0; int line = 0;
    for(;;){
        u32 le = e_le(e, w->elen, pos);
        if(line >= w->etop + rows) break;
        if(line >= w->etop){
            int ry = ty + (line - w->etop) * 16; char num[8]; ksnprintf(num, sizeof num, "%4d", line + 1);
            text(b, x + 5, ry, num, line == cl ? C_TEXT : 0x585B70);
            clip_set(tx, ty, cols * 8, th);
            for(int c = 0; c < cols; c++){
                u32 idx = pos + (u32)w->eleft + (u32)c; if(idx >= le) break;
                u8 ch2 = e[idx]; glyph(b, tx + c * 8, ry, (ch2 >= 32 && ch2 < 127) ? (char)ch2 : ' ', C_TEXT);
            }
            clip_set(x, y, cw, ch);
        }
        if(le >= w->elen) break;
        pos = le + 1; line++;
    }
    if(cc - w->eleft >= 0) fill(b, tx + (cc - w->eleft) * 8, ty + (cl - w->etop) * 16 + 1, 2, 14, C_ACC);
    /* status */
    char st[48]; ksnprintf(st, sizeof st, "Ln %d, Col %d", cl + 1, cc + 1);
    text(b, x + cw - (int)strlen(st) * 8 - 8, y + ch - 20, st, C_DIM);
    clip_set(x, y + ch - 22, cw - (int)strlen(st) * 8 - 16, 22);
    text(b, x + 8, y + ch - 20, w->status[0] ? w->status : (w->emod ? "Modified - Ctrl-S to save" : "Ctrl-S saves"), w->emod ? C_WARN : C_DIM);
    clip_set(x, y, cw, ch);
    ksnprintf(w->title, sizeof w->title, "%s%s", rfs_base(w->efile), w->emod ? " *" : "");
}

/* ---- web browser ---- */
static int web_link_at(int px, int py, int cx, int cy, int rows){
    int line = wscroll + (py - (cy + 4)) / 16, col = (px - (cx + 4)) / 8;
    if(py < cy + 4 || col < 0 || line < 0 || line >= (int)web.nlines || line >= wscroll + rows) return 0;
    u32 idx = web.ls[line] + (u32)col;
    return idx < web.le[line] ? web.w[idx].link : 0;
}
static void draw_web(u32 *b, struct win *w, int x, int y, int cw, int ch){
    int sb = 12, tbh = 22, cx = x + 3, cy = y + tbh + 2, cwid = cw - 6 - sb, chh = ch - tbh - 2 - 20;
    int cols = (cwid - 8) / 8, rows = chh / 16; if(rows < 1) rows = 1;
    if(cols < 8) cols = 8;
    if(web.cols != cols) web_layout(cols);
    int maxs = (int)web.nlines > rows ? (int)web.nlines - rows : 0;
    if(key_pending && cur_win == focus){
        int k = key_pending;
        if(urlfocus){
            if(k == '\n'){ urlfocus = 0; request(ACT_WEBLOAD, urlbuf, 0); }
            else if(k == 27) urlfocus = 0;
            else if(k == '\b'){ if(urlsel){ urllen = 0; urlbuf[0] = 0; urlsel = 0; } else if(urllen > 0) urlbuf[--urllen] = 0; }
            else if(k >= 32 && k < 127){ if(urlsel){ urllen = 0; urlbuf[0] = 0; urlsel = 0; } if(urllen < WEB_URLMAX - 2){ urlbuf[urllen++] = (char)k; urlbuf[urllen] = 0; } }
        } else if(k == KEY_UP) wscroll--; else if(k == KEY_DOWN) wscroll++;
        else if(k == KEY_PGUP) wscroll -= rows - 1; else if(k == KEY_PGDN || k == ' ') wscroll += rows - 1;
        else if(k == KEY_HOME) wscroll = 0; else if(k == KEY_END) wscroll = maxs;
        else if(k == '\b') request(ACT_WEBBACK, NULL, 0);
        else if(k == 12 || k == '/'){ urlfocus = 1; urlsel = 1; }
    }
    if(wscroll > maxs) wscroll = maxs;
    if(wscroll < 0) wscroll = 0;
    /* toolbar */
    if(button(b, x + 4, y + 3, 26, 18, "<", 0)) request(ACT_WEBBACK, NULL, 0);
    int ux = x + 34, uw = cw - 34 - 44;
    rrect(b, ux, y + 3, uw, 18, 3, urlfocus ? 0x313244 : C_BG1);
    clip_set(ux + 4, y + 3, uw - 8, 18);
    { int tw = (int)strlen(urlbuf) * 8, off = tw > uw - 16 ? tw - (uw - 16) : 0;
      if(urlfocus && urlsel && tw) fill(b, ux + 5 - off, y + 4, tw, 16, 0x45475A);
      text(b, ux + 5 - off, y + 4, urlbuf, urlfocus ? C_TEXT : C_DIM);
      if(urlfocus && !urlsel) fill(b, ux + 5 - off + tw, y + 5, 2, 14, C_ACC); }
    clip_set(x, y, cw, ch);
    if(hit(ux, y + 3, uw, 18)){ click_pending = 0; urlfocus = 1; urlsel = 1; }
    if(button(b, x + cw - 40, y + 3, 36, 18, "Go", 0)){ urlfocus = 0; request(ACT_WEBLOAD, urlbuf, 0); }
    /* page */
    fill(b, cx, cy, cwid, chh, C_TERM);
    clip_set(cx, cy, cwid, chh);
    for(int r = 0; r < rows && wscroll + r < (int)web.nlines; r++){
        u32 s = web.ls[wscroll + r], e = web.le[wscroll + r]; int ry = cy + 4 + r * 16;
        for(u32 i = s; i < e && (int)(i - s) < cols; i++){
            struct wc *c = &web.w[i]; u32 col = pal[c->attr & 7]; int gx = cx + 4 + (int)(i - s) * 8;
            glyph(b, gx, ry, (char)c->ch, col);
            if(c->attr & 16) glyph(b, gx + 1, ry, (char)c->ch, col);
            if(c->attr & 8) fill(b, gx, ry + 14, 8, 1, col);
        }
    }
    if(web.loading) textc(b, cx, cy + chh / 2 - 8, cwid, "Loading ...", C_WARN);
    clip_set(x, y, cw, ch);
    int hov = inside(mx_, my_, cx, cy, cwid, chh) ? web_link_at(mx_, my_, cx, cy, rows) : 0;
    if(hit(cx, cy, cwid, chh)){
        click_pending = 0; urlfocus = 0;
        int l = web_link_at(click_x, click_y, cx, cy, rows);
        if(l > 0) request(ACT_WEBLOAD, web.links[l - 1], 0);
    }
    /* scrollbar */
    fill(b, cx + cwid, cy, sb, chh, 0x181825);
    if(web.nlines > (u32)rows){
        int th = chh * rows / (int)web.nlines; if(th < 16) th = 16;
        int ty = maxs ? cy + (chh - th) * wscroll / maxs : cy;
        rrect(b, cx + cwid + 2, ty, sb - 4, th, 3, 0x585B70);
        if(hit(cx + cwid, cy, sb, chh)){ click_pending = 0; if(click_y < ty) wscroll -= rows - 1; else if(click_y > ty + th) wscroll += rows - 1; }
    }
    /* status line */
    int sy = y + ch - 18;
    clip_set(x + 4, sy, cw - 60, 18);
    text(b, x + 6, sy + 1, hov ? web.links[hov - 1] : web.status, hov ? C_ACC : C_DIM);
    clip_set(x, y, cw, ch);
    if(web.secure) text(b, x + cw - 56, sy + 1, "[TLS]", C_GOOD);
    else if(!strncmp(web.url, "http://", 7)) text(b, x + cw - 56, sy + 1, "[open]", C_WARN);
    ksnprintf(w->title, sizeof w->title, "%s - Browser", web.title[0] ? web.title : web.url);
}

/* ============================================================ window chrome */
static void draw_window(u32 *b, int i){
    struct win *w = &wins[i]; int foc = (i == focus);
    clip_reset();
    rrect(b, w->x + 3, w->y + 4, w->w, w->h, 6, 0x0B0B12);
    rrect(b, w->x, w->y, w->w, w->h, 6, C_WIN);
    u32 tc = foc ? C_TITLEF : C_TITLE;
    rrect(b, w->x, w->y, w->w, TB, 6, tc); fill(b, w->x, w->y + TB - 6, w->w, 6, tc);
    disc(b, w->x + 12, w->y + 12, 4, C_BAD); disc(b, w->x + 28, w->y + 12, 4, C_WARN); disc(b, w->x + 44, w->y + 12, 4, C_GOOD);
    clip_set(w->x + 56, w->y, w->w - 64, TB);
    int tw = (int)strlen(w->title) * 8, tx = w->x + (w->w - tw) / 2; if(tx < w->x + 56) tx = w->x + 56;
    text(b, tx, w->y + 4, w->title, foc ? C_TEXT : C_DIM);
    int cx = w->x, cy = w->y + TB, cw = w->w, ch = w->h - TB;
    clip_set(cx, cy, cw, ch); cur_win = i;
    switch(w->type){
    case A_TERM:  draw_term(b, cx, cy, cw, ch); break;
    case A_MON:   draw_mon(b, cx, cy, cw, ch); break;
    case A_SET:   draw_settings(b, cx, cy, cw, ch); break;
    case A_VIEW:  draw_view(b, w, cx, cy, cw, ch); break;
    case A_FILES: draw_files(b, w, cx, cy, cw, ch); break;
    case A_EDIT:  draw_edit(b, w, cx, cy, cw, ch); break;
    case A_WEB:   draw_web(b, w, cx, cy, cw, ch); break;
    }
    cur_win = -1; clip_reset();
}

/* ============================================================ taskbar + start menu */
static const char *menu_items[] = { "Terminal", "Files - Home", "Downloads", "Files - Root (/)", "Text Editor", "Web Browser", "System Monitor", "System Settings", "-", "Restart", "Shut down" };
#define NMENU 11
#define MENU_W 196
static int menu_h(void){ int h = 8; for(int i=0;i<NMENU;i++) h += menu_items[i][0] == '-' ? 8 : 22; return h; }
static int menu_y0(void){ return H - TASK - menu_h() - 2; }
static int menu_item_y(int i){ int y = menu_y0() + 4; for(int k=0;k<i;k++) y += menu_items[k][0] == '-' ? 8 : 22; return y; }
static int menu_next(int s, int d){ for(int k=0;k<NMENU;k++){ s = (s + d + NMENU) % NMENU; if(menu_items[s][0] != '-') return s; } return s; }
static void menu_activate(int i){
    switch(i){
    case 0: request(ACT_TERM, NULL, 0); break;
    case 1: request(ACT_FILES, RFS_HOME, 0); break;
    case 2: request(ACT_FILES, RFS_HOME "/Downloads", 0); break;
    case 3: request(ACT_FILES, "/", 0); break;
    case 4: request(ACT_NEWEDIT, NULL, 0); break;
    case 5: request(ACT_WEB, "", 0); break;
    case 6: request(ACT_MON, NULL, 0); break;
    case 7: request(ACT_SET, NULL, 0); break;
    case 9: request(ACT_REBOOT, NULL, 0); break;
    case 10: request(ACT_POWEROFF, NULL, 0); break;
    }
}
static int task_btn_w(void){
    int n = 0; for(int i=0;i<MAXW;i++) if(wins[i].used) n++;
    int avail = W - 70 - 170; int w = n ? avail / n : 110; return w > 120 ? 120 : (w < 40 ? 40 : w);
}
static void draw_task(u32 *b){
    clip_reset();
    int y = H - TASK;
    fill(b, 0, y, W, TASK, C_BAR); fill(b, 0, y, W, 1, 0x313244);
    rrect(b, 4, y + 3, 58, 22, 4, menu_open ? 0x74C7EC : C_ACC);
    fill(b, 10, y + 9, 4, 4, C_BG1); fill(b, 15, y + 9, 4, 4, C_BG1); fill(b, 10, y + 14, 4, 4, C_BG1); fill(b, 15, y + 14, 4, 4, C_BG1);
    text(b, 24, y + 6, "Start", C_BG1);
    int bw = task_btn_w(), bx = 70;
    for(int i=0;i<MAXW;i++) if(wins[i].used){
        int act_ = (i == focus && !wins[i].min);
        rrect(b, bx, y + 3, bw - 4, 22, 3, act_ ? 0x45475A : 0x2A2B3C);
        clip_set(bx + 4, y, bw - 12, TASK); text(b, bx + 6, y + 6, wins[i].title, wins[i].min ? C_DIM : C_TEXT); clip_reset();
        bx += bw;
    }
    char s[40], ip[16]; u32 sec = time_ms() / 1000; int online = net_cfg.ip != 0; ipfmt(ip, net_cfg.ip);
    ksnprintf(s, sizeof s, "%02u:%02u:%02u", sec/3600, (sec/60)%60, sec%60);
    text(b, W - 70, y + 6, s, C_TEXT);
    ksnprintf(s, sizeof s, online ? "%s" : "offline", ip);
    int nw = (int)strlen(s) * 8;
    text(b, W - 70 - nw - 14, y + 6, s, online ? C_GOOD : C_BAD);
    disc(b, W - 70 - nw - 22, y + 14, 4, online ? C_GOOD : C_BAD);
}
static void draw_menu(u32 *b){
    if(!menu_open) return;
    clip_reset();
    int h = menu_h(), y0 = menu_y0();
    rrect(b, 7, y0 + 3, MENU_W, h, 6, 0x0B0B12);
    rrect(b, 4, y0, MENU_W, h, 6, 0x24253A);
    for(int i=0;i<NMENU;i++){
        int y = menu_item_y(i);
        if(menu_items[i][0] == '-'){ fill(b, 12, y + 3, MENU_W - 16, 1, 0x45475A); continue; }
        int over = inside(mx_, my_, 6, y, MENU_W - 4, 22);
        if(over || i == menu_sel) rrect(b, 8, y, MENU_W - 12, 22, 4, 0x45475A);
        text(b, 18, y + 3, menu_items[i], i >= 9 ? C_BAD : C_TEXT);
    }
}

/* ============================================================ cursor (drawn straight onto the framebuffer) */
static const char *arrow[17] = {
    "X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ", "X....X      ",
    "X.....X     ", "X......X    ", "X.......X   ", "X........X  ", "X.....XXXXX ", "X..X..X     ",
    "X.X X..X    ", "XX  X..X    ", "X    X..X   ", "     X..X   ", "      XX    " };
#define CW_ 12
#define CH_ 17
static u32 cur_save[CW_ * 3 * CH_ * 3];
static int cur_vis, cur_px, cur_py, cur_pw, cur_ph;
static void cursor_hide(void){
    if(!cur_vis || !front) return;
    for(int y=0;y<cur_ph;y++) for(int x=0;x<cur_pw;x++) front[(usize)(cur_py+y)*PITCH + cur_px + x] = cur_save[y*cur_pw + x];
    cur_vis = 0;
}
static void cursor_show(void){
    if(!front) return;
    int px = mx_ * SC, py = my_ * SC, pw = CW_ * SC, ph = CH_ * SC;
    if(px + pw > PW) pw = PW - px;
    if(py + ph > PH) ph = PH - py;
    if(pw <= 0 || ph <= 0) return;
    cur_px = px; cur_py = py; cur_pw = pw; cur_ph = ph;
    for(int y=0;y<ph;y++) for(int x=0;x<pw;x++){
        cur_save[y*pw + x] = front[(usize)(py+y)*PITCH + px + x];
        char c = arrow[y / SC][x / SC];
        if(c == 'X') front[(usize)(py+y)*PITCH + px + x] = 0x000000;
        else if(c == '.') front[(usize)(py+y)*PITCH + px + x] = 0xFFFFFF;
    }
    cur_vis = 1;
}

/* ============================================================ render / events */
static void run_pending(void);
static u32 last_tray;
static void web_progress(void){ dirty = 1; gui_render(); }
static void compose(u32 *b){
    memcpy(b, wall, (usize)W*H*4);
    for(int k=0;k<nz;k++) if(!wins[zord[k]].min) draw_window(b, zord[k]);
    draw_task(b); draw_menu(b);
}
static void render_range(int y0, int y1, int full){
    if(in_render || !front) return;
    in_render = 1; cursor_hide();
    if(full) compose(back); else { draw_task(back); }
    if(full) present_rows(back, y0, y1);
    cursor_show();
    in_render = 0;
}
void gui_render(void){
    if(in_render || !front) return;
    render_range(0, H, 1);
    last_render = last_tray = time_ms(); term_dirty = 0; dirty = 0;
    click_pending = 0; key_pending = 0;
    run_pending();
}
/* clock/tray only: repaint just the taskbar rows (cheap) */
static void render_tray(void){
    if(in_render || !front) return;
    in_render = 1; cursor_hide();
    draw_task(back); present_rows(back, H - TASK, H);
    cursor_show();
    last_tray = time_ms();
    in_render = 0;
}
/* live windows (monitor/settings): recompose, present only the rows they cover + tray */
static int live_rows(int *y0, int *y1){
    int found = 0;
    for(int i=0;i<MAXW;i++) if(wins[i].used && !wins[i].min && (wins[i].type == A_MON || wins[i].type == A_SET)){
        int a = wins[i].y, b = wins[i].y + wins[i].h + 6;
        if(!found || a < *y0) *y0 = a;
        if(!found || b > *y1) *y1 = b;
        found = 1;
    }
    return found;
}
static void run_pending(void){
    int a = act, n = act_n; char arg[96]; kstrlcpy(arg, act_arg, sizeof arg);
    act = ACT_NONE; if(a == ACT_NONE) return;
    dirty = 1;
    switch(a){
    case ACT_TERM:  open_term(); break;
    case ACT_FILES: open_files(arg); break;
    case ACT_VIEW:  open_view(arg); break;
    case ACT_EDIT:  open_edit(arg); break;
    case ACT_NEWEDIT: open_new_edit(); break;
    case ACT_WEB:   open_web(); if(arg[0]) request(ACT_WEBLOAD, arg, 0); break;
    case ACT_WEBLOAD: open_web(); web_navigate(arg, 1); web_sync_url(); break;
    case ACT_WEBBACK: web_back(); web_sync_url(); break;
    case ACT_SET:   open_set(); break;
    case ACT_MON:   open_mon(); break;
    case ACT_SCALE: gui_set_scale(n); break;
    case ACT_DHCP:  term_color(0); dhcp_start(); break;
    case ACT_REBOOT: arch_reboot(); break;
    case ACT_POWEROFF: arch_poweroff(); break;
    }
}
void gui_tick(void){
    if(!front || in_render) return;
    u32 now = time_ms();
    if((dirty || term_dirty) && (u32)(now - last_render) >= 30){ gui_render(); return; }
    if((u32)(now - last_tray) >= 1000){
        int y0, y1;
        if(live_rows(&y0, &y1)){
            in_render = 1; cursor_hide(); compose(back);
            present_rows(back, y0, y1); present_rows(back, H - TASK, H);
            cursor_show(); in_render = 0; last_tray = time_ms();
        } else render_tray();
    }
}
void gui_cursor(int *x, int *y){ *x = mx_; *y = my_; }

static void toggle_max(int i){
    struct win *w = &wins[i];
    if(!w->max){ w->rx = w->x; w->ry = w->y; w->rw = w->w; w->rh = w->h; w->x = 0; w->y = 0; w->w = W; w->h = H - TASK; w->max = 1; }
    else { w->x = w->rx; w->y = w->ry; w->w = w->rw; w->h = w->rh; w->max = 0; }
    if(w->type == A_TERM) term_fit(w);
}
static void on_press(void){
    u32 now = time_ms();
    int dbl = (u32)(now - last_click_t) < 450 && (mx_ - last_cx) * (mx_ - last_cx) + (my_ - last_cy) * (my_ - last_cy) < 64;
    last_click_t = dbl ? 0 : now; last_cx = mx_; last_cy = my_;
    dirty = 1;
    if(menu_open){
        int on_start = inside(mx_, my_, 4, H - TASK + 3, 58, 22);
        if(inside(mx_, my_, 4, menu_y0(), MENU_W, menu_h())){
            for(int i=0;i<NMENU;i++) if(menu_items[i][0] != '-' && inside(mx_, my_, 6, menu_item_y(i), MENU_W - 4, 22)){
                menu_open = 0; menu_activate(i); break;
            }
            return;
        }
        menu_open = 0; if(on_start) return;
    }
    if(my_ >= H - TASK){
        if(inside(mx_, my_, 4, H - TASK + 3, 58, 22)){ menu_open = 1; menu_sel = 0; return; }
        int bw = task_btn_w(), bx = 70;
        for(int i=0;i<MAXW;i++) if(wins[i].used){
            if(inside(mx_, my_, bx, H - TASK + 3, bw - 4, 22)){
                if(wins[i].min || i != focus) win_raise(i); else { wins[i].min = 1; focus_top(); }
                return;
            }
            bx += bw;
        }
        return;
    }
    for(int k = nz - 1; k >= 0; k--){
        int i = zord[k]; struct win *w = &wins[i];
        if(w->min || !inside(mx_, my_, w->x, w->y, w->w, w->h)) continue;
        win_raise(i);
        if(my_ < w->y + TB){
            if(inside(mx_, my_, w->x + 6, w->y + 4, 14, 16)){ if(w->type == A_TERM){ w->min = 1; focus_top(); }
                else if(w->type == A_EDIT && w->emod && !w->ewarn){ w->ewarn = 1; kstrlcpy(w->status, "Unsaved changes! Close again to discard", sizeof w->status); }
                else win_close(i);
                return; }
            if(inside(mx_, my_, w->x + 22, w->y + 4, 14, 16)){ w->min = 1; focus_top(); return; }
            if(inside(mx_, my_, w->x + 38, w->y + 4, 14, 16)){ toggle_max(i); return; }
            if(!w->max){ drag = i; dragx = mx_ - w->x; dragy = my_ - w->y; }
            return;
        }
        click_pending = 1; click_win = i; click_x = mx_; click_y = my_; click_dbl = dbl;
        return;
    }
}
void gui_mouse(int dx, int dy, int btn){
    if(in_render) return;
    cursor_hide();
    mx_ += dx; my_ += dy;
    if(mx_ < 0) mx_ = 0;
    if(my_ < 0) my_ = 0;
    if(mx_ > W - 1) mx_ = W - 1;
    if(my_ > H - 1) my_ = H - 1;
    int pressed = (btn & 1) && !(mb_ & 1), released = !(btn & 1) && (mb_ & 1);
    mb_ = btn;
    if(drag >= 0 && (btn & 1) && wins[drag].used && (dx || dy)){
        struct win *w = &wins[drag];
        int nx = mx_ - dragx, ny = my_ - dragy;
        if(nx < 40 - w->w) nx = 40 - w->w;
        if(nx > W - 40) nx = W - 40;
        if(ny < 0) ny = 0;
        if(ny > H - TASK - TB) ny = H - TASK - TB;
        w->x = nx; w->y = ny; dirty = 1;
    }
    if(released) drag = -1;
    if(pressed){ on_press(); gui_render(); return; }
    if(menu_open && (dx || dy)) dirty = 1;
    cursor_show();
}
void gui_key(int c){
    if(in_render || c < 0) return;
    dirty = 1;
    if(c == KEY_WIN){ menu_open = !menu_open; menu_sel = 0; gui_render(); return; }
    if(menu_open){
        if(c == 27) menu_open = 0;
        else if(c == KEY_UP) menu_sel = menu_next(menu_sel, -1);
        else if(c == KEY_DOWN) menu_sel = menu_next(menu_sel, 1);
        else if(c == '\n'){ menu_open = 0; menu_activate(menu_sel); }
        gui_render(); return;
    }
    if(c >= KEY_F1 && c <= KEY_F6){
        static const int fm[6] = { ACT_TERM, ACT_FILES, ACT_SET, ACT_MON, ACT_NEWEDIT, ACT_WEB };
        if(fm[c - KEY_F1] == ACT_FILES) request(ACT_FILES, RFS_HOME, 0); else request(fm[c - KEY_F1], c == KEY_F6 ? "" : NULL, 0);
        gui_render(); return;
    }
    if(focus < 0) return;
    if(wins[focus].type == A_TERM){ shell_key(c); return; }
    key_pending = c; gui_render();
}

/* ============================================================ init / scale */
static void layout(void){
    W = PW / SC; H = PH / SC;
    make_wall(); clip_reset();
    clamp_windows();
    if(mx_ > W - 1) mx_ = W - 1;
    if(my_ > H - 1) my_ = H - 1;
}
int gui_scale(void){ return SC; }
int gui_set_scale(int n){
    if(!front || n < 1 || n > 3 || PW / n < 320 || PH / n < 200) return -1;
    cursor_hide(); SC = n; layout(); dirty = 1; return 0;
}
int gui_init(const struct boot_info *bi){
    if(!bi || !bi->fb_base || !bi->fb_width || !bi->fb_height) return -1;
    fb_setup(bi);
    back = kmalloc((usize)PW*PH*4); wall = kmalloc((usize)PW*PH*4);
    if(!back || !wall) return -1;
    SC = PW >= 1000 ? 2 : 1;
    memset(wins, 0, sizeof wins); nz = 0; focus = -1;
    layout();
    mx_ = W / 2; my_ = H / 2;
    open_term(); open_mon(); win_raise(find_type(A_TERM));
    return 0;
}

/* ============================================================ boot console */
static int fcx, fcy, fcols, frows; static u32 fcol = 0xCDD6F4;
void fbcon_color(u32 rgb){ fcol = rgb; }
void fbcon_init(const struct boot_info *bi){
    if(!bi || !bi->fb_base) return;
    fb_setup(bi);
    u32 bg = BGR ? 0x11111Bu : swaprb(0x11111B);
    for(int y=0;y<PH;y++) for(int x=0;x<PW;x++) front[(usize)y*PITCH + x] = bg;
    fcols = PW/8; frows = PH/16; fcx = fcy = 0;
}
static void fglyph(int cx, int cy, char ch){
    if(ch<32||ch>126) return;
    const unsigned char *g = font8x16[ch-32];
    u32 c = BGR ? fcol : swaprb(fcol), bg = BGR ? 0x11111Bu : swaprb(0x11111B);
    for(int j=0;j<16;j++) for(int i=0;i<8;i++)
        front[(usize)(cy*16+j)*PITCH + cx*8 + i] = (g[j] & (0x80>>i)) ? c : bg;
}
void fbcon_putc(char c){
    if(!front || !fcols) return;
    if(c=='\r') return;
    if(c=='\n'){ fcx = 0; fcy++; }
    else { fglyph(fcx, fcy, c); if(++fcx >= fcols){ fcx = 0; fcy++; } }
    if(fcy >= frows){
        fcy = 0;
        u32 bg = BGR ? 0x11111Bu : swaprb(0x11111B);
        for(int y=0;y<PH;y++) for(int x=0;x<PW;x++) front[(usize)y*PITCH + x] = bg;
    }
}
