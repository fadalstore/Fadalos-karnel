#include <fadal/kernel.h>
/* Time base: TSC, calibrated once against PIT channel 2 (no IRQs needed). */
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline u64 rdtsc(void){ u32 lo,hi; __asm__ volatile("rdtsc":"=a"(lo),"=d"(hi)); return ((u64)hi<<32)|lo; }
static u64 tsc_per_ms = 2000000, tsc0;
void timer_init(void){
    outb(0x61, (u8)((inb(0x61) & 0xFC) | 0x01));      /* gate on, speaker off */
    outb(0x43, 0xB0);                                  /* ch2, lobyte/hibyte, mode 0 */
    outb(0x42, 0x0B); outb(0x42, 0xE9);                /* 0xE90B = 59659 ticks = 50 ms */
    u64 a = rdtsc();
    u32 guard = 0;
    while(!(inb(0x61) & 0x20) && ++guard < 50000000u) ;
    u64 b = rdtsc();
    if(guard < 50000000u && b > a) tsc_per_ms = (b - a) / 50;
    if(tsc_per_ms < 1000) tsc_per_ms = 1000;
    tsc0 = rdtsc();
}
u32 time_ms(void){ return (u32)((rdtsc() - tsc0) / tsc_per_ms); }
void delay_ms(u32 ms){ u32 s = time_ms(); while((u32)(time_ms() - s) < ms) __asm__ volatile("pause"); }
void arch_reboot(void){
    outb(0x64, 0xFE);
    for(;;) __asm__ volatile("cli; hlt");
}
void arch_poweroff(void){
    __asm__ volatile("outw %0,%1"::"a"((u16)0x2000),"Nd"((u16)0x604));   /* QEMU q35 ACPI */
    __asm__ volatile("outw %0,%1"::"a"((u16)0x2000),"Nd"((u16)0xB004));  /* older QEMU/Bochs */
    for(;;) __asm__ volatile("cli; hlt");
}
