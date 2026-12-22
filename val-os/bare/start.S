    .section .text.boot
    .code64
    .global _start
    .extern boot_main
    .extern __bss_start
    .extern __bss_end
_start:
    lea     __bss_start(%rip), %rdi
    lea     __bss_end(%rip), %rcx
    sub     %rdi, %rcx
    xor     %eax, %eax
    rep     stosb
    call    boot_main
1:
    hlt
    jmp     1b

    .global boot_jump
    .type boot_jump,@function
boot_jump:
    mov     %rdi, %rsp
    jmp     *%rsi
    .size boot_jump, .-boot_jump
