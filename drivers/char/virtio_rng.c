#include <fadal/kernel.h>
#include <fadal/crypto.h>
#include <fadal/pci.h>
/* virtio-rng (legacy I/O interface): host entropy for TLS keys. */
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline void outw(u16 p, u16 v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void outl(u16 p, u32 v){ __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline u16 inw(u16 p){ u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
static u16 io, qsize, last_used; static int present;
static struct { u64 a; u32 l; u16 f, n; } *desc; static volatile u16 *avail; static volatile u8 *used; static u8 *buf;
int virtio_rng_init(void){
    static const u16 ids[] = { 0x1005 }; u8 b, d, f;
    if(!pci_find(0x1AF4, ids, 1, &b, &d, &f)) return 0;
    pci_enable(b, d, f);
    u32 bar0 = pci_read32(b, d, f, 0x10); if(!(bar0 & 1)) return 0;
    io = (u16)(bar0 & ~3u);
    outb(io + 18, 0); outb(io + 18, 1); outb(io + 18, 3); outl(io + 4, 0);
    outw(io + 14, 0); qsize = inw(io + 12); if(qsize < 2 || qsize > 256) return 0;
    u32 dsz = 16u * qsize, asz = 6u + 2u * qsize, usz = 6u + 8u * qsize, uoff = (dsz + asz + 4095) & ~4095u;
    u8 *m = kmalloc_align(uoff + usz, 4096); if(!m) return 0;
    memset(m, 0, uoff + usz); desc = (void*)m; avail = (volatile u16*)(m + dsz); used = m + uoff; last_used = 0;
    outl(io + 8, (u32)((usize)m >> 12)); outb(io + 18, 7);
    buf = kmalloc_align(64, 64); if(!buf) return 0;
    present = 1; return 1;
}
int virtio_rng_read(u8 *out, u32 n){
    if(!present || n > 64) return -1;
    desc[0].a = (u64)(usize)buf; desc[0].l = n; desc[0].f = 2; desc[0].n = 0;
    u16 ai = avail[1]; avail[2 + (ai % qsize)] = 0; __asm__ volatile("" ::: "memory"); avail[1] = (u16)(ai + 1);
    outw(io + 16, 0);
    u32 t0 = time_ms();
    while(*(volatile u16*)(used + 2) == last_used){ if((u32)(time_ms() - t0) > 1000) return -1; }
    last_used++;
    u32 got = *(volatile u32*)(used + 4 + 4); if(got > n) got = n;
    memcpy(out, buf, got); return (int)got;
}
