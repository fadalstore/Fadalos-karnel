#ifndef HOST_TEST
#include <fadal/kernel.h>
void *memset(void *d, int c, usize n){ void *r=d; __asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory"); return r; }
void *memcpy(void *d, const void *s, usize n){ void *r=d; __asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory"); return r; }
void *memmove(void *d, const void *s, usize n){
    u8 *a=d; const u8 *b=s;
    if(a<=b || a>=b+n){ return memcpy(d,s,n); }
    while(n--) a[n]=b[n];
    return d;
}
int memcmp(const void *a, const void *b, usize n){
    const u8 *x=a,*y=b; for(; n; n--,x++,y++) if(*x!=*y) return *x-*y; return 0;
}
usize strlen(const char *s){ usize n=0; while(s[n]) n++; return n; }
int strcmp(const char *a, const char *b){ while(*a && *a==*b){a++;b++;} return (u8)*a-(u8)*b; }
int strncmp(const char *a, const char *b, usize n){
    for(; n; n--,a++,b++){ if(*a!=*b) return (u8)*a-(u8)*b; if(!*a) return 0; } return 0;
}
char *strstr(const char *h, const char *n){
    usize nl = strlen(n); if(!nl) return (char*)h;
    for(; *h; h++) if(*h == *n && !strncmp(h, n, nl)) return (char*)h;
    return NULL;
}
char *strchr(const char *s, int c){ for(;; s++){ if(*s==(char)c) return (char*)s; if(!*s) return NULL; } }
#endif
