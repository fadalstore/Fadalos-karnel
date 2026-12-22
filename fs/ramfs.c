#include <fadal/kernel.h>
#include <fadal/fs.h>
static struct rfile files[RFS_MAX];
static void (*dirty_hook)(void);
void rfs_set_hook(void (*h)(void)){ dirty_hook = h; }
static void touch(void){ if(dirty_hook) dirty_hook(); }
struct rfile *rfs_raw(int i){ return (i >= 0 && i < RFS_MAX) ? &files[i] : NULL; }
void rfs_wipe(void){ memset(files, 0, sizeof files); }
int rfs_reserve(struct rfile *f, u32 cap){
    if(cap <= f->cap) return 0;
    u8 *nb = kmalloc(cap); if(!nb) return -1;
    if(f->size) memcpy(nb, f->data, f->size);
    f->data = nb; f->cap = cap; return 0;
}

const char *rfs_base(const char *p){
    const char *b = p;
    for(; *p; p++) if(*p == '/' && p[1]) b = p + 1;
    return b;
}
void rfs_parent(const char *p, char *out, usize n){
    kstrlcpy(out, p, n);
    usize l = strlen(out);
    while(l > 1 && out[l-1] == '/') out[--l] = 0;
    while(l > 0 && out[l-1] != '/') l--;
    if(l > 1) l--;
    if(l == 0){ out[0] = '/'; l = 1; }
    out[l] = 0;
}
struct rfile *rfs_find(const char *p){
    for(int i=0;i<RFS_MAX;i++) if(files[i].used && !strcmp(files[i].name, p)) return &files[i];
    return NULL;
}
static struct rfile *slot(const char *p, int isdir){
    if(strlen(p) >= sizeof files[0].name) return NULL;
    for(int i=0;i<RFS_MAX;i++) if(!files[i].used){
        memset(&files[i], 0, sizeof files[i]);
        files[i].used = 1; files[i].isdir = isdir; kstrlcpy(files[i].name, p, sizeof files[i].name);
        touch(); return &files[i];
    }
    return NULL;
}
static int parent_ok(const char *p){
    char par[96]; rfs_parent(p, par, sizeof par);
    struct rfile *f = rfs_find(par);
    return f && f->isdir;
}
struct rfile *rfs_mkdir(const char *p){
    struct rfile *f = rfs_find(p);
    if(f) return f->isdir ? f : NULL;
    if(strcmp(p, "/") && !parent_ok(p)) return NULL;
    return slot(p, 1);
}
struct rfile *rfs_create(const char *p){
    struct rfile *f = rfs_find(p);
    if(f){ if(f->isdir) return NULL; f->size = 0; touch(); return f; }
    if(!parent_ok(p)) return NULL;
    return slot(p, 0);
}
int rfs_append(struct rfile *f, const void *d, u32 len){
    if(f->size + len > f->cap){
        u32 nc = f->cap ? f->cap : 4096;
        while(nc < f->size + len) nc *= 2;
        u8 *nb = kmalloc(nc); if(!nb) return -1;
        if(f->size) memcpy(nb, f->data, f->size);
        f->data = nb; f->cap = nc;          /* old block leaks (bump heap) */
    }
    memcpy(f->data + f->size, d, len); f->size += len; touch(); return 0;
}
static int is_child(const char *e, const char *d){
    if(!strcmp(e, "/")) return 0;
    if(!strcmp(d, "/")) return strchr(e + 1, '/') == NULL;
    usize l = strlen(d);
    return !strncmp(e, d, l) && e[l] == '/' && e[l+1] && !strchr(e + l + 1, '/');
}
struct rfile *rfs_child(const char *dir, int idx){
    for(int i=0;i<RFS_MAX;i++) if(files[i].used && is_child(files[i].name, dir) && idx-- == 0) return &files[i];
    return NULL;
}
int rfs_delete(const char *p){
    struct rfile *f = rfs_find(p);
    if(!f || !strcmp(p, "/")) return -1;
    if(f->isdir && rfs_child(p, 0)) return -2;
    f->used = 0; touch(); return 0;
}
int rfs_resolve(const char *cwd, const char *in, char *out, usize n){
    char tmp[220]; usize t = 0;
    if(in[0] == '/'){ kstrlcpy(tmp, in, sizeof tmp); }
    else if(in[0] == '~' && (in[1] == 0 || in[1] == '/')){ ksnprintf(tmp, sizeof tmp, "%s%s", RFS_HOME, in + 1); }
    else ksnprintf(tmp, sizeof tmp, "%s/%s", cwd, in);
    usize o = 1; if(n < 2) return -1;
    out[0] = '/'; out[1] = 0;
    while(tmp[t]){
        while(tmp[t] == '/') t++;
        usize s = t; while(tmp[t] && tmp[t] != '/') t++;
        usize l = t - s; if(!l) break;
        if(l == 1 && tmp[s] == '.') continue;
        if(l == 2 && tmp[s] == '.' && tmp[s+1] == '.'){
            while(o > 1 && out[o-1] != '/') o--;
            if(o > 1) o--;
            out[o] = 0; if(!o){ out[0]='/'; out[1]=0; o = 1; }
            continue;
        }
        if(o + l + 2 > n) return -1;
        if(o > 1) out[o++] = '/';
        memcpy(out + o, tmp + s, l); o += l; out[o] = 0;
    }
    return 0;
}
static void put(const char *path, const char *text){
    struct rfile *f = rfs_create(path); if(f) rfs_append(f, text, (u32)strlen(text));
}
void rfs_init(void){
    memset(files, 0, sizeof files);
    void (*hk)(void) = dirty_hook; dirty_hook = NULL;
    rfs_mkdir("/"); rfs_mkdir("/bin"); rfs_mkdir("/etc"); rfs_mkdir("/home"); rfs_mkdir("/root"); rfs_mkdir("/tmp");
    rfs_mkdir(RFS_HOME); rfs_mkdir(RFS_HOME "/Documents"); rfs_mkdir(RFS_HOME "/Downloads");
    put("/etc/hostname", "laptop\n");
    put("/etc/os-release", "NAME=\"FadalOS\"\nVERSION=\"0.1\"\nID=fadalos\nPRETTY_NAME=\"FadalOS 0.1\"\n");
    put(RFS_HOME "/Documents/welcome.txt",
        "Welcome to FadalOS!\n\nThis is an independent kernel (not Linux).\n"
        "The disk is a RAM disk: files are lost on reboot.\n\n"
        "Open Start -> Terminal and try:\n  dhcp\n  ping example.com\n  wget http://example.com\n"
        "Downloads go to ~/Downloads.\n");
    dirty_hook = hk;
}
