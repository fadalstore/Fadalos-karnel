#ifndef FADAL_BOOTINFO_H
#define FADAL_BOOTINFO_H
#include <fadal/types.h>
#define BOOTINFO_MAGIC 0x464144414C4F5331ULL   /* "FADALOS1" */
struct boot_info {
    u64 magic;
    u64 fb_base;       /* linear framebuffer (0 = none) */
    u32 fb_width, fb_height, fb_pitch_px;
    u32 fb_bgr;        /* 1: bytes are B,G,R,x ; 0: R,G,B,x */
    u64 heap_base, heap_size;
};
#endif
