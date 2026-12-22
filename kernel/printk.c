#include <fadal/kernel.h>
void (*printk_hook)(char c);
static void out(char c){
    if(c=='\n') serial_putc('\r');
    serial_putc(c);
    if(printk_hook) printk_hook(c);
}
void printk(const char *s){ for(; *s; s++) out(*s); }
void printk_hex(u64 v){
    static const char d[]="0123456789abcdef"; printk("0x");
    for(int i=60;i>=0;i-=4) out(d[(v>>i)&0xF]);
}
