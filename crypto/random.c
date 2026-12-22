#include <fadal/kernel.h>
#include <fadal/crypto.h>
/* Entropy pool + SHA-256 based generator. Sources: virtio-rng (host), RDRAND (if the CPU has it), TSC jitter at input/network events. */
int virtio_rng_read(u8 *out, u32 n);
static u8 key[32]; static u64 ctr; static int init;
static inline u64 rdtsc(void){ u32 lo, hi; __asm__ volatile("rdtsc":"=a"(lo),"=d"(hi)); return ((u64)hi << 32) | lo; }
static int has_rdrand(void){ u32 a = 1, b, c = 0, d; __asm__ volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d)); return (c >> 30) & 1; }
static int rdrand64(u64 *v){ unsigned char ok; u64 x; __asm__ volatile("rdrand %0; setc %1":"=r"(x),"=qm"(ok)); *v = x; return ok; }
void entropy_add(const void *p, usize n){
    struct sha256 c; u8 out[32]; u64 t = rdtsc();
    sha256_init(&c); sha256_update(&c, key, 32); sha256_update(&c, p, n); sha256_update(&c, &t, 8); sha256_final(&c, out);
    memcpy(key, out, 32);
}
void random_bytes(void *p, usize n){
    u8 *o = p; u8 hw[32];
    if(!init){ init = 1; entropy_add("fadalos-rng", 11); }
    u64 t = rdtsc(); entropy_add(&t, 8);
    if(has_rdrand()){ u64 v; for(int i=0;i<4;i++) if(rdrand64(&v)) entropy_add(&v, 8); }
    if(virtio_rng_read(hw, 32) > 0) entropy_add(hw, 32);
    while(n){
        struct sha256 c; u8 blk[32]; u64 k = ctr++;
        sha256_init(&c); sha256_update(&c, key, 32); sha256_update(&c, "gen", 3); sha256_update(&c, &k, 8); sha256_final(&c, blk);
        usize m = n < 32 ? n : 32; memcpy(o, blk, m); o += m; n -= m;
    }
    struct sha256 c; sha256_init(&c); sha256_update(&c, key, 32); sha256_update(&c, "next", 4); sha256_update(&c, &ctr, 8); sha256_final(&c, key);
}
