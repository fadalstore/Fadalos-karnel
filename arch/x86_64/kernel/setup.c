#include <fadal/arch.h>
void arch_init(void){ gdt_init(); idt_init(); }
