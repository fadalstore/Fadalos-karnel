#include <fadal/kernel.h>
#include <fadal/ui.h>
int term_cols = 80, term_rows = 24, term_cx, term_cy, term_dirty = 1;
char term_ch[TERM_MAXR][TERM_MAXC];
u8   term_fg[TERM_MAXR][TERM_MAXC];
static u8 cur_fg = 0;
void term_color(u8 c){ cur_fg = c; }
static void clear_row(int r){ memset(term_ch[r], ' ', TERM_MAXC); memset(term_fg[r], 0, TERM_MAXC); }
void term_clear(void){
    for(int r=0;r<TERM_MAXR;r++) clear_row(r);
    term_cx = term_cy = 0; term_dirty = 1;
}
void term_resize(int cols, int rows){
    if(cols > TERM_MAXC) cols = TERM_MAXC;
    if(rows > TERM_MAXR) rows = TERM_MAXR;
    if(cols < 20) cols = 20;
    if(rows < 5) rows = 5;
    int shift = term_cy - (rows - 1);
    if(shift > 0){
        for(int r=0; r+shift<term_rows; r++){
            memcpy(term_ch[r], term_ch[r+shift], TERM_MAXC); memcpy(term_fg[r], term_fg[r+shift], TERM_MAXC);
        }
        term_cy -= shift;
    }
    for(int r=rows; r<TERM_MAXR; r++) clear_row(r);
    term_cols = cols; term_rows = rows;
    if(term_cx > cols) term_cx = cols;
    term_dirty = 1;
}
static void scroll(void){
    for(int r=1;r<term_rows;r++){
        memcpy(term_ch[r-1], term_ch[r], TERM_MAXC); memcpy(term_fg[r-1], term_fg[r], TERM_MAXC);
    }
    clear_row(term_rows-1);
}
static void newline(void){ term_cx = 0; if(++term_cy >= term_rows){ term_cy = term_rows-1; scroll(); } }
void term_putc(char c){
    extern void serial_putc(char c);
    serial_putc(c);
    term_dirty = 1;
    if(c=='\r') return;
    if(c=='\n'){ newline(); return; }
    if(c=='\b'){
        if(term_cx > 0){ term_cx--; term_ch[term_cy][term_cx] = ' '; }
        return;
    }
    if(c=='\t'){ do term_putc(' '); while(term_cx % 4); return; }
    if((u8)c < 32) return;
    if(term_cx >= term_cols) newline();
    term_ch[term_cy][term_cx] = c; term_fg[term_cy][term_cx] = cur_fg; term_cx++;
}
void term_puts(const char *s){ while(*s) term_putc(*s++); }
void tprintf(const char *fmt, ...){
    char b[512]; va_list ap; va_start(ap, fmt); kvsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    term_puts(b);
}
