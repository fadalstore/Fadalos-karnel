#include <fadal/kernel.h>
#include <fadal/arch.h>
#include <fadal/bootinfo.h>
#include <fadal/net.h>
#include <fadal/netstack.h>
#include <fadal/fs.h>
#include <fadal/ui.h>
#include <fadal/blk.h>
#include <fadal/crypto.h>

static void idle(void){ gui_tick(); }
static u32 dhcp_retry_last;

static void retry_dhcp(void){
    u32 now = time_ms();
    if(dhcp_retry_last && (u32)(now - dhcp_retry_last) < 30000u) return;
    dhcp_retry_last = now;
    if(net_present()) dhcp_start();
}

void kmain(struct boot_info *bi){
    serial_init();
    if(bi && bi->magic != BOOTINFO_MAGIC) bi = NULL;
    timer_init();
    if(bi && bi->heap_base) heap_init((void*)(usize)bi->heap_base, (usize)bi->heap_size);
    if(bi && bi->fb_base){ fbcon_init(bi); printk_hook = fbcon_putc; }
    printk("FadalOS 0.1 booting\n");
    arch_init();
    printk("cpu: gdt + idt ok\n");
    struct netdev *nd = net_probe_all();
    net_init(nd);
    if(nd){ printk("net: nic "); printk(nd->name); printk(" ready\n"); } else printk("net: no supported nic\n");
    tcp4_use_native();
    printk(virtio_rng_init() ? "rng: virtio-rng ready\n" : "rng: no virtio-rng (using CPU/timing entropy)\n");
    { u64 t = rtc_now(); entropy_add(&t, 8); }
    rfs_init();
    { int pr = persist_init(); printk(pr > 0 ? "disk: snapshot loaded\n" : pr == 0 ? "disk: blank, will initialise\n" : "disk: none (RAM only)\n"); }
    ps2_init();
    shell_init();
    if(gui_init(bi) == 0) printk_hook = NULL;
    else printk("gui: no framebuffer\n");
    net_idle = idle;
    gui_render();
    shell_autostart();
    for(;;){
        int sc;
        while((sc = serial_poll()) >= 0){
            if(sc == '\r') sc = '\n';
            shell_key(sc);
        }
        int k, dx, dy, bt;
        while((k = kbd_poll()) >= 0) gui_key(k);
        int ax = 0, ay = 0, ab = -1;
        while(mouse_poll(&dx, &dy, &bt)){
            if(ab >= 0 && bt != ab){ gui_mouse(ax, ay, ab); ax = ay = 0; }   /* keep click edges exact */
            ax += dx; ay += dy; ab = bt;
        }
        if(ab >= 0) gui_mouse(ax, ay, ab);
        net_poll();
        persist_tick();
        gui_tick();
        retry_dhcp();
        __asm__ volatile("pause");
    }
}
