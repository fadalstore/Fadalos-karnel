#ifndef FADAL_NET_H
#define FADAL_NET_H
#include <fadal/types.h>

enum tcp4_result {
    TCP4_OPEN, TCP4_CLOSED, TCP4_TIMEOUT, TCP4_UNAVAILABLE, TCP4_ERROR
};

/* Backend status codes */
#define TCP4_B_OK          0
#define TCP4_B_ERR        -1
#define TCP4_B_UNAVAIL    -2

/* poll() completion status */
#define TCP4_P_CONNECTED   0
#define TCP4_P_REFUSED     1
#define TCP4_P_FAILED      2

/* The firmware/driver side. A UEFI TCP4 backend implements these. */
struct tcp4_backend {
    int  (*create)(void **h);                       /* child creation   */
    int  (*configure)(void *h, u32 ip, u16 port);
    int  (*connect_start)(void *h);                 /* non-blocking     */
    int  (*poll)(void *h, int *status);             /* 1=done, 0=pending */
    void (*cancel)(void *h);
    void (*close)(void *h);
    void (*destroy)(void *h);                       /* free child       */
    u32  (*now_ms)(void);
};

void tcp4_set_backend(const struct tcp4_backend *b);

/* Bounded connect. timeout_ms must be 1..60000. Never blocks past it.
 * Every path closes and destroys the child. No backend => UNAVAILABLE. */
enum tcp4_result tcp4_connect(u32 ip, u16 port, u32 timeout_ms);
#endif
