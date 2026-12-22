#ifndef FADAL_EFI_H
#define FADAL_EFI_H
/* Minimal UEFI definitions (own, subset). Built with mingw: its default ABI == EFI ABI. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef long long s64;
typedef u64 UINTN; typedef u64 EFI_STATUS; typedef void *EFI_HANDLE; typedef u16 CHAR16;
#define EFI_ERR(s) (((s64)(s)) < 0)
typedef struct { u32 a; u16 b, c; u8 d[8]; } EFI_GUID;
typedef struct { u64 Signature; u32 Revision, HeaderSize, CRC32, Reserved; } EFI_TABLE_HEADER;

typedef struct EFI_TEXT_OUT {
    void *Reset;
    EFI_STATUS (*OutputString)(struct EFI_TEXT_OUT *, CHAR16 *);
    void *TestString, *QueryMode, *SetMode, *SetAttribute;
    EFI_STATUS (*ClearScreen)(struct EFI_TEXT_OUT *);
} EFI_TEXT_OUT;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL, *RestoreTPL;
    EFI_STATUS (*AllocatePages)(u32 Type, u32 MemType, UINTN Pages, u64 *Addr);
    void *FreePages;
    EFI_STATUS (*GetMemoryMap)(UINTN *Size, void *Map, UINTN *Key, UINTN *DescSize, u32 *DescVer);
    EFI_STATUS (*AllocatePool)(u32 MemType, UINTN Size, void **Buf);
    EFI_STATUS (*FreePool)(void *Buf);
    void *CreateEvent, *SetTimer, *WaitForEvent, *SignalEvent, *CloseEvent, *CheckEvent;
    void *InstallProtocolInterface, *ReinstallProtocolInterface, *UninstallProtocolInterface;
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE, EFI_GUID *, void **);
    void *Reserved, *RegisterProtocolNotify, *LocateHandle, *LocateDevicePath, *InstallConfigurationTable;
    void *LoadImage, *StartImage, *Exit, *UnloadImage;
    EFI_STATUS (*ExitBootServices)(EFI_HANDLE, UINTN MapKey);
    void *GetNextMonotonicCount;
    EFI_STATUS (*Stall)(UINTN Microseconds);
    EFI_STATUS (*SetWatchdogTimer)(UINTN Timeout, u64 Code, UINTN DataSize, CHAR16 *Data);
    void *ConnectController, *DisconnectController, *OpenProtocol, *CloseProtocol, *OpenProtocolInformation;
    void *ProtocolsPerHandle, *LocateHandleBuffer;
    EFI_STATUS (*LocateProtocol)(EFI_GUID *, void *Registration, void **Interface);
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor; u32 FirmwareRevision;
    EFI_HANDLE ConsoleInHandle; void *ConIn;
    EFI_HANDLE ConsoleOutHandle; EFI_TEXT_OUT *ConOut;
    EFI_HANDLE StandardErrorHandle; EFI_TEXT_OUT *StdErr;
    void *RuntimeServices; EFI_BOOT_SERVICES *BootServices;
    UINTN NumberOfTableEntries; void *ConfigurationTable;
} EFI_SYSTEM_TABLE;

typedef struct { u32 Revision; EFI_HANDLE ParentHandle; EFI_SYSTEM_TABLE *SystemTable; EFI_HANDLE DeviceHandle; } EFI_LOADED_IMAGE;

typedef struct EFI_FILE {
    u64 Revision;
    EFI_STATUS (*Open)(struct EFI_FILE *, struct EFI_FILE **, CHAR16 *, u64 Mode, u64 Attr);
    EFI_STATUS (*Close)(struct EFI_FILE *);
    void *Delete;
    EFI_STATUS (*Read)(struct EFI_FILE *, UINTN *Size, void *Buf);
} EFI_FILE;
typedef struct EFI_SFS { u64 Revision; EFI_STATUS (*OpenVolume)(struct EFI_SFS *, EFI_FILE **); } EFI_SFS;

typedef struct { u32 Version, Hres, Vres, PixelFormat, RMask, GMask, BMask, RsvMask, PixelsPerScanLine; } GOP_INFO;
typedef struct { u32 MaxMode, Mode; GOP_INFO *Info; UINTN SizeOfInfo; u64 FrameBufferBase; UINTN FrameBufferSize; } GOP_MODE;
typedef struct GOP {
    EFI_STATUS (*QueryMode)(struct GOP *, u32, UINTN *, GOP_INFO **);
    EFI_STATUS (*SetMode)(struct GOP *, u32);
    void *Blt; GOP_MODE *Mode;
} GOP;

typedef struct { u32 Type, Pad; u64 PhysicalStart, VirtualStart, NumberOfPages, Attribute; } EFI_MEMORY_DESCRIPTOR;
#endif
