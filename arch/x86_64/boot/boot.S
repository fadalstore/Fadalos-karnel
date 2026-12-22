/* Entry point. Assumes the loader already put the CPU in long mode. */
    .section .text.boot, "ax"
    .global _start
_start:
    cli
    lea stack_top(%rip), %rsp
    xor %ebp, %ebp
    call kmain
1:  hlt
    jmp 1b

    .section .bss
    .align 16
stack_bottom:
    .skip 65536
stack_top:

    .section .note.GNU-stack,"",@progbits
