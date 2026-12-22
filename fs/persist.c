#include <fadal/kernel.h>
#include <fadal/blk.h>
#include <fadal/fs.h>
/* Snapshot persistence. Two slots (A/B): payload first, then the superblock that commits it. */
#define CH 65536
#define FIRST_PAYLOAD 16
static u8 chunk[CH] __attribute__((aligned(512)));
static u32 crc_tab[256]; static int tab_ok;
static int have, loaded_seq_valid; static u32 seq; static int dirty; static u32 dirty_since;
static u64 slot_sectors;

u32 crc32_update(u32 crc, const void *p, usize n){
    if(!tab_ok){
        for(u32 i=0;i<256;i++){ u32 c = i; for(int k=0;k<8;k++) c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1; crc_tab[i] = c; }
        tab_ok = 1;
    }
    const u8 *b = p; crc = ~crc;
    while(n--) crc = crc_tab[(crc ^ *b++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}
static void le32(u8 *p, u32 v){ p[0]=(u8)v; p[1]=(u8)(v>>8); p[2]=(u8)(v>>16); p[3]=(u8)(v>>24); }
static u32 rd32(const u8 *p){ return (u32)p[0] | ((u32)p[1]<<8) | ((u32)p[2]<<16) | ((u32)p[3]<<24); }
static u64 slot_base(int s){ return FIRST_PAYLOAD + (u64)s * slot_sectors; }

struct sb { u32 seq, nfiles, crc; u64 bytes; int ok; };
static struct sb read_sb(int s){
    struct sb r = {0,0,0,0,0};
    static u8 sec[512] __attribute__((aligned(512)));
    if(blk_read((u64)s, 1, sec)) return r;
    if(memcmp(sec, "FADALFS1", 8)) return r;
    if(crc32_update(0, sec, 28) != rd32(sec + 28)) return r;
    r.seq = rd32(sec + 8); r.nfiles = rd32(sec + 12);
    r.bytes = (u64)rd32(sec + 16) | ((u64)rd32(sec + 20) << 32); r.crc = rd32(sec + 24);
    r.ok = r.bytes <= slot_sectors * 512;
    return r;
}
/* streaming reader over a slot */
static u64 rd_sector, rd_end; static u32 rd_pos, rd_len; static int rd_err;
static void rd_open(int s, u64 bytes){ rd_sector = slot_base(s); rd_end = rd_sector + (bytes + 511) / 512; rd_pos = rd_len = 0; rd_err = 0; }
static int rd(void *dst, u32 n){
    u8 *o = dst;
    while(n){
        if(rd_pos == rd_len){
            u64 left = rd_end - rd_sector; if(!left){ rd_err = 1; return -1; }
            u32 c = left > CH/512 ? CH/512 : (u32)left;
            if(blk_read(rd_sector, c, chunk)){ rd_err = 1; return -1; }
            rd_sector += c; rd_pos = 0; rd_len = c * 512;
        }
        u32 k = rd_len - rd_pos; if(k > n) k = n;
        memcpy(o, chunk + rd_pos, k); rd_pos += k; o += k; n -= k;
    }
    return 0;
}
static int verify(int s, const struct sb *b){
    rd_open(s, b->bytes); u32 crc = 0; u64 left = b->bytes; static u8 tmp[4096];
    while(left){ u32 k = left > sizeof tmp ? sizeof tmp : (u32)left; if(rd(tmp, k)) return 0; crc = crc32_update(crc, tmp, k); left -= k; }
    return crc == b->crc;
}
static int load_slot(int s, const struct sb *b){
    rfs_wipe(); rd_open(s, b->bytes);
    for(u32 i=0;i<b->nfiles;i++){
        u8 h[8]; char path[96];
        if(rd(h, 8)) return -1;
        u32 plen = (u32)h[0] | ((u32)h[1] << 8), size = rd32(h + 4);
        if(plen == 0 || plen >= sizeof path) return -1;
        if(rd(path, plen)) return -1;
        path[plen] = 0;
        struct rfile *f = h[2] ? rfs_mkdir(path) : rfs_create(path);
        if(!f) return -1;
        if(!h[2] && size){
            if(rfs_reserve(f, size)) return -1;
            u32 left = size;
            while(left){ static u8 tmp[4096]; u32 k = left > sizeof tmp ? sizeof tmp : left; if(rd(tmp, k)) return -1; rfs_append(f, tmp, k); left -= k; }
        }
    }
    return 0;
}
/* ---- writer ---- */
static u64 wr_sector; static u32 wr_pos, wr_crc; static u64 wr_bytes; static int wr_err;
static void wr_flush(int pad){
    if(!wr_pos) return;
    u32 sectors = (wr_pos + 511) / 512;
    if(pad && wr_pos % 512) memset(chunk + wr_pos, 0, 512 - wr_pos % 512);
    if(blk_write(wr_sector, sectors, chunk)) wr_err = 1;
    wr_sector += sectors; wr_pos = 0;
}
static void wr(const void *p, u32 n){
    const u8 *b = p; wr_crc = crc32_update(wr_crc, b, n); wr_bytes += n;
    while(n && !wr_err){
        u32 k = CH - wr_pos; if(k > n) k = n;
        memcpy(chunk + wr_pos, b, k); wr_pos += k; b += k; n -= k;
        if(wr_pos == CH) wr_flush(0);
    }
}
int persist_sync(void){
    if(!have) return -1;
    int target = loaded_seq_valid ? 1 - (int)(seq & 1) : 0;      /* alternate slots by sequence parity */
    u32 nseq = seq + 1; target = (int)(nseq & 1);
    wr_sector = slot_base(target); wr_pos = 0; wr_crc = 0; wr_bytes = 0; wr_err = 0;
    u32 nfiles = 0;
    for(int i=0;i<RFS_MAX;i++){
        struct rfile *f = rfs_raw(i); if(!f || !f->used) continue;
        u32 plen = (u32)strlen(f->name); u8 h[8];
        if(wr_bytes + 8 + plen + f->size + 4096 > slot_sectors * 512) return -2;          /* disk full */
        h[0] = (u8)plen; h[1] = (u8)(plen >> 8); h[2] = (u8)f->isdir; h[3] = 0; le32(h + 4, f->isdir ? 0 : f->size);
        wr(h, 8); wr(f->name, plen); if(!f->isdir && f->size) wr(f->data, f->size);
        nfiles++;
    }
    wr_flush(1);
    if(wr_err) return -1;
    static u8 sec[512] __attribute__((aligned(512))); memset(sec, 0, sizeof sec);
    memcpy(sec, "FADALFS1", 8); le32(sec + 8, nseq); le32(sec + 12, nfiles);
    le32(sec + 16, (u32)wr_bytes); le32(sec + 20, (u32)(wr_bytes >> 32)); le32(sec + 24, wr_crc);
    le32(sec + 28, crc32_update(0, sec, 28));
    if(blk_write((u64)target, 1, sec)) return -1;               /* commit */
    seq = nseq; loaded_seq_valid = 1; dirty = 0;
    return 0;
}
static void mark_dirty(void){ if(!dirty){ dirty = 1; dirty_since = time_ms(); } }
void persist_tick(void){ if(have && dirty && (u32)(time_ms() - dirty_since) >= 2000) persist_sync(); }
int persist_present(void){ return have; }
u32 persist_seq(void){ return seq; }
int persist_init(void){
    have = blk_init();
    if(!have) return -1;
    u64 total = blk_sectors();
    if(total < 64) { have = 0; return -1; }
    slot_sectors = (total - FIRST_PAYLOAD) / 2;
    struct sb a = read_sb(0), b = read_sb(1);
    int order[2] = { 0, 1 }; struct sb *sbs[2] = { &a, &b };
    if(b.ok && (!a.ok || (s32)(b.seq - a.seq) > 0)){ order[0] = 1; order[1] = 0; }
    for(int k=0;k<2;k++){
        int s = order[k]; struct sb *x = sbs[s];
        if(!x->ok || !verify(s, x)) continue;
        if(load_slot(s, x) == 0){ seq = x->seq; loaded_seq_valid = 1; rfs_set_hook(mark_dirty); dirty = 0; return 1; }
        rfs_init();                                          /* half-loaded: fall back to defaults */
    }
    seq = 0; loaded_seq_valid = 0;
    rfs_set_hook(mark_dirty); mark_dirty();                  /* blank disk: write the default tree soon */
    return 0;
}
