#ifndef FADAL_FS_H
#define FADAL_FS_H
#include <fadal/types.h>
#define RFS_MAX 256
#define RFS_HOME "/home/fadal"
struct rfile { char name[96]; u8 *data; u32 size, cap; int used, isdir; };   /* name = absolute path */
void rfs_init(void);                                     /* creates /, /home/fadal/..., /etc ... */
struct rfile *rfs_find(const char *path);
struct rfile *rfs_create(const char *path);              /* file; parent must exist; truncates */
struct rfile *rfs_mkdir(const char *path);
int  rfs_append(struct rfile *f, const void *d, u32 len);
int  rfs_delete(const char *path);                       /* 0 ok, -1 missing, -2 dir not empty */
struct rfile *rfs_child(const char *dir, int idx);       /* idx-th direct child of dir */
const char *rfs_base(const char *path);
struct rfile *rfs_raw(int i);                            /* raw slot access (persistence) */
void rfs_wipe(void);
int  rfs_reserve(struct rfile *f, u32 cap);
void rfs_set_hook(void (*h)(void));                      /* called after every mutation */
void rfs_parent(const char *path, char *out, usize n);
int  rfs_resolve(const char *cwd, const char *in, char *out, usize n);  /* ~, ., .., relative -> absolute */
#endif
