/* Host stubs with a REAL clock (for tests against the real Linux TCP stack). */
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <fadal/kernel.h>
u32 time_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)(t.tv_sec * 1000u + t.tv_nsec / 1000000u); }
void delay_ms(u32 ms){ usleep(ms * 1000u); }
void *kmalloc(usize n){ return calloc(1, n); }
void *kmalloc_align(usize n, usize a){ (void)a; return calloc(1, n); }
void *kzalloc(usize n){ return calloc(1, n); }
usize heap_used(void){ return 0; }
usize heap_total(void){ return 256u << 20; }
void arch_reboot(void){}
void arch_poweroff(void){}
void (*printk_hook)(char c);
__attribute__((weak)) void gui_open_editor(const char *p){ (void)p; }
__attribute__((weak)) void gui_open_browser(const char *p){ (void)p; }
__attribute__((weak)) int persist_present(void){ return 0; }
__attribute__((weak)) unsigned persist_seq(void){ return 0; }
__attribute__((weak)) int persist_sync(void){ return -1; }
__attribute__((weak)) unsigned long long blk_sectors(void){ return 0; }
__attribute__((weak)) int gui_set_scale(int n){ (void)n; return -1; }
__attribute__((weak)) int gui_scale(void){ return 1; }
