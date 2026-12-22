/* HTML renderer / URL resolver tests, plus a fuzz loop (build with -fsanitize=address,undefined). */
#include <stdio.h>
#include <stdlib.h>
#include <fadal/kernel.h>
#include <fadal/web.h>
static int bad;
#define CHECK(c) do{ if(!(c)){ printf("  FAIL line %d: %s\n", __LINE__, #c); bad++; } }while(0)
static char *flat(int cols, char *out, usize cap){                  /* wrapped page -> text with \n */
    web_layout(cols); usize o = 0;
    for(u32 l=0;l<web.nlines && o + 2 < cap;l++){
        for(u32 i=web.ls[l]; i<web.le[l] && o + 2 < cap; i++) out[o++] = (char)web.w[i].ch;
        out[o++] = '\n';
    }
    out[o] = 0; return out;
}
static const char *render(const char *html, int cols){
    static char buf[1 << 16]; html_render(&web, (const u8*)html, (u32)strlen(html), "http://h.test/dir/page.html"); return flat(cols, buf, sizeof buf);
}
#define EXPECT(html, cols, want) do{ const char *g = render(html, cols); if(strcmp(g, want)){ printf("  FAIL line %d\n    got:  [%s]\n    want: [%s]\n", __LINE__, g, want); bad++; } }while(0)
static void join(const char *base, const char *ref, const char *want){
    char o[512]; url_join(base, ref, o, sizeof o);
    if(strcmp(o, want)){ printf("  FAIL url_join(%s, %s) = %s want %s\n", base, ref, o, want); bad++; }
}
int main(void){
    web_init(); CHECK(web.w != NULL);
    /* URL joining */
    const char *B = "http://a.test/x/y/page.html?q=1#f";
    join(B, "https://b.test/z", "https://b.test/z"); join(B, "//c.test/p", "http://c.test/p"); join(B, "/root", "http://a.test/root");
    join(B, "other.html", "http://a.test/x/y/other.html"); join(B, "../up.html", "http://a.test/x/up.html"); join(B, "../../../way/up", "http://a.test/way/up");
    join(B, "./same/./deeper/../e.html", "http://a.test/x/y/same/e.html"); join(B, "?s=2", "http://a.test/x/y/page.html?s=2"); join(B, "#top", "http://a.test/x/y/page.html?q=1#top");
    join(B, "", B); join("http://a.test", "x", "http://a.test/x"); join("https://a.test:8443/d/", "e", "https://a.test:8443/d/e"); join(B, "mailto:me@x.y", "mailto:me@x.y");
    join(B, "a/b/", "http://a.test/x/y/a/b/"); join(B, "/a/../b", "http://a.test/b"); join("http://a.test/a/b", "..", "http://a.test/");
    /* basic structure */
    EXPECT("<html><head><title>T</title><style>p{color:red}</style></head><body><h1>Hello</h1><p>One <b>two</b> &amp; three<br>four</p><ul><li>a<li>b</ul><a href='/x'>link</a><script>alert(1)</script></body></html>",
           80, "Hello\n\nOne two & three\nfour\n\n* a\n* b\n\nlink\n");
    CHECK(!strcmp(web.title, "T")); CHECK(web.nlinks == 1 && !strcmp(web.links[0], "http://h.test/x"));
    { u32 i = web.n; while(i > 0 && web.w[i-1].ch != 'l') i--; CHECK(i > 0 && web.w[i-1].link == 1 && (web.w[i-1].attr & 8)); }
    /* entities and UTF-8 */
    EXPECT("<p>&lt;b&gt; &#65;&#x42; &copy; &nbsp;x &unknown; &amp</p>", 80, "<b> AB (c)  x &unknown; &amp\n");
    EXPECT("<p>caf\xC3\xA9 \xE2\x80\x9Cq\xE2\x80\x9D \xE2\x80\x94 \xE2\x82\xAC \xD8\xB3</p>", 80, "cafe \"q\" -- EUR ?\n");
    /* ordered / nested lists, pre, hr, table, img, input */
    EXPECT("<ol><li>one<li>two<ul><li>in</ul><li>three</ol>", 80, "1. one\n2. two\n  * in\n3. three\n");
    EXPECT("a<pre>  x\n    y</pre>b", 80, "a\n\n  x\n    y\n\nb\n");
    EXPECT("<table><tr><td>a<td>b<tr><td>c<td>d</table>", 80, "a | b\nc | d\n");
    EXPECT("<img src=x alt='A pic'><input type=submit value=Go><input type=hidden name=q>", 80, "[A pic] [Go]\n");
    /* comments, doctype, malformed markup, quotes with '>' */
    EXPECT("<!DOCTYPE html><!-- hidden <b>x</b> -->vis<p>ok < 5 and 3 > 2</p><a href=\"a>b\">z</a>", 80, "vis\n\nok < 5 and 3 > 2\n\nz\n");
    CHECK(web.nlinks == 1 && !strcmp(web.links[0], "http://h.test/dir/a>b"));
    EXPECT("<script>if(a<b){x='</scr'+'ipt>'}</script>after<style>b{}</style>", 80, "after\n");
    EXPECT("<b>unclosed <i>tags <a href=y>and link", 80, "unclosed tags and link\n"); CHECK(web.nlinks == 1);
    EXPECT("<base href='http://other.test/base/'><a href=rel>r</a>", 80, "r\n"); CHECK(!strcmp(web.links[0], "http://other.test/base/rel"));
    /* wrapping */
    EXPECT("<p>the quick brown fox jumps over the lazy dog</p>", 16, "the quick brown\nfox jumps over\nthe lazy dog\n");
    EXPECT("<p>abcdefghijklmnopqrstuvwxyz</p>", 10, "abcdefghij\nklmnopqrst\nuvwxyz\n");
    EXPECT("<p>exactly10c next</p>", 10, "exactly10c\nnext\n");
    EXPECT("text only\n\n\nthree blank lines collapse", 80, "text only three blank lines collapse\n");
    /* plain text mode */
    { static char buf[256]; text_render(&web, (const u8*)"line1\r\nTab\there\n\x01x", 18); const char *g = flat(80, buf, sizeof buf); CHECK(!strcmp(g, "line1\nTab    here\n?x\n")); }
    /* empty / giant inputs must not crash */
    EXPECT("", 80, ""); EXPECT("   \n  ", 80, "");
    { static char big[200000]; memset(big, 'a', sizeof big - 1); big[sizeof big - 1] = 0; render(big, 80); CHECK(web.n > 0); }
    { static char many[300000]; usize o = 0; while(o + 20 < sizeof many){ memcpy(many + o, "<a href=/x>l</a> ", 17); o += 17; } many[o] = 0; render(many, 80); CHECK(web.nlinks == WEB_MAXLINKS); }
    /* fuzz: random mutations of a seed page + pure noise */
    static const char *seed = "<html><head><title>x</title><script>a</script></head><body><h2>H</h2><p>t <a href='/a?b=1&amp;c'>l</a> &amp; &#x41; <img alt=q>"
        "<ul><li>a<ol><li>b</ol></ul><table><tr><th>h<td>d</table><pre>p\n q</pre><input type=text><!-- c --></body></html>";
    srand(12345); usize sl = strlen(seed);
    for(int it=0; it<4000; it++){
        static u8 buf[512]; usize n = sl; memcpy(buf, seed, sl);
        int muts = 1 + rand() % 8;
        for(int m=0;m<muts;m++){ int k = rand() % 4; usize pos = (usize)rand() % n;
            if(k == 0) buf[pos] = (u8)rand(); else if(k == 1) buf[pos] = "<>&;\"'/ =#x"[rand() % 11];
            else if(k == 2 && n + 1 < sizeof buf){ memmove(buf + pos + 1, buf + pos, n - pos); buf[pos] = (u8)rand(); n++; }
            else if(n > 4){ memmove(buf + pos, buf + pos + 1, n - pos - 1); n--; } }
        html_render(&web, buf, (u32)n, "http://f.test/a/b"); web_layout(1 + rand() % 90);
    }
    for(int it=0; it<2000; it++){ static u8 buf[256]; usize n = (usize)(rand() % 255); for(usize i=0;i<n;i++) buf[i] = (u8)rand(); html_render(&web, buf, (u32)n, "http://f.test/"); web_layout(20); text_render(&web, buf, (u32)n); web_layout(7); }
    printf(bad ? "html: %d FAILED\n" : "html renderer / urls / fuzz: all passed\n", bad); return bad != 0;
}
