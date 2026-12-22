#include <fadal/kernel.h>
#include <fadal/netstack.h>
#include <fadal/web.h>
/* Browser back-end: fetch (http/https, redirects), decide html/text/binary, render, history. */
#define BODY_MAX (1u << 20)
static u8 *body;
struct sink_ctx { u32 n; };
static int web_sink(void *ctx, const u8 *d, u32 n){
    struct sink_ctx *c = ctx; u32 k = n;
    if(c->n + k > BODY_MAX) k = BODY_MAX - c->n;
    memcpy(body + c->n, d, k); c->n += k; return 0;
}
static const char home_html[] =
    "<html><head><title>FadalOS Browser</title></head><body>"
    "<h1>FadalOS Browser</h1>"
    "<p>A small text browser: it shows headings, paragraphs, lists, tables, links and plain text. "
    "It has <b>no JavaScript, CSS or images</b>, so sites that need them will look empty.</p>"
    "<h2>How to use</h2><ul>"
    "<li>Click a link, or press <b>Ctrl-L</b> / click the address bar and type a web address, then <b>Enter</b>.</li>"
    "<li>Addresses without http:// are tried with https:// first.</li>"
    "<li>Up / Down / PgUp / PgDn scroll. Backspace or the &lt; button goes back.</li>"
    "<li>HTTPS uses TLS 1.3 only, and checks the certificate.</li></ul>"
    "<h2>Try</h2><ul>"
    "<li><a href='http://example.com/'>example.com</a> (plain HTTP)</li>"
    "<li><a href='https://example.com/'>example.com</a> (HTTPS)</li>"
    "<li><a href='http://info.cern.ch/'>info.cern.ch</a> - the first web site</li>"
    "<li><a href='https://en.wikipedia.org/wiki/Somalia'>Wikipedia: Somalia</a></li>"
    "<li><a href='https://text.npr.org/'>text.npr.org</a> - news as text</li></ul>"
    "<p>Files you save with <b>wget</b> go to ~/Downloads.</p></body></html>";

