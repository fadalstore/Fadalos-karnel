#ifndef FADAL_KERNEL_H
#define FADAL_KERNEL_H
#include <fadal/types.h>
#include <stdarg.h>
#ifdef HOST_TEST
#include <string.h>
#else
void *memset(void *d, int c, usize n);
void *memcpy(void *d, const void *s, usize n);
void *memmove(void *d, const void *s, usize n);
int   memcmp(const void *a, const void *b, usize n);
usize strlen(const char *s);
int   strcmp(const char *a, const char *b);
int   strncmp(const char *a, const char *b, usize n);
char *strchr(const char *s, int c);
char *strstr(const char *h, const char *n);
#endif
usize kstrlcpy(char *d, const char *s, usize n);
int   kvsnprintf(char *buf, usize size, const char *fmt, va_list ap);
int   ksnprintf(char *buf, usize size, const char *fmt, ...) __attribute__((format(printf,3,4)));

extern void (*printk_hook)(char c);   /* optional on-screen mirror */
void printk(const char *s);
void printk_hex(u64 v);
void panic(const char *msg) __attribute__((noreturn));

void serial_init(void);
void serial_putc(char c);
int  serial_poll(void);

void  heap_init(void *base, usize size);
void *kmalloc(usize n);
void *kmalloc_align(usize n, usize align);
void *kzalloc(usize n);
usize heap_used(void);
usize heap_total(void);

void timer_init(void);
u32  time_ms(void);
void delay_ms(u32 ms);
void arch_reboot(void);
void arch_poweroff(void);
#endif
