#include <fadal/kernel.h>
#include <fadal/netdev.h>
#include <fadal/pci.h>
/* Intel 82540EM/82545EM (QEMU "e1000"). MMIO, polled, 1 RX + 1 TX ring. */
#define NRX 256
#define NTX 8
#define R_CTRL 0x0000
#define R_IMC  0x00D8
#define R_RCTL 0x0100
#define R_TCTL 0x0400
#define R_TIPG 0x0410
#define R_RDBAL 0x2800
#define R_RDBAH 0x2804
#define R_RDLEN 0x2808
#define R_RDH  0x2810
#define R_RDT  0x2818
#define R_TDBAL 0x3800
#define R_TDBAH 0x3804
#define R_TDLEN 0x3808
#define R_TDH  0x3810
#define R_TDT  0x3818
#define R_MTA  0x5200
#define R_RAL  0x5400
#define R_RAH  0x5404
#define R_EERD 0x0014

struct rxd { u64 addr; u16 len, csum; u8 status, errors; u16 special; } __attribute__((packed));
struct txd { u64 addr; u16 len; u8 cso, cmd, status, css; u16 special; } __attribute__((packed));

static volatile u8 *mmio;
static struct rxd *rx; static struct txd *tx;
static u8 *rxbuf, *txbuf;
static u32 rx_cur, tx_cur;
static struct netdev nd;

static inline u32 rd(u32 r){ return *(volatile u32*)(mmio + r); }
static inline void wr(u32 r, u32 v){ *(volatile u32*)(mmio + r) = v; }

static int e_send(const void *f, u32 len){
    if(len > 1514) return -1;
    u32 t0 = time_ms();
    while(!(tx[tx_cur].status & 1) && tx[tx_cur].cmd){ if((u32)(time_ms()-t0) > 100) return -1; }
    memcpy(txbuf + tx_cur*2048, f, len);
    tx[tx_cur].addr = (u64)(usize)(txbuf + tx_cur*2048);
    tx[tx_cur].len = (u16)len; tx[tx_cur].cmd = 0x0B; tx[tx_cur].status = 0;   /* EOP|IFCS|RS */
    __asm__ volatile("" ::: "memory");
    tx_cur = (tx_cur + 1) % NTX;
    wr(R_TDT, tx_cur);
    return 0;
}
static int e_recv(void *buf, u32 max){
    struct rxd *d = &rx[rx_cur];
    if(!(d->status & 1)) return 0;
    u32 len = d->len; if(len > max) len = max;
    memcpy(buf, rxbuf + rx_cur*2048, len);
    d->status = 0;
    wr(R_RDT, rx_cur);
    rx_cur = (rx_cur + 1) % NRX;
    return (int)len;
}
struct netdev *e1000_probe(void){
    static const u16 ids[] = { 0x100E, 0x100F };
    u8 b,d,f;
    if(!pci_find(0x8086, ids, 2, &b,&d,&f)) return NULL;
    pci_enable(b,d,f);
    u32 bar0 = pci_read32(b,d,f,0x10);
    u64 base = bar0 & ~0xFu;
    if((bar0 & 6) == 4) base |= (u64)pci_read32(b,d,f,0x14) << 32;
    mmio = (volatile u8*)(usize)base;

    wr(R_IMC, 0xFFFFFFFFu);
    wr(R_CTRL, rd(R_CTRL) | (1u<<26));                      /* RST */
    delay_ms(10);
    wr(R_IMC, 0xFFFFFFFFu);
    wr(R_CTRL, rd(R_CTRL) | (1u<<6) | (1u<<5));            /* SLU | ASDE */
    for(int i=0;i<128;i++) wr(R_MTA + i*4, 0);

    u32 ral = rd(R_RAL), rah = rd(R_RAH);
    if(!(ral | (rah & 0xFFFF))){                            /* fall back to EEPROM */
        for(int w=0; w<3; w++){
            wr(R_EERD, 1u | ((u32)w << 8)); u32 v, g=0;
            while(!((v = rd(R_EERD)) & 0x10) && ++g < 100000) ;
            nd.mac[w*2] = (u8)(v >> 16); nd.mac[w*2+1] = (u8)(v >> 24);
        }
    } else {
        nd.mac[0]=(u8)ral; nd.mac[1]=(u8)(ral>>8); nd.mac[2]=(u8)(ral>>16); nd.mac[3]=(u8)(ral>>24);
        nd.mac[4]=(u8)rah; nd.mac[5]=(u8)(rah>>8);
    }
    rx = kmalloc_align(NRX * sizeof(struct rxd), 4096);
    tx = kmalloc_align(NTX * sizeof(struct txd), 4096);
    rxbuf = kmalloc_align(NRX * 2048, 4096);
    txbuf = kmalloc_align(NTX * 2048, 4096);
    if(!rx || !tx || !rxbuf || !txbuf) return NULL;
    memset(rx,0,NRX*sizeof(struct rxd)); memset(tx,0,NTX*sizeof(struct txd));
    for(int i=0;i<NRX;i++) rx[i].addr = (u64)(usize)(rxbuf + i*2048);
    wr(R_RDBAL, (u32)(usize)rx); wr(R_RDBAH, (u32)((u64)(usize)rx >> 32));
    wr(R_RDLEN, NRX * sizeof(struct rxd)); wr(R_RDH, 0); wr(R_RDT, NRX - 1);
    wr(R_RAL, (u32)nd.mac[0]|((u32)nd.mac[1]<<8)|((u32)nd.mac[2]<<16)|((u32)nd.mac[3]<<24));
    wr(R_RAH, (u32)nd.mac[4]|((u32)nd.mac[5]<<8)|(1u<<31));
    wr(R_RCTL, (1u<<1) | (1u<<15) | (1u<<26));             /* EN | BAM | SECRC, 2048B bufs */
    wr(R_TDBAL, (u32)(usize)tx); wr(R_TDBAH, (u32)((u64)(usize)tx >> 32));
    wr(R_TDLEN, NTX * sizeof(struct txd)); wr(R_TDH, 0); wr(R_TDT, 0);
    wr(R_TIPG, 0x0060200A);
    wr(R_TCTL, (1u<<1) | (1u<<3) | (0x0Fu<<4) | (0x40u<<12));
    rx_cur = 0; tx_cur = 0;
    kstrlcpy(nd.name, "e1000", sizeof nd.name);
    nd.send = e_send; nd.recv = e_recv;
    return &nd;
}
