#include <fadal/kernel.h>
#include <fadal/netdev.h>
#include <fadal/pci.h>
/* virtio-net, legacy (transitional) I/O-port interface, polled. */
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline void outw(u16 p, u16 v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void outl(u16 p, u32 v){ __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline u8  inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline u16 inw(u16 p){ u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline u32 inl(u16 p){ u32 v; __asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p)); return v; }

#define HDR 10
struct vq { u16 size; struct { u64 a; u32 l; u16 f, n; } *desc; volatile u16 *avail; volatile u8 *used; u16 last_used; };
static u16 io;
static struct vq rxq, txq;
static u8 *rxb, *txb;
static struct netdev nd;

static int vq_init(struct vq *q, u16 idx){
    outw(io+14, idx);
    q->size = inw(io+12);
    if(!q->size || q->size > 256) return -1;
    u32 dsz = 16u*q->size, asz = 6u + 2u*q->size, usz = 6u + 8u*q->size;
    u32 used_off = (dsz + asz + 4095) & ~4095u;
    u8 *m = kmalloc_align(used_off + usz, 4096); if(!m) return -1;
    memset(m, 0, used_off + usz);
    q->desc = (void*)m; q->avail = (volatile u16*)(m + dsz); q->used = m + used_off; q->last_used = 0;
    outl(io+8, (u32)((usize)m >> 12));
    return 0;
}
static int v_send(const void *f, u32 len){
    if(len > 1514) return -1;
    memset(txb, 0, HDR); memcpy(txb + HDR, f, len);
    txq.desc[0].a = (u64)(usize)txb; txq.desc[0].l = len + HDR; txq.desc[0].f = 0; txq.desc[0].n = 0;
    u16 ai = txq.avail[1];
    txq.avail[2 + (ai % txq.size)] = 0;
    __asm__ volatile("" ::: "memory");
    txq.avail[1] = (u16)(ai + 1);
    outw(io+16, 1);
    u32 t0 = time_ms();
    while(*(volatile u16*)(txq.used + 2) == txq.last_used){ if((u32)(time_ms()-t0) > 100) return -1; }
    txq.last_used++;
    return 0;
}
static void rx_post(u16 id){
    rxq.desc[id].a = (u64)(usize)(rxb + (usize)id*2048); rxq.desc[id].l = 2048; rxq.desc[id].f = 2; rxq.desc[id].n = 0;
    u16 ai = rxq.avail[1];
    rxq.avail[2 + (ai % rxq.size)] = id;
    __asm__ volatile("" ::: "memory");
    rxq.avail[1] = (u16)(ai + 1);
}
static int v_recv(void *buf, u32 max){
    if(*(volatile u16*)(rxq.used + 2) == rxq.last_used) return 0;
    u32 *e = (u32*)(rxq.used + 4 + 8u*(rxq.last_used % rxq.size));
    u16 id = (u16)e[0]; u32 len = e[1];
    rxq.last_used++;
    int out = 0;
    if(len > HDR){ u32 n = len - HDR; if(n > max) n = max; memcpy(buf, rxb + (usize)id*2048 + HDR, n); out = (int)n; }
    rx_post(id);
    outw(io+16, 0);
    return out;
}
struct netdev *virtio_net_probe(void){
    static const u16 ids[] = { 0x1000 };
    u8 b,d,f;
    if(!pci_find(0x1AF4, ids, 1, &b,&d,&f)) return NULL;
    pci_enable(b,d,f);
    u32 bar0 = pci_read32(b,d,f,0x10);
    if(!(bar0 & 1)) return NULL;                       /* needs I/O BAR */
    io = (u16)(bar0 & ~3u);
    outb(io+18, 0); outb(io+18, 1); outb(io+18, 3);    /* RESET, ACK, DRIVER */
    outl(io+4, 0);                                     /* no optional features */
    if(vq_init(&rxq,0) < 0 || vq_init(&txq,1) < 0) return NULL;
    rxb = kmalloc_align((usize)rxq.size * 2048, 4096); txb = kmalloc_align(2048, 4096);
    if(!rxb || !txb) return NULL;
    for(u16 i=0;i<rxq.size;i++) rx_post(i);
    outb(io+18, 7);                                    /* DRIVER_OK */
    outw(io+16, 0);
    for(int i=0;i<6;i++) nd.mac[i] = inb((u16)(io+20+i));
    kstrlcpy(nd.name, "virtio", sizeof nd.name);
    nd.send = v_send; nd.recv = v_recv;
    return &nd;
}
