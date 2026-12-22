#include <fadal/kernel.h>
struct out { char *buf; usize size, n; };
static void put(struct out *o, char c){ if(o->n+1 < o->size) o->buf[o->n] = c; o->n++; }
static void pad(struct out *o, int cnt, char c){ while(cnt-- > 0) put(o, c); }

int kvsnprintf(char *buf, usize size, const char *fmt, va_list ap){
    struct out o = { buf, size, 0 };
    for(; *fmt; fmt++){
        if(*fmt != '%'){ put(&o, *fmt); continue; }
        fmt++;
        int left = 0, zero = 0, width = 0, lng = 0, prec = -1;
        for(;; fmt++){ if(*fmt=='-') left=1; else if(*fmt=='0') zero=1; else break; }
        while(*fmt>='0' && *fmt<='9') width = width*10 + (*fmt++ - '0');
        if(*fmt == '.'){
            fmt++; prec = 0;
            if(*fmt == '*'){ prec = va_arg(ap, int); fmt++; if(prec < 0) prec = -1; }
            else while(*fmt>='0' && *fmt<='9') prec = prec*10 + (*fmt++ - '0');
        }
        while(*fmt=='l'){ lng++; fmt++; }
        char tmp[24]; int tl = 0; const char *s = NULL; char sign = 0;
        switch(*fmt){
        case '%': put(&o,'%'); continue;
        case 'c': tmp[0]=(char)va_arg(ap,int); s=tmp; tl=1; break;
        case 's': s = va_arg(ap,const char*); if(!s) s="(null)";
                   tl = 0; while(s[tl] && (prec < 0 || tl < prec)) tl++;
                   break;
        case 'd': case 'u': case 'x': case 'X': {
            u64 v; unsigned base = (*fmt=='d'||*fmt=='u') ? 10 : 16;
            if(*fmt=='d'){
                s64 sv = lng ? va_arg(ap,long long) : (s64)va_arg(ap,int);
                if(sv<0){ sign='-'; v=(u64)(-sv); } else v=(u64)sv;
            } else v = lng ? va_arg(ap,unsigned long long) : (u64)va_arg(ap,unsigned int);
            const char *dg = (*fmt=='X') ? "0123456789ABCDEF" : "0123456789abcdef";
            char rev[24]; int rl=0;
            do { rev[rl++] = dg[v % base]; v /= base; } while(v);
            while(rl) tmp[tl++] = rev[--rl];
            s = tmp; break; }
        default: put(&o,'%'); put(&o,*fmt); continue;
        }
        int total = tl + (sign?1:0);
        if(!left && !zero) pad(&o, width-total, ' ');
        if(sign) put(&o, sign);
        if(!left && zero) pad(&o, width-total, '0');
        for(int i=0;i<tl;i++) put(&o, s[i]);
        if(left) pad(&o, width-total, ' ');
        if(!*fmt) break;
    }
    if(size){ usize e = o.n < size-1 ? o.n : size-1; buf[e]=0; }
    return (int)o.n;
}
int ksnprintf(char *buf, usize size, const char *fmt, ...){
    va_list ap; va_start(ap, fmt); int r = kvsnprintf(buf,size,fmt,ap); va_end(ap); return r;
}
