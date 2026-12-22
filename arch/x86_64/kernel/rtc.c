#include <fadal/kernel.h>
#include <fadal/crypto.h>
/* CMOS real-time clock (UTC when the VM is configured that way). Returns YYYYMMDDHHMMSS, 0 on failure. */
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static u8 cmos(u8 r){ outb(0x70, r); return inb(0x71); }
static u8 bcd(u8 v){ return (u8)((v & 15) + (v >> 4) * 10); }
u64 rtc_now(void){
    u8 r[6], last[6]; int tries = 0;
    for(;;){
        for(u32 g=0; g<100000 && (cmos(0x0A) & 0x80); g++) ;
        r[0] = cmos(0); r[1] = cmos(2); r[2] = cmos(4); r[3] = cmos(7); r[4] = cmos(8); r[5] = cmos(9);
        if(tries && !memcmp(r, last, 6)) break;
        memcpy(last, r, 6); if(++tries > 5) return 0;
    }
    u8 b = cmos(0x0B);
    if(!(b & 4)){ int pm = r[2] & 0x80; for(int i=0;i<6;i++) r[i] = (i == 2) ? bcd(r[i] & 0x7F) : bcd(r[i]); if(!(b & 2) && pm) r[2] = (u8)((r[2] % 12) + 12); }
    else if(!(b & 2) && (r[2] & 0x80)) r[2] = (u8)(((r[2] & 0x7F) % 12) + 12);
    u64 year = 2000 + r[5];
    if(r[4] < 1 || r[4] > 12 || r[3] < 1 || r[3] > 31 || r[2] > 23 || r[1] > 59 || r[0] > 59) return 0;
    return year * 10000000000ull + (u64)r[4] * 100000000ull + (u64)r[3] * 1000000ull + (u64)r[2] * 10000 + (u64)r[1] * 100 + r[0];
}
