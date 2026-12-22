#include <fadal/kernel.h>
#define COM1 0x3F8
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
void serial_init(void){
    outb(COM1+1,0); outb(COM1+3,0x80); outb(COM1,3); outb(COM1+1,0);
    outb(COM1+3,3); outb(COM1+2,0xC7); outb(COM1+4,0x0B);
}
void serial_putc(char c){ while(!(inb(COM1+5)&0x20)); outb(COM1,(u8)c); }
int serial_poll(void){ if(!(inb(COM1+5)&1)) return -1; return (int)inb(COM1); }
