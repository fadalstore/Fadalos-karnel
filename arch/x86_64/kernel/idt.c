#include <fadal/arch.h>
#include <fadal/kernel.h>
struct idt_entry {
    u16 off_lo, sel; u8 ist, attr; u16 off_mid; u32 off_hi, zero;
} __attribute__((packed));
struct idt_ptr { u16 limit; u64 base; } __attribute__((packed));
extern const u64 isr_stub_table[32];
static struct idt_entry idt[256];

static void set_gate(int n, u64 h){
    idt[n].off_lo = h & 0xFFFF;  idt[n].sel = 0x08;
    idt[n].ist = 0;              idt[n].attr = 0x8E; /* present, int gate */
    idt[n].off_mid = (h >> 16) & 0xFFFF;
    idt[n].off_hi = (u32)(h >> 32); idt[n].zero = 0;
}
void idt_init(void){
    for(int i = 0; i < 32; i++) set_gate(i, isr_stub_table[i]);
    struct idt_ptr p = { sizeof idt - 1, (u64)idt };
    __asm__ volatile("lidt %0" :: "m"(p));
}
void isr_handler(struct trap_frame *f){
    printk("EXCEPTION vec=");  printk_hex(f->vector);
    printk(" err=");           printk_hex(f->err);
    printk(" rip=");           printk_hex(f->rip);
    printk("\n");
    if(f->vector == 3) return;           /* breakpoint: resume */
    panic("unhandled CPU exception");
}
