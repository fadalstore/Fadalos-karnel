#ifndef FADAL_UI_H
#define FADAL_UI_H
#include <fadal/types.h>
#include <fadal/bootinfo.h>

/* keys */
#define KEY_UP 0x81
#define KEY_DOWN 0x82
#define KEY_LEFT 0x83
#define KEY_RIGHT 0x84
#define KEY_WIN  0x85
#define KEY_DEL  0x86
#define KEY_PGUP 0x87
#define KEY_PGDN 0x88
#define KEY_HOME 0x89
#define KEY_END  0x8A
#define KEY_F1   0x91
#define KEY_F5   0x95
#define KEY_F6   0x96
int  kbd_poll(void);                      /* -1 if none */
void ps2_init(void);
int  mouse_poll(int *dx, int *dy, int *btn);   /* dy: down positive; btn bit0=left */

/* terminal */
#define TERM_MAXC 240
#define TERM_MAXR 90
void term_resize(int cols, int rows);
void term_clear(void);
void term_putc(char c);
void term_puts(const char *s);
void term_color(u8 c);                    /* palette index 0..7 */
void tprintf(const char *fmt, ...) __attribute__((format(printf,1,2)));
extern int term_cols, term_rows, term_cx, term_cy, term_dirty;
extern char term_ch[TERM_MAXR][TERM_MAXC];
extern u8   term_fg[TERM_MAXR][TERM_MAXC];

/* shell */
void shell_init(void);
void shell_key(int c);
void shell_autostart(void);

/* gui */
int  gui_init(const struct boot_info *bi);
void gui_render(void);
void gui_tick(void);
void gui_key(int c);
void gui_mouse(int dx, int dy, int btn);
void gui_cursor(int *x, int *y);
void gui_open_editor(const char *path);      /* opens/creates a text editor window */
int  gui_set_scale(int n);                 /* 1..3, -1 if impossible */
int  gui_scale(void);
void fbcon_init(const struct boot_info *bi);
void fbcon_putc(char c);
void fbcon_color(u32 rgb);
#endif
