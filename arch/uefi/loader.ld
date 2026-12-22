ENTRY(efi_main)
SECTIONS {
  . = 0x1000;
  .text   : { *(.text*) }
  .rodata : { *(.rodata*) *(.rdata*) }
  .data   : { *(.data*) }
  __flat_end = .;
  .bss    : { *(.bss*) *(COMMON) }
  . = ALIGN(16);
  __image_end = .;
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.got*) *(.plt*) *(.rela*) *(.dynamic) }
}
