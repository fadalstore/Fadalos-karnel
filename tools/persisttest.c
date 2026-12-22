/* Persistence: round trip, slot alternation, corruption fallback, power-loss during write. */
#include <stdio.h>
#include <stdlib.h>
#include <fadal/kernel.h>
#include <fadal/fs.h>
#include <fadal/blk.h>
extern u8 *hb_data; extern u64 hb_secs; extern int hb_fail_after;
static int bad;
#define CHECK(c) do{ if(!(c)){ printf("  FAIL line %d: %s\n", __LINE__, #c); bad++; } }while(0)
static void put(const char *p, const char *t){ struct rfile *f = rfs_create(p); rfs_append(f, t, (u32)strlen(t)); }
static int has(const char *p, const char *t){ struct rfile *f = rfs_find(p); return f && f->size == strlen(t) && !memcmp(f->data, t, f->size); }
int main(void){
    hb_secs = 4096; hb_data = calloc(hb_secs, 512);
    rfs_init();
    CHECK(persist_init() == 0);                                  /* blank disk */
    put("/home/fadal/Documents/a.txt", "hello persistent world");
    u8 *big = malloc(300000); for(int i=0;i<300000;i++) big[i] = (u8)(i * 13);
    struct rfile *bf = rfs_create("/home/fadal/Downloads/big.bin"); rfs_append(bf, big, 300000);
    CHECK(persist_sync() == 0);
    u32 s1 = persist_seq();
    /* reboot: wipe RAM, reload */
    rfs_wipe(); CHECK(rfs_find("/home/fadal/Documents/a.txt") == NULL);
    CHECK(persist_init() == 1);
    CHECK(has("/home/fadal/Documents/a.txt", "hello persistent world"));
    struct rfile *r = rfs_find("/home/fadal/Downloads/big.bin"); CHECK(r && r->size == 300000 && !memcmp(r->data, big, 300000));
    CHECK(rfs_find("/etc/os-release") != NULL && rfs_find("/home/fadal/Documents")->isdir);
    /* second save goes to the other slot and wins */
    put("/home/fadal/Documents/b.txt", "second");
    CHECK(persist_sync() == 0 && persist_seq() == s1 + 1);
    rfs_wipe(); CHECK(persist_init() == 1 && has("/home/fadal/Documents/b.txt", "second"));
    /* corrupt newest slot payload -> falls back to previous snapshot */
    u32 newest = persist_seq(); int slot = (int)(newest & 1);
    u64 slot_secs = (hb_secs - 16) / 2; u8 *payload = hb_data + (16 + (u64)slot * slot_secs) * 512;
    payload[100] ^= 0xFF;
    rfs_wipe(); CHECK(persist_init() == 1);
    CHECK(has("/home/fadal/Documents/a.txt", "hello persistent world") && rfs_find("/home/fadal/Documents/b.txt") == NULL);
    /* power loss while writing the payload: old snapshot must stay intact */
    put("/home/fadal/Documents/c.txt", "will be lost"); hb_fail_after = 2;
    CHECK(persist_sync() != 0); hb_fail_after = -1;
    rfs_wipe(); CHECK(persist_init() == 1 && has("/home/fadal/Documents/a.txt", "hello persistent world"));
    CHECK(rfs_find("/home/fadal/Documents/c.txt") == NULL);
    /* no disk */
    printf(bad ? "persist: %d FAILED\n" : "persist: all passed\n", bad); return bad != 0;
}
