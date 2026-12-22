#include <stdio.h>
#include <stdlib.h>
#include <fadal/net.h>

static int created, destroyed, closed, cancelled;
static u32 clock_ms;
static int mode;  /* 0 ok,1 refused,2 never,3 cfg fail,4 create unavail,5 poll err */
static int polls_until_done;

static int  b_create(void **h){ if(mode==4) return TCP4_B_UNAVAIL; *h = malloc(1); created++; return 0; }
static int  b_conf(void *h, u32 i, u16 p){ (void)h;(void)i;(void)p; return mode==3 ? TCP4_B_ERR : 0; }
static int  b_start(void *h){ (void)h; return 0; }
static int  b_poll(void *h, int *s){
    (void)h; clock_ms += 10;
    if(mode==5) return -1;
    if(mode==2) return 0;
    if(--polls_until_done > 0) return 0;
    *s = mode==1 ? TCP4_P_REFUSED : TCP4_P_CONNECTED; return 1; }
static void b_cancel(void *h){ (void)h; cancelled++; }
static void b_close(void *h){ (void)h; closed++; }
static void b_destroy(void *h){ free(h); destroyed++; }
static u32  b_now(void){ return clock_ms; }

static const struct tcp4_backend B = { b_create,b_conf,b_start,b_poll,b_cancel,b_close,b_destroy,b_now };
static int fails;
#define CHECK(c) do{ if(!(c)){ printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } }while(0)

static enum tcp4_result run(int m, u32 to){
    created=destroyed=closed=cancelled=0; clock_ms=0xFFFFFF00u; mode=m; polls_until_done=3;
    return tcp4_connect(1,80,to);
}
int main(void){
    CHECK(tcp4_connect(1,80,100) == TCP4_UNAVAILABLE);   /* no backend */
    tcp4_set_backend(&B);
    CHECK(run(0,500) == TCP4_OPEN);        CHECK(created==destroyed && closed==1 && !cancelled);
    CHECK(run(1,500) == TCP4_CLOSED);      CHECK(created==destroyed && closed==1);
    CHECK(run(2,200) == TCP4_TIMEOUT);     CHECK(cancelled==1 && closed==1 && created==destroyed);
    CHECK(run(3,500) == TCP4_ERROR);       CHECK(created==destroyed && closed==1);
    CHECK(run(4,500) == TCP4_UNAVAILABLE); CHECK(created==0 && destroyed==0);
    CHECK(run(5,500) == TCP4_ERROR);       CHECK(created==destroyed && closed==1);
    CHECK(run(0,0) == TCP4_ERROR);         CHECK(created==0);
    CHECK(run(0,60001) == TCP4_ERROR);     CHECK(created==0);
    printf(fails ? "tcp4 tests: %d FAILED\n" : "tcp4 tests: all passed\n", fails);
    return fails != 0;
}
