#include <fadal/kernel.h>
#include <fadal/blk.h>
#include <fadal/pci.h>
/* virtio-blk, legacy (transitional) I/O-port interface, polled. */
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline void outw(u16 p, u16 v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void outl(u16 p, u32 v){ __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline u16 inw(u16 p){ u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline u32 inl(u16 p){ u32 v; __asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p)); return v; }

static u16 io, qsize, last_used; static int present;
static struct { u64 a; u32 l; u16 f, n; } *desc;
static volatile u16 *avail; static volatile u8 *used;
static u64 total_sectors;
static u8 *req;                       /* 16-byte header + 1 status byte, DMA-able */

int blk_init(void){
    static const u16 ids[] = { 0x1001 };
    u8 b, d, f;
    if(!pci_find(0x1AF4, ids, 1, &b, &d, &f)) return 0;
    pci_enable(b, d, f);
    u32 bar0 = pci_read32(b, d, f, 0x10);
    if(!(bar0 & 1)) return 0;
    io = (u16)(bar0 & ~3u);
    outb(io + 18, 0); outb(io + 18, 1); outb(io + 18, 3);
    outl(io + 4, 0);
    outw(io + 14, 0);
    qsize = inw(io + 12);
    if(qsize < 4 || qsize > 256) return 0;
    u32 dsz = 16u * qsize, asz = 6u + 2u * qsize, usz = 6u + 8u * qsize, uoff = (dsz + asz + 4095) & ~4095u;
    u8 *m = kmalloc_align(uoff + usz, 4096); if(!m) return 0;
    memset(m, 0, uoff + usz);
    desc = (void*)m; avail = (volatile u16*)(m + dsz); used = m + uoff; last_used = 0;
    outl(io + 8, (u32)((usize)m >> 12));
    outb(io + 18, 7);
    req = kmalloc_align(64, 64); if(!req) return 0;
    total_sectors = (u64)inl(io + 20) | ((u64)inl(io + 24) << 32);
    present = total_sectors > 0;
    return present;
}
u64 blk_sectors(void){ return present ? total_sectors : 0; }

static int xfer(int write, u64 sector, u32 count, void *buf){
    memset(req, 0, 16);
    *(u32*)req = write ? 1 : 0; *(u64*)(req + 8) = sector; req[16] = 0xFF;
    desc[0].a = (u64)(usize)req;        desc[0].l = 16;            desc[0].f = 1; desc[0].n = 1;
    desc[1].a = (u64)(usize)buf;        desc[1].l = count * 512;   desc[1].f = (u16)(1 | (write ? 0 : 2)); desc[1].n = 2;
    desc[2].a = (u64)(usize)(req + 16); desc[2].l = 1;             desc[2].f = 2; desc[2].n = 0;
    u16 ai = avail[1];
    avail[2 + (ai % qsize)] = 0;
    __asm__ volatile("" ::: "memory");
    avail[1] = (u16)(ai + 1);
    outw(io + 16, 0);
    u32 t0 = time_ms();
    while(*(volatile u16*)(used + 2) == last_used){ if((u32)(time_ms() - t0) > 3000) return -1; }
    last_used++;
    return req[16] == 0 ? 0 : -1;
}
int blk_read(u64 sector, u32 count, void *buf){
    if(!present || sector + count > total_sectors) return -1;
    u8 *p = buf;
    while(count){ u32 n = count > 128 ? 128 : count; if(xfer(0, sector, n, p)) return -1; sector += n; count -= n; p += n * 512; }
    return 0;
}
int blk_write(u64 sector, u32 count, const void *buf){
    if(!present || sector + count > total_sectors) return -1;
    const u8 *p = buf;
    while(count){ u32 n = count > 128 ? 128 : count; if(xfer(1, sector, n, (void*)p)) return -1; sector += n; count -= n; p += n * 512; }
    return 0;
}
