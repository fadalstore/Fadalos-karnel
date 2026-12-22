/* FadalOS UEFI loader: loads \fadalos.elf, sets up GOP + heap, exits boot services, jumps to kernel. */
#include "efi.h"
#include <fadal/bootinfo.h>

#define LOAD_ADDR_PAGES_MAX 0x4000          /* 64 MB kernel image limit */
static EFI_SYSTEM_TABLE *ST; static EFI_BOOT_SERVICES *BS;
static struct boot_info bi;
static u8 memmap[48 * 1024];

void *memset(void *d, int c, unsigned long long n){ volatile u8 *p = d; while(n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long long n){ volatile u8 *a = d; const u8 *b = s; while(n--) *a++ = *b++; return d; }

static void print(const char *s){
    CHAR16 b[3];
    for(; *s; s++){
        if(*s == '\n'){ b[0] = '\r'; b[1] = 0; ST->ConOut->OutputString(ST->ConOut, b); }
        b[0] = (u8)*s; b[1] = 0; ST->ConOut->OutputString(ST->ConOut, b);
    }
}
static void hex(u64 v){
    char b[19] = "0x................"; b[18] = 0;
    for(int i = 0; i < 16; i++) b[2 + i] = "0123456789ABCDEF"[(v >> (60 - 4*i)) & 15];
    print(b);
}
static EFI_STATUS fail(const char *msg, EFI_STATUS st){
    print("\nFadalOS loader: "); print(msg); print(" status="); hex(st); print("\n");
    BS->Stall(8000000);
    return st;
}

struct Ehdr { u8 id[16]; u16 type, machine; u32 ver; u64 entry, phoff, shoff; u32 flags; u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx; };
struct Phdr { u32 type, flags; u64 off, vaddr, paddr, filesz, memsz, align; };

static GOP *pick_gop(void){
    static EFI_GUID gg = { 0x9042a9de, 0x23dc, 0x4a38, { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } };
    GOP *g = 0;
    if(BS->LocateProtocol(&gg, 0, (void **)&g) != 0 || !g) return 0;
    u32 best = 0xFFFFFFFFu, bscore = 0;
    for(u32 i = 0; i < g->Mode->MaxMode; i++){
        UINTN sz; GOP_INFO *in;
        if(g->QueryMode(g, i, &sz, &in) != 0 || in->PixelFormat > 1) continue;
        u32 sc = (in->Hres == 1280 && in->Vres == 800) ? 4 : (in->Hres == 1280 && in->Vres == 720) ? 3 :
                 (in->Hres == 1024 && in->Vres == 768) ? 2 : 0;
        if(sc > bscore){ bscore = sc; best = i; }
    }
    if(best != 0xFFFFFFFFu && best != g->Mode->Mode) g->SetMode(g, best);
    return g;
}

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st){
    static EFI_GUID gli = { 0x5B1B31A1, 0x9562, 0x11d2, { 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } };
    static EFI_GUID gfs = { 0x964E5B22, 0x6459, 0x11D2, { 0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } };
    ST = st; BS = st->BootServices;
    BS->SetWatchdogTimer(0, 0, 0, 0);
    ST->ConOut->ClearScreen(ST->ConOut);
    print("FadalOS loader\n");

    /* 1. read \fadalos.elf from the boot volume */
    EFI_LOADED_IMAGE *li; EFI_SFS *fs; EFI_FILE *root, *f; EFI_STATUS s;
    if((s = BS->HandleProtocol(image, &gli, (void **)&li)) != 0) return fail("loaded-image protocol", s);
    if((s = BS->HandleProtocol(li->DeviceHandle, &gfs, (void **)&fs)) != 0) return fail("no filesystem on boot device", s);
    if((s = fs->OpenVolume(fs, &root)) != 0) return fail("open volume", s);
    if((s = root->Open(root, &f, L"\\fadalos.elf", 1, 0)) != 0) return fail("cannot open \\fadalos.elf", s);
    UINTN fsz = 8u << 20; u8 *file;
    if((s = BS->AllocatePool(2, fsz, (void **)&file)) != 0) return fail("alloc file buffer", s);
    if((s = f->Read(f, &fsz, file)) != 0) return fail("read kernel", s);
    f->Close(f);
    print("kernel read, bytes="); hex(fsz); print("\n");

    /* 2. map ELF segments at their physical addresses */
    struct Ehdr *eh = (struct Ehdr *)file;
    if(eh->id[0] != 0x7F || eh->id[1] != 'E' || eh->id[2] != 'L' || eh->id[3] != 'F' || eh->machine != 62) return fail("not an x86_64 ELF", 1);
    struct Phdr *ph = (struct Phdr *)(file + eh->phoff);
    u64 lo = ~0ull, hi = 0;
    for(int i = 0; i < eh->phnum; i++) if(ph[i].type == 1){
        if(ph[i].paddr < lo) lo = ph[i].paddr;
        if(ph[i].paddr + ph[i].memsz > hi) hi = ph[i].paddr + ph[i].memsz;
    }
    if(lo == ~0ull) return fail("no loadable segments", 2);
    lo &= ~0xFFFull; hi = (hi + 0xFFF) & ~0xFFFull;
    u64 addr = lo;
    if((s = BS->AllocatePages(2, 1, (hi - lo) >> 12, &addr)   /* LoaderCode: stays executable under NX policy */) != 0){ print("need free RAM at "); hex(lo); print("\n"); return fail("cannot place kernel", s); }
    memset((void *)lo, 0, hi - lo);
    for(int i = 0; i < eh->phnum; i++) if(ph[i].type == 1) memcpy((void *)ph[i].paddr, file + ph[i].off, ph[i].filesz);
    void (__attribute__((sysv_abi)) *entry)(struct boot_info *) = (void (__attribute__((sysv_abi)) *)(struct boot_info *))eh->entry;

    /* 3. graphics */
    GOP *g = pick_gop();
    bi.magic = BOOTINFO_MAGIC;
    if(g && g->Mode->Info->PixelFormat <= 1){
        bi.fb_base = g->Mode->FrameBufferBase; bi.fb_width = g->Mode->Info->Hres; bi.fb_height = g->Mode->Info->Vres;
        bi.fb_pitch_px = g->Mode->Info->PixelsPerScanLine; bi.fb_bgr = g->Mode->Info->PixelFormat == 1;
        print("screen "); hex(bi.fb_width); print(" x "); hex(bi.fb_height); print("\n");
    } else print("warning: no linear framebuffer\n");

    /* 4. heap: try 256, 128, 64 MB */
    static const u64 sizes[] = { 256, 128, 64 };
    for(int i = 0; i < 3 && !bi.heap_base; i++){
        u64 a = 0;
        if(BS->AllocatePages(0, 2, (sizes[i] << 20) >> 12, &a) == 0){ bi.heap_base = a; bi.heap_size = sizes[i] << 20; }
    }
    if(!bi.heap_base) return fail("cannot allocate heap", 3);

    /* 5. leave firmware */
    UINTN size, key, dsz; u32 dver;
    for(int tries = 0; tries < 4; tries++){
        size = sizeof memmap;
        if((s = BS->GetMemoryMap(&size, memmap, &key, &dsz, &dver)) != 0) return fail("memory map", s);
        if(BS->ExitBootServices(image, key) == 0){ entry(&bi); for(;;) ; }
    }
    return fail("exit boot services", 4);
}
