#include <fadal/kernel.h>
#include <fadal/net.h>
#include <fadal/netstack.h>
/* tcp4_backend implemented on the native TCP stack. */
struct nh { int h; u32 ip; u16 port; };
static struct nh slots[4];
static int b_create(void **out){
    if(!net_present() || !net_cfg.ip) return TCP4_B_UNAVAIL;
    for(int i=0;i<4;i++) if(slots[i].h == 0){
        int h = tcp_open(); if(h < 0) return TCP4_B_ERR;
        slots[i].h = h + 1; *out = &slots[i]; return TCP4_B_OK;
    }
    return TCP4_B_ERR;
}
static int b_conf(void *x, u32 ip, u16 port){ struct nh *s=x; s->ip=ip; s->port=port; return TCP4_B_OK; }
static int b_start(void *x){ struct nh *s=x; return tcp_begin(s->h-1, s->ip, s->port) < 0 ? TCP4_B_ERR : TCP4_B_OK; }
static int b_poll(void *x, int *status){
    struct nh *s=x; int r = tcp_connect_poll(s->h-1);
    if(r > 0){ *status = TCP4_P_CONNECTED; return 1; }
    if(r < 0){ *status = TCP4_P_REFUSED; return 1; }
    return 0;
}
static void b_cancel(void *x){ (void)x; }
static void b_close(void *x){ struct nh *s=x; tcp_abort(s->h-1); }
static void b_destroy(void *x){ struct nh *s=x; s->h = 0; }
static const struct tcp4_backend native = { b_create,b_conf,b_start,b_poll,b_cancel,b_close,b_destroy,time_ms };
void tcp4_use_native(void){ tcp4_set_backend(&native); }
