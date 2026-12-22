#include <fadal/kernel.h>
/* Bump allocator over the region handed over by the loader. No free(). */
static u8 fallback[1<<20] __attribute__((aligned(4096)));
static u8 *base = fallback; static usize total = sizeof fallback, off;
void heap_init(void *b, usize size){ base=b; total=size; off=0; }
void *kmalloc_align(usize n, usize align){
    usize a = ((usize)base + off + align - 1) & ~(align - 1);
    usize end = a - (usize)base + n;
    if(end > total) return NULL;
    off = end; return (void*)a;
}
void *kmalloc(usize n){ return kmalloc_align(n, 16); }
void *kzalloc(usize n){ void *p = kmalloc(n); if(p) memset(p,0,n); return p; }
usize heap_used(void){ return off; }
usize heap_total(void){ return total; }
