    .section .text.wave_native,"ax",@progbits
    .code64
    .macro wave_entry name, image
    .globl \name
    .type \name,@function
\name:
    mov     8(%rsp), %r10
    push    %rbx
    sub     $8, %rsp
    push    %r10
    push    %r9
    push    %r8
    push    %rcx
    push    %rdx
    push    %rsi
    push    %rdi
    lea     \image(%rip), %rax
    movzwl  6(%rax), %r11d
    add     %r11, %rax
    call    *%rax
    add     $64, %rsp
    pop     %rbx
    ret
    .size \name, .-\name
    .endm

    wave_entry gpu_wave_cpu, .Lwave_gpu_image
    wave_entry gpu_wave_transport, .Lwave_transport_image
    wave_entry ksvc_wave_abi, .Lwave_ksvc_image
    wave_entry mmu_wave_abi, .Lwave_mmu_image
    wave_entry irq_wave_abi, .Lwave_irq_image
    wave_entry ata_wave_abi, .Lwave_ata_image
    wave_entry ps2_wave_abi, .Lwave_ps2_image
    wave_entry blk_wave_abi, .Lwave_blk_image

    .macro mmu_entry name, op
    .globl \name
    .type \name,@function
\name:
    mov     %rsi, %rcx
    mov     %rdi, %rdx
    lea     .Lwave_mmu_state(%rip), %rsi
    mov     $\op, %edi
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    push    $0
    call    mmu_wave_abi
    add     $8, %rsp
    ret
    .size \name, .-\name
    .endm

    mmu_entry mmu_init, 0
    mmu_entry mmu_map_os, 1
    mmu_entry mmu_map_proc, 2
    mmu_entry mmu_pages_used, 3
    mmu_entry mmu_user_stack_phys, 4
    mmu_entry mmu_ap_cr3, 5
    mmu_entry mmu_ap_prepare, 6
    mmu_entry mmu_ap_enter, 7
    mmu_entry mmu_map, 8

    .macro ps2_entry name, op
    .globl \name
    .type \name,@function
\name:
    mov     %rdi, %rdx
    lea     .Lwave_ps2_state(%rip), %rsi
    mov     $\op, %edi
    xor     %ecx, %ecx
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    push    $0
    call    ps2_wave_abi
    add     $8, %rsp
    ret
    .size \name, .-\name
    .endm

    ps2_entry ps2_init, 0
    ps2_entry ps2_irq, 1
    ps2_entry cpu_desk_pump, 2
    ps2_entry cpu_kbd_push, 3
    ps2_entry cpu_kbd_get, 4

    .macro blk_entry name, op
    .globl \name
    .type \name,@function
\name:
    mov     %rdx, %r8
    mov     %esi, %ecx
    mov     %edi, %edx
    lea     .Lwave_blk_state(%rip), %rsi
    mov     $\op, %edi
    lea     mmu_map(%rip), %r9
    push    $0
    call    blk_wave_abi
    add     $8, %rsp
    ret
    .size \name, .-\name
    .endm

    blk_entry blk_probe, 0
    blk_entry blk_rw, 1
    blk_entry blk_scan, 2
    blk_entry blk_rw_ahci, 3
    blk_entry blk_rw_nvme, 4

    .p2align 4
.Lwave_gpu_image:
#include "../out/gpu_cpu.inc"
    .p2align 4
.Lwave_transport_image:
#include "../out/gpu_transport.inc"
    .p2align 4
.Lwave_ksvc_image:
#include "../out/ksvc_abi.inc"
    .p2align 4
.Lwave_mmu_image:
#include "../out/mmu_core.inc"
    .p2align 4
.Lwave_irq_image:
#include "../out/irq_core.inc"
    .p2align 4
.Lwave_ata_image:
#include "../out/ata_core.inc"
    .p2align 4
.Lwave_ps2_image:
#include "../out/ps2_core.inc"
    .p2align 4
.Lwave_blk_image:
#include "../out/blk_core.inc"

    .section .bss.wave_native,"aw",@nobits
    .p2align 3
.Lwave_mmu_state:
    .zero 80
.Lwave_ps2_state:
    .zero 248
.Lwave_blk_state:
    .zero 96
