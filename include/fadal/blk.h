#ifndef FADAL_BLK_H
#define FADAL_BLK_H
#include <fadal/types.h>
int  blk_init(void);                                   /* 1 if a data disk was found */
u64  blk_sectors(void);                                /* 512-byte sectors */
int  blk_read(u64 sector, u32 count, void *buf);       /* 0 ok */
int  blk_write(u64 sector, u32 count, const void *buf);
/* persistence of the RAM filesystem (A/B snapshot slots, CRC32) */
int  persist_init(void);                               /* loads snapshot if valid; 1 loaded, 0 blank/none, -1 no disk */
void persist_tick(void);                               /* call from main loop: flushes when dirty for 2s */
int  persist_sync(void);                               /* 0 ok */
int  persist_present(void);
u32  persist_seq(void);
u32  crc32_update(u32 crc, const void *p, usize n);
#endif
