#include <fadal/kernel.h>
#include <fadal/netdev.h>
struct netdev *net_probe_all(void){
    struct netdev *n = e1000_probe();
    if(!n) n = virtio_net_probe();
    return n;
}
