#ifndef FADAL_NETSTACK_H
#define FADAL_NETSTACK_H
#include <fadal/types.h>
#include <fadal/netdev.h>

struct netcfg { u32 ip, mask, gw, dns; u8 mac[6]; char nic[12]; };
extern struct netcfg net_cfg;
extern u32 net_rx_pkts, net_tx_pkts, net_rx_bytes, net_tx_bytes;
extern void (*net_idle)(void);          /* called inside waiting loops */

void net_init(struct netdev *nd);
int  net_present(void);
void net_poll(void);
u16  net_ephemeral_port(void);
u16  net_csum_fin(u32 sum);
u32  net_csum_add(u32 sum, const u8 *p, u32 len);
int  net_ping(u32 ip, u32 timeout_ms);                 /* rtt ms, -1 timeout, -2 no route */
int  ip_send(u8 proto, u32 dst, const u8 *payload, u32 len);
int  udp_send(u32 dst, u16 sport, u16 dport, const void *data, u32 len);
void udp_listen(u16 port, u8 *buf, u32 max);
int  udp_wait(u32 timeout_ms, u32 *src_ip, u32 *len);  /* 1 got, 0 timeout */
void udp_unlisten(void);
void tcp_input(u32 src_ip, const u8 *seg, u32 len);

int  dhcp_start(void);                                  /* 0 ok */
u32  dns_resolve(const char *name);                     /* 0 on failure */

/* TCP client */
int  tcp_open(void);
int  tcp_begin(int h, u32 ip, u16 port);
int  tcp_connect_poll(int h);                           /* 1 up, 0 pending, -1 refused */
int  tcp_connect(u32 ip, u16 port, u32 timeout_ms);     /* h, -1 timeout, -2 refused */
int  tcp_send(int h, const void *d, u32 len);
int  tcp_recv(int h, void *buf, u32 max, u32 timeout_ms); /* n, 0 EOF, -1 error, -2 timeout */
int  tcp_close(int h);
void tcp_abort(int h);

/* HTTP */
struct http_info { int status; u32 content_length; u32 received; int redirects; char err[240]; char secure[64]; char url[256]; };
typedef int (*http_sink)(void *ctx, const u8 *data, u32 len);   /* nonzero = abort */
int  http_get(const char *url, http_sink sink, void *ctx, struct http_info *info);
int  http_request(const char *method, const char *url, http_sink sink, void *ctx, struct http_info *info);

void tcp4_use_native(void);
#endif
