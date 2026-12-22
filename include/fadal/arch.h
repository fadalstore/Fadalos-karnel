#ifndef FADAL_ARCH_H
#define FADAL_ARCH_H
#include <fadal/types.h>
struct trap_frame {
    u64 r15,r14,r13,r12,r11,r10,r9,r8,rdi,rsi,rbp,rbx,rdx,rcx,rax;
    u64 vector, err, rip, cs, rflags, rsp, ss;
};
void arch_init(void);
void gdt_init(void);
void idt_init(void);
void isr_handler(struct trap_frame *f);
#endif
