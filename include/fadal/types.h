#ifndef FADAL_TYPES_H
#define FADAL_TYPES_H
typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef signed char        s8;
typedef signed short       s16;
typedef signed int         s32;
typedef signed long long   s64;
typedef unsigned long      usize;
#ifndef NULL
#define NULL ((void *)0)
#endif
/* Big-endian byte access (wire format) */
static inline u16 get16(const u8 *p){ return (u16)((p[0] << 8) | p[1]); }
static inline u32 get32(const u8 *p){ return ((u32)p[0]<<24)|((u32)p[1]<<16)|((u32)p[2]<<8)|p[3]; }
static inline void put16(u8 *p, u16 v){ p[0]=(u8)(v>>8); p[1]=(u8)v; }
static inline void put32(u8 *p, u32 v){ p[0]=(u8)(v>>24); p[1]=(u8)(v>>16); p[2]=(u8)(v>>8); p[3]=(u8)v; }
#define IP4(a,b,c,d) (((u32)(a)<<24)|((u32)(b)<<16)|((u32)(c)<<8)|(u32)(d))
#endif
