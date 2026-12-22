#include <fadal/net.h>

#define TCP4_MAX_TIMEOUT_MS 60000u
static const struct tcp4_backend *be;   /* NULL => fail-closed */

void tcp4_set_backend(const struct tcp4_backend *b){ be = b; }

enum tcp4_result tcp4_connect(u32 ip, u16 port, u32 timeout_ms){
    void *h = NULL;
    enum tcp4_result r;
    int rc, done, status = TCP4_P_FAILED;
    u32 start;

    if(!be) return TCP4_UNAVAILABLE;
    if(timeout_ms == 0 || timeout_ms > TCP4_MAX_TIMEOUT_MS) return TCP4_ERROR;

    rc = be->create(&h);
    if(rc == TCP4_B_UNAVAIL) return TCP4_UNAVAILABLE;
    if(rc != TCP4_B_OK || !h) return TCP4_ERROR;

    if(be->configure(h, ip, port) != TCP4_B_OK){ r = TCP4_ERROR; goto out; }
    if(be->connect_start(h) != TCP4_B_OK){ r = TCP4_ERROR; goto out; }

    start = be->now_ms();
    for(;;){
        done = be->poll(h, &status);
        if(done < 0){ r = TCP4_ERROR; goto out; }
        if(done){
            r = status == TCP4_P_CONNECTED ? TCP4_OPEN :
                status == TCP4_P_REFUSED   ? TCP4_CLOSED : TCP4_ERROR;
            goto out;
        }
        if((u32)(be->now_ms() - start) >= timeout_ms){   /* wrap-safe */
            be->cancel(h);
            r = TCP4_TIMEOUT;
            goto out;
        }
    }
out:
    be->close(h);
    be->destroy(h);
    return r;
}
