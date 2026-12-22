/* Drives the real GUI code with synthetic mouse/keyboard events and dumps PPM screenshots. */
#include <stdio.h>
#include <stdlib.h>
#include <fadal/kernel.h>
#include <fadal/netstack.h>
#include <fadal/fs.h>
#include <fadal/ui.h>
#include <fadal/web.h>
static int FW = 1280, FH = 800; static u32 *fb;
static void shot(const char *name){
    FILE *f = fopen(name, "wb"); fprintf(f, "P6\n%d %d\n255\n", FW, FH);
    for(int i=0;i<FW*FH;i++){ u8 rgb[3] = { (u8)(fb[i]>>16), (u8)(fb[i]>>8), (u8)fb[i] }; fwrite(rgb,1,3,f); }
    fclose(f);
}
static void moveto(int x, int y){ int cx, cy; gui_cursor(&cx, &cy); gui_mouse(x - cx, y - cy, 0); }
static void click(int x, int y){ moveto(x, y); gui_mouse(0, 0, 1); gui_mouse(0, 0, 0); }
static void __attribute__((unused)) dbl(int x, int y){ click(x, y); click(x, y); }
static void __attribute__((unused)) drag(int x0, int y0, int x1, int y1){
    moveto(x0, y0); gui_mouse(0, 0, 1);
    for(int i=1;i<=8;i++) gui_mouse((x1-x0)/8, (y1-y0)/8, 1);
    gui_mouse(0, 0, 0);
}
static void typ(const char *s){ for(; *s; s++) gui_key(*s); gui_key('\n'); }
int main(void){
    struct boot_info bi;
    fb = calloc((usize)FW*FH, 4);
    bi = (struct boot_info){ BOOTINFO_MAGIC, (u64)(usize)fb, (u32)FW, (u32)FH, (u32)FW, 1, 0, 0 };
    rfs_init();
    if(gui_init(&bi)){ printf("gui_init failed\n"); return 1; }
    shell_init();
    net_cfg.ip = IP4(10,0,2,15); net_cfg.mask = 0xFFFFFF00u; net_cfg.gw = IP4(10,0,2,2); net_cfg.dns = IP4(10,0,2,3);
    net_cfg.mac[0]=0x52; net_cfg.mac[1]=0x54; net_cfg.mac[5]=0x56; strcpy(net_cfg.nic, "e1000");
    net_rx_pkts = 1432; net_tx_pkts = 977; delay_ms(754000);
    typ("neofetch"); typ("ls"); typ("cd Documents"); typ("cat welcome.txt");
    gui_render(); shot("/tmp/s1_desktop.ppm");

    int H = FH / gui_scale(), bad = 0;
#define CHECK(c) do{ if(!(c)){ printf("FAIL line %d: %s\n", __LINE__, #c); bad++; } }while(0)
    int my0 = H - 28 - 236 - 2;                       /* start-menu geometry (see desktop.c) */
#define MITEM(i) (my0 + 4 + 22*(i) + 11)
    click(30, H - 14);                    gui_render(); shot("/tmp/s2_menu.ppm");
    click(60, MITEM(1));                  /* Files - Home */
    /* Files window: x=42 y=38; toolbar y=65: Up 46, New Folder 84, New File 176, Delete 260; rows from y=108 */
    click(100, 70);                       /* New Folder */
    CHECK(rfs_find(RFS_HOME "/New Folder") != NULL);
    click(100, 70);
    CHECK(rfs_find(RFS_HOME "/New Folder 2") != NULL);
    click(152, 108 + 2*16 + 8);           /* select "New Folder" */
    click(280, 70);                       /* Delete */
    CHECK(rfs_find(RFS_HOME "/New Folder") == NULL);
    /* New File -> editor opens; type, save with Ctrl-S */
    click(190, 70);
    CHECK(rfs_find(RFS_HOME "/New File.txt") != NULL);
    for(const char *t = "Hello FadalOS"; *t; t++) gui_key(*t);
    gui_key('\n'); for(const char *t = "line two"; *t; t++) gui_key(*t);
    gui_key(KEY_HOME); gui_key('>'); gui_key(' ');          /* "> line two" */
    gui_key(KEY_UP); gui_key(KEY_END); gui_key('!');          /* "Hello FadalOS!" */
    gui_key(KEY_DOWN); gui_key(KEY_END); gui_key('\b');       /* delete last char of line 2 */
    gui_key(19);                                              /* Ctrl-S */
    { struct rfile *f = rfs_find(RFS_HOME "/New File.txt");
      CHECK(f && f->size == strlen("Hello FadalOS!\n> line tw") && !memcmp(f->data, "Hello FadalOS!\n> line tw", f->size)); }
    gui_render(); shot("/tmp/s7_editor.ppm");
    /* unsaved change -> first close click warns, second discards */
    gui_key('Z');
    click(42 + 20 + 12 + 0, 38 + 22 + 12);   /* close dot of the editor (cascade offset) */
    gui_render(); shot("/tmp/s7b_warn.ppm");
    /* Start menu > Text Editor creates ~/Documents/untitled.txt */
    click(30, H - 14); click(60, MITEM(4));
    CHECK(rfs_find(RFS_HOME "/Documents/untitled.txt") != NULL);
    gui_key(KEY_F1 + 2);                  /* F3: settings */
    gui_render(); shot("/tmp/s5_settings.ppm");
    /* web browser: home page from the Start menu, then a rich page, keyboard URL entry, back, error page */
    click(30, H - 14); click(60, MITEM(5));
    gui_render(); shot("/tmp/s8_browser.ppm");
    CHECK(!strcmp(web.url, "about:home") && web.nlinks >= 4);
    web_show_html("http://demo.test/docs/index.html",
        "<html><head><title>Demo page</title></head><body><h1>FadalOS web demo</h1><p>This is <b>bold</b>, <i>italic</i>, <code>code</code> and a "
        "<a href='/docs/next.html'>relative link</a> inside a long paragraph that must wrap nicely across the window width without breaking words.</p>"
        "<h2>List</h2><ul><li>First item<li>Second item<ol><li>nested one<li>nested two</ol></ul><h3>Table</h3>"
        "<table><tr><th>Name<th>Size<tr><td>kernel<td>240 KB<tr><td>loader<td>5 KB</table><pre>pre  formatted\n   text</pre><hr>"
        "<p>caf\xC3\xA9 &mdash; &copy; 2026 &amp; more</p></body></html>");
    gui_key(KEY_END); gui_key(KEY_HOME); gui_render(); shot("/tmp/s9_page.ppm");
    gui_key(12); for(const char *t = "about:home"; *t; t++) gui_key(*t); gui_key('\n');
    CHECK(!strcmp(web.url, "about:home"));
    gui_key(12); for(const char *t = "no-such-host.invalid/x"; *t; t++) gui_key(*t); gui_key('\n');
    CHECK(!strcmp(web.title, "Error"));
    gui_render(); shot("/tmp/s10_error.ppm");
    gui_key('\b');                          /* Backspace = back */
    CHECK(!strcmp(web.url, "about:home"));
    printf(bad ? "gui: %d FAILED\n" : "gui interaction checks: all passed\n", bad);
    return bad != 0;
}
