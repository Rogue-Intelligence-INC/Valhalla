/* AP trampoline. Copied to 0x7000. Absolute addresses match that page. */

    .section .tramp,"ax"
    .code16
    .global smp_tramp_start
    .global smp_tramp_end
    .global smp_tramp_pm
    .global smp_tramp_lm
smp_tramp_start:
    cli
    xorw    %ax, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    lgdt    0x7F00
    movl    %cr0, %eax
    orb     $1, %al
    movl    %eax, %cr0
    ljmpl   $0x08, $0x7000
smp_tramp_pm:
    .code32
    movw    $0x10, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    movl    %cr4, %eax
    orl     $0x20, %eax
    movl    %eax, %cr4
    movl    0x7F10, %eax
    movl    %eax, %cr3
    movl    $0xC0000080, %ecx
    rdmsr
    orl     $0x100, %eax
    wrmsr
    movl    %cr0, %eax
    orl     $0x80000000, %eax
    movl    %eax, %cr0
    ljmpl   $0x18, $0x7000
smp_tramp_lm:
    .code64
    movw    $0x20, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    lgdt    0x7F18
    lidt    0x7F28
    movq    0x7F38, %rsp
    movq    0x7F40, %rax
    call    *%rax
1:
    hlt
    jmp     1b
smp_tramp_end:
