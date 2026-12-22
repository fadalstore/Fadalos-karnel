#include <fadal/arch.h>
struct gdt_ptr { u16 limit; u64 base; } __attribute__((packed));
static u64 gdt[3] = {
    0x0000000000000000ULL,  /* null */
    0x00AF9A000000FFFFULL,  /* 0x08 kernel code, 64-bit */
    0x00CF92000000FFFFULL,  /* 0x10 kernel data */
};
void gdt_init(void){
    struct gdt_ptr p = { sizeof gdt - 1, (u64)gdt };
    __asm__ volatile(
        "lgdt %0\n"
        "pushq $0x08\n"
        "lea 1f(%%rip), %%rax\n"
        "pushq %%rax\n"
        "lretq\n"
        "1:\n"
        "mov $0x10, %%ax\n"
        "mov %%ax, %%ds\n mov %%ax, %%es\n mov %%ax, %%ss\n"
        "xor %%eax, %%eax\n mov %%ax, %%fs\n mov %%ax, %%gs\n"
        :: "m"(p) : "rax", "memory");
}
