#include <fadal/kernel.h>
#include <fadal/ui.h>
void panic(const char *msg){
    printk_hook = fbcon_putc;
    fbcon_color(0xF38BA8);
    printk("\nFadalOS PANIC: "); printk(msg); printk("\n");
    for(;;) __asm__ volatile("cli; hlt");
}
