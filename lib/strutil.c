#include <fadal/kernel.h>
usize kstrlcpy(char *d, const char *s, usize n){
    usize i=0; if(!n) return 0;
    for(; s[i] && i+1<n; i++) d[i]=s[i];
    d[i]=0; return i;
}
