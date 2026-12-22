#include <fadal/kernel.h>
#include <fadal/ui.h>
/* i8042: PS/2 keyboard (scancode set 1) + PS/2 mouse, polled (no IRQs). */
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static const char map[128]  = "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
static const char smap[128] = "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
static int shift, ctrl, caps, ext;
static int kq[32], kqh, kqt;
static struct { int dx, dy, btn; } mq[32];
static int mqh, mqt;
static u8 mp[3]; static int mi;

static void kpush(int c){ if(kqt - kqh < 32) kq[kqt++ & 31] = c; }
static void kbd_feed(u8 sc){
    if(sc == 0xE0){ ext = 1; return; }
    int rel = sc & 0x80; sc &= 0x7F;
    if(sc==0x2A || sc==0x36){ shift = !rel; ext = 0; return; }
    if(sc==0x1D){ ctrl = !rel; ext = 0; return; }
    if(rel){ ext = 0; return; }
    if(sc==0x3A){ caps = !caps; return; }
    if(ext){
        ext = 0;
        switch(sc){
        case 0x48: kpush(KEY_UP); break;   case 0x50: kpush(KEY_DOWN); break;
        case 0x4B: kpush(KEY_LEFT); break; case 0x4D: kpush(KEY_RIGHT); break;
        case 0x5B: case 0x5C: kpush(KEY_WIN); break;
        case 0x47: kpush(KEY_HOME); break; case 0x4F: kpush(KEY_END); break;
        case 0x53: kpush(KEY_DEL); break;  case 0x49: kpush(KEY_PGUP); break; case 0x51: kpush(KEY_PGDN); break;
        }
        return;
    }
    if(sc >= 0x3B && sc <= 0x40){ kpush(KEY_F1 + (sc - 0x3B)); return; }
    char c = shift ? smap[sc] : map[sc];
    if(c>='a' && c<='z' && caps) c -= 32;
    else if(c>='A' && c<='Z' && caps && shift) c += 32;
    if(ctrl && c>='a' && c<='z'){ kpush(c - 'a' + 1); return; }
    if(c) kpush((u8)c);
}
static void mouse_feed(u8 b){
    if(mi == 0 && !(b & 8)) return;                 /* resync */
    mp[mi++] = b; if(mi < 3) return; mi = 0;
    if(mp[0] & 0xC0) return;                        /* overflow */
    int dx = mp[1] - ((mp[0] << 4) & 0x100);
    int dy = mp[2] - ((mp[0] << 3) & 0x100);
    if(mqt - mqh < 32){ mq[mqt & 31].dx = dx; mq[mqt & 31].dy = -dy; mq[mqt & 31].btn = mp[0] & 7; mqt++; }
}
static void pump(void){
    for(int g = 0; g < 24; g++){
        u8 st = inb(0x64);
        if(!(st & 1)) return;
        u8 d = inb(0x60);
        if(st & 0x20) mouse_feed(d); else kbd_feed(d);
    }
}
int kbd_poll(void){ pump(); if(kqh == kqt) return -1; return kq[kqh++ & 31]; }
int mouse_poll(int *dx, int *dy, int *btn){
    pump(); if(mqh == mqt) return 0;
    *dx = mq[mqh & 31].dx; *dy = mq[mqh & 31].dy; *btn = mq[mqh & 31].btn; mqh++; return 1;
}
static void wait_in(void){ for(int i=0;i<100000 && (inb(0x64) & 2);i++) ; }
static int wait_out(void){ for(int i=0;i<100000;i++) if(inb(0x64) & 1) return 1; return 0; }
static void c64(u8 c){ wait_in(); outb(0x64, c); }
static void d60(u8 d){ wait_in(); outb(0x60, d); }
static int mcmd(u8 c){ c64(0xD4); d60(c); if(!wait_out()) return -1; return inb(0x60) == 0xFA ? 0 : -1; }
void ps2_init(void){
    while(inb(0x64) & 1) inb(0x60);
    c64(0xA8);                                       /* enable aux (mouse) port */
    c64(0x20); if(wait_out()){ u8 cfg = inb(0x60); cfg |= 0x02; cfg &= (u8)~0x20; c64(0x60); d60(cfg); }
    mcmd(0xF6); mcmd(0xF4);                          /* defaults, enable streaming */
    while(inb(0x64) & 1) inb(0x60);
}
