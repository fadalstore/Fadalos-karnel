ENTRY(_start)
SECTIONS {
  . = 0x4000000;                     /* 64 MB: allocated by the UEFI loader */
  __kstart = .;
  .text   : ALIGN(4K) { *(.text.boot) *(.text*) }
  .rodata : ALIGN(4K) { *(.rodata*) }
  .data   : ALIGN(4K) { *(.data*) }
  .bss    : ALIGN(4K) { *(.bss*) *(COMMON) }
  __kend = .;
}
