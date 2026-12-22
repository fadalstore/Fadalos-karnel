/* RAM-backed block device for host persistence tests. */
#include <stdlib.h>
#include <fadal/kernel.h>
#include <fadal/blk.h>
u8 *hb_data; u64 hb_secs; int hb_present = 1, hb_fail_after = -1;
int blk_init(void){ return hb_present && hb_data; }
u64 blk_sectors(void){ return hb_secs; }
int blk_read(u64 s, u32 c, void *b){ if(s + c > hb_secs) return -1; memcpy(b, hb_data + s*512, (usize)c*512); return 0; }
int blk_write(u64 s, u32 c, const void *b){
    if(s + c > hb_secs) return -1;
    if(hb_fail_after == 0) return -1;
    if(hb_fail_after > 0) hb_fail_after--;
    memcpy(hb_data + s*512, b, (usize)c*512); return 0;
}
