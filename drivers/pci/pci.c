#include <fadal/kernel.h>
#include <fadal/pci.h>
static inline void outl(u16 p, u32 v){ __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline u32 inl(u16 p){ u32 v; __asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p)); return v; }
static u32 addr(u8 b,u8 d,u8 f,u8 o){ return 0x80000000u | ((u32)b<<16) | ((u32)d<<11) | ((u32)f<<8) | (o & 0xFC); }
u32 pci_read32(u8 b,u8 d,u8 f,u8 o){ outl(0xCF8, addr(b,d,f,o)); return inl(0xCFC); }
void pci_write32(u8 b,u8 d,u8 f,u8 o,u32 v){ outl(0xCF8, addr(b,d,f,o)); outl(0xCFC, v); }
int pci_find(u16 vendor, const u16 *ids, int n, u8 *bus, u8 *dev, u8 *fn){
    for(int b=0;b<256;b++) for(int d=0;d<32;d++) for(int f=0;f<8;f++){
        u32 id = pci_read32((u8)b,(u8)d,(u8)f,0);
        if((id & 0xFFFF) == 0xFFFF){ if(f==0) break; continue; }
        if((id & 0xFFFF) != vendor) continue;
        for(int i=0;i<n;i++) if((id >> 16) == ids[i]){ *bus=(u8)b; *dev=(u8)d; *fn=(u8)f; return 1; }
    }
    return 0;
}
void pci_enable(u8 b,u8 d,u8 f){
    u32 c = pci_read32(b,d,f,4); pci_write32(b,d,f,4, (c & 0xFFFF) | 7);
}
