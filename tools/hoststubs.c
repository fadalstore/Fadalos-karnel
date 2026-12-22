/* Host-side replacements for kernel services (virtual clock, malloc heap). */
#include <stdlib.h>
#include <fadal/kernel.h>
static u32 vt;
u32 time_ms(void){ return vt++; }
void delay_ms(u32 ms){ vt += ms; }
void *kmalloc(usize n){ return calloc(1, n); }
void *kmalloc_align(usize n, usize a){ (void)a; return calloc(1, n); }
void *kzalloc(usize n){ return calloc(1, n); }
usize heap_used(void){ return 3u << 20; }
usize heap_total(void){ return 256u << 20; }
void arch_reboot(void){}
void serial_init(void){}
void serial_putc(char c){ (void)c; }
int serial_poll(void){ return -1; }
void (*printk_hook)(char c);
__attribute__((weak)) int gui_set_scale(int n){ (void)n; return -1; }
__attribute__((weak)) int gui_scale(void){ return 1; }
void arch_poweroff(void){}
__attribute__((weak)) void gui_open_editor(const char *p){ (void)p; }
__attribute__((weak)) int persist_present(void){ return 0; }
__attribute__((weak)) unsigned persist_seq(void){ return 0; }
__attribute__((weak)) int persist_sync(void){ return -1; }
__attribute__((weak)) unsigned long long blk_sectors(void){ return 0; }
__attribute__((weak)) void gui_open_browser(const char *u){ (void)u; }
