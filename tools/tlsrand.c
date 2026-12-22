/* Host-side random_bytes/rtc_now for the TLS interop test. */
#include <stdio.h>
#include <time.h>
#include <fadal/kernel.h>
#include <fadal/crypto.h>
void random_bytes(void *p, usize n){ FILE *f = fopen("/dev/urandom", "rb"); if(fread(p, 1, n, f) != n) {} fclose(f); }
void entropy_add(const void *p, usize n){ (void)p; (void)n; }
u64 rtc_now(void){
    time_t t = time(NULL); struct tm *g = gmtime(&t);
    return (u64)(g->tm_year + 1900) * 10000000000ull + (u64)(g->tm_mon + 1) * 100000000ull + (u64)g->tm_mday * 1000000ull + (u64)g->tm_hour * 10000 + (u64)g->tm_min * 100 + (u64)g->tm_sec;
}