static void set_status(const char *fmt, ...) __attribute__((format(printf,1,2)));
static void set_status(const char *fmt, ...){ va_list ap; va_start(ap, fmt); kvsnprintf(web.status, sizeof web.status, fmt, ap); va_end(ap); }
static void redraw(void){ if(web_redraw) web_redraw(); }
static void hpush(const char *u){
    if(!u[0]) return;
    if(web.nh == 16){ memmove(web.hist[0], web.hist[1], 15 * WEB_URLMAX); web.nh = 15; }
    kstrlcpy(web.hist[web.nh++], u, WEB_URLMAX);
}
static int looks_html(const u8 *d, u32 n){
    u32 lim = n < 2048 ? n : 2048; int tags = 0;
    for(u32 i=0;i+1<lim;i++) if(d[i] == '<' && ((d[i+1] >= 'a' && d[i+1] <= 'z') || (d[i+1] >= 'A' && d[i+1] <= 'Z') || d[i+1] == '!' || d[i+1] == '/')) tags++;
    return tags >= 2;
}
static int looks_binary(const u8 *d, u32 n){
    u32 lim = n < 1024 ? n : 1024, bad = 0;
    for(u32 i=0;i<lim;i++) if(d[i] == 0 || (d[i] < 9) || (d[i] > 13 && d[i] < 32)) bad++;
    return bad > 4;
}
void web_show_html(const char *url, const char *html){
    web_init(); if(!web.w) return;
    kstrlcpy(web.url, url, sizeof web.url);
    html_render(&web, (const u8*)html, (u32)strlen(html), url);
    web_layout(web.cols ? web.cols : 80);
    web.code = 0; web.secure = 0; web.loading = 0;
}
static void show_text(const char *url, const char *title, const char *txt){
    kstrlcpy(web.url, url, sizeof web.url);
    text_render(&web, (const u8*)txt, (u32)strlen(txt)); kstrlcpy(web.title, title, sizeof web.title);
    web_layout(web.cols ? web.cols : 80);
}
void web_navigate(const char *in, int push){
    web_init(); if(!web.w) return;
    if(!body){ body = kmalloc(BODY_MAX); if(!body) return; }
    char u[WEB_URLMAX]; usize l = 0;
    while(*in == ' ') in++;
    while(in[l] && l + 1 < sizeof u) { u[l] = in[l]; l++; }
    while(l && u[l-1] == ' ') l--;
    u[l] = 0;
    if(!l) return;
    char prev[WEB_URLMAX]; kstrlcpy(prev, web.url, sizeof prev);
    if(!strcmp(u, "about:home")){
        if(push && strcmp(prev, "about:home")) hpush(prev);
        web_show_html("about:home", home_html); set_status("FadalOS Browser"); return;
    }
    int has = strstr(u, "://") != NULL;
    if(!has){                                              /* "mailto:", "javascript:", "tel:" ... but not "host:8080" */
        const char *c = u; while((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '+' || *c == '-' || *c == '.') c++;
        if(*c == ':' && c > u && !(c[1] >= '0' && c[1] <= '9')){ set_status("Unsupported link type (only http and https)"); return; }
    }
    if(has && strncmp(u, "http://", 7) && strncmp(u, "https://", 8)){ set_status("Unsupported link type (only http and https)"); return; }
    char try1[WEB_URLMAX]; if(has) kstrlcpy(try1, u, sizeof try1); else ksnprintf(try1, sizeof try1, "https://%s", u);
    web.loading = 1; set_status("Loading %s ...", try1); redraw();
    struct http_info hi; struct sink_ctx c = {0};
    int r = http_get(try1, web_sink, &c, &hi);
    if(r < 0 && !has){
        char try2[WEB_URLMAX]; ksnprintf(try2, sizeof try2, "http://%s", u);
        set_status("https failed (%s). Trying http ...", hi.err); redraw();
        c.n = 0; kstrlcpy(try1, try2, sizeof try1); r = http_get(try1, web_sink, &c, &hi);
    }
    web.loading = 0;
    if(push && prev[0] && strcmp(prev, try1)) hpush(prev);
    if(r < 0){
        char msg[512]; ksnprintf(msg, sizeof msg, "Cannot open\n  %s\n\nReason: %s\n\nTips:\n  - check the address\n  - Start > System Settings > Renew DHCP if you are offline\n"
                                 "  - HTTPS works with TLS 1.3 sites only\n  - press Backspace to go back\n", try1, hi.err);
        show_text(try1, "Error", msg); web.secure = 0; web.code = 0; set_status("Failed: %s", hi.err); return;
    }
    const char *final = hi.url[0] ? hi.url : try1;
    web.secure = hi.secure[0] != 0; web.code = hi.status;
    if(looks_binary(body, c.n)){
        char msg[200]; ksnprintf(msg, sizeof msg, "This looks like a binary file (%u bytes).\nUse the terminal:  wget %s\n", c.n, final);
        show_text(final, "Binary file", msg);
    } else if(looks_html(body, c.n)){
        kstrlcpy(web.url, final, sizeof web.url); html_render(&web, body, c.n, final); web_layout(web.cols ? web.cols : 80);
    } else {
        kstrlcpy(web.url, final, sizeof web.url); text_render(&web, body, c.n); web.title[0] = 0; web_layout(web.cols ? web.cols : 80);
    }
    set_status("HTTP %d  %u bytes%s", hi.status, c.n, c.n >= BODY_MAX ? " (truncated)" : "");
}
void web_back(void){
    if(web.nh <= 0){ set_status("No earlier page"); return; }
    char u[WEB_URLMAX]; kstrlcpy(u, web.hist[--web.nh], sizeof u);
    web_navigate(u, 0);
}
