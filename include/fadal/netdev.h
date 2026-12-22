#ifndef FADAL_NETDEV_H
#define FADAL_NETDEV_H
#include <fadal/types.h>
struct netdev {
    char name[12];
    u8   mac[6];
    int  (*send)(const void *frame, u32 len);   /* 0 on success */
    int  (*recv)(void *buf, u32 maxlen);        /* frame length, 0 if none */
};
struct netdev *e1000_probe(void);
struct netdev *virtio_net_probe(void);
struct netdev *net_probe_all(void);
#endif
