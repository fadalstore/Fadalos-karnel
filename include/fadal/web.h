#ifndef FADAL_WEB_H
#define FADAL_WEB_H
#include <fadal/types.h>
/* One rendered character of a page: attr bits 0-2 colour index, 8 underline, 16 bold; link = 1-based link id (0 = none). */
struct wc { u8 ch, attr; u16 link; };
#define WEB_MAXLINKS 400
#define WEB_URLMAX 256
struct webstate {
    struct wc *w; u32 n, cap;
    u32 *ls, *le; u32 nlines, maxlines; int cols;           /* wrapped line table */
    char title[64], url[WEB_URLMAX], status[100]; int secure, loading, code;
    char (*links)[WEB_URLMAX]; int nlinks;
    char hist[16][WEB_URLMAX]; int nh;
};
extern struct webstate web;
extern void (*web_redraw)(void);                            /* set by the desktop; shows "loading" progress */
int  url_join(const char *base, const char *ref, char *out, usize n);
void html_render(struct webstate *ws, const u8 *html, u32 n, const char *base);
void text_render(struct webstate *ws, const u8 *d, u32 n);
void web_init(void);
void web_layout(int cols);
void web_navigate(const char *url, int push);
void web_back(void);
void web_show_html(const char *url, const char *html);     /* tests / about: pages */
void gui_open_browser(const char *url);
#endif
