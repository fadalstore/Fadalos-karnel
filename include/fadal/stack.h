#ifndef FADAL_STACK_H
#define FADAL_STACK_H
#include <fadal/types.h>
#define IP4(a,b,c,d) (((u32)(a)<<24)|((u32)(b)<<16)|((u32)(c)<<8)|(u32)(d))

struct netdev {
    u8 mac[6];
    int (*tx)(const u8 *frame, u16 len);
    int (*rx)(u8 *buf, u16 max);          /* frame length, 0 if none */
};
struct netcfg { u32 ip, mask, gw, dns; int up; };
extern struct netcfg netcfg;
extern struct netdev *netdev;

u32  now_ms(void);                         /* arch/x86_64/kernel/time.c */
void net_attach(struct netdev *d);
void net_poll(void);
int  ip4_parse(const char *s, u32 *out);

static inline u16 rd16(const u8 *p){ return (u16)(p[0] << 8 | p[1]); }
static inline u32 rd32(const u8 *p){ return (u32)p[0]<<24 | (u32)p[1]<<16 | (u32)p[2]<<8 | p[3]; }
static inline void wr16(u8 *p, u16 v){ p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static inline void wr32(u8 *p, u32 v){ p[0]=(u8)(v>>24); p[1]=(u8)(v>>16); p[2]=(u8)(v>>8); p[3]=(u8)v; }
u32  csum_add(u32 sum, const u8 *d, u16 n);
u16  csum_fin(u32 sum);

void arp_rx(const u8 *p, u16 n);
int  arp_resolve(u32 ip, u8 mac[6], u32 timeout_ms);
int  eth_send(const u8 dst[6], u16 type, const u8 *payload, u16 n);
void ip_rx(const u8 *p, u16 n);
int  ip_output(u8 proto, u32 dst, const u8 *payload, u16 n);
int  ip_output_bcast(u8 proto, const u8 *payload, u16 n);
void icmp_rx(u32 src, const u8 *p, u16 n);
int  ping(u32 ip, u32 timeout_ms);                   /* rtt ms or -1 */

typedef void (*udp_handler)(u32 src, u16 sport, const u8 *d, u16 n);
void udp_bind(u16 port, udp_handler h);
void udp_unbind(u16 port);
int  udp_send(u16 sport, u32 dst, u16 dport, const u8 *d, u16 n);
int  udp_send_bcast(u16 sport, u16 dport, const u8 *d, u16 n);
void udp_rx(u32 src, const u8 *p, u16 n);

int  dhcp_start(u32 timeout_ms);                     /* 0 ok */
int  dns_resolve(const char *name, u32 *ip, u32 timeout_ms);

void tcp_rx(u32 src, const u8 *p, u16 n);
int  tcp_connect(u32 ip, u16 port, u32 timeout_ms);  /* >=0 handle, -1 timeout, -2 refused */
int  tcp_write(int h, const u8 *d, u32 n, u32 timeout_ms);
int  tcp_read(int h, u8 *buf, u32 max, u32 timeout_ms); /* >0 data, 0 eof, -1 timeout, -2 reset */
void tcp_close(int h);

#define HTTP_E_URL   -10
#define HTTP_E_TLS   -11
#define HTTP_E_DNS   -12
#define HTTP_E_CONN  -13
#define HTTP_E_IO    -14
/* Plain HTTP/1.0 GET. out is NUL-terminated. Returns bytes received. */
int  http_get(const char *url, u8 *out, u32 max, int *status, u32 *body_off);
#endif
