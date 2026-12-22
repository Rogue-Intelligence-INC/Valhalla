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
    wave_entry cpu_wave_abi, .Lwave_cpu_image
    wave_entry smp_wave_abi, .Lwave_smp_image
    wave_entry irq_wave_abi, .Lwave_irq_image
    wave_entry ata_wave_abi, .Lwave_ata_image
    wave_entry ps2_wave_abi, .Lwave_ps2_image
    wave_entry blk_wave_abi, .Lwave_blk_image
    wave_entry tile_wave_abi, .Lwave_tile_image
    wave_entry fate_wave_abi, .Lwave_fate_image
    wave_entry fd_wave_abi, .Lwave_fd_image
    wave_entry boot_wave_abi, .Lwave_boot_image
    wave_entry proc_wave_abi, .Lwave_proc_image
    wave_entry sys_wave_abi, .Lwave_sys_image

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

    .macro cpu_simple name, op
    .globl \name
    .type \name,@function
\name:
    lea     .Lwave_cpu_state(%rip), %rsi
    mov     $\op, %edi
    xor     %edx, %edx
    xor     %ecx, %ecx
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    push    $0
    call    cpu_wave_abi
    add     $8, %rsp
    ret
    .size \name, .-\name
    .endm

    .globl cpu_init
    .type cpu_init,@function
cpu_init:
    lea     .Lwave_cpu_callbacks(%rip), %rax
    movq    %rax, .Lwave_cpu_state+8(%rip)
    lea     .Lwave_isr_tab(%rip), %rdx
    lea     .Lwave_cpu_state(%rip), %rsi
    xor     %edi, %edi
    xor     %ecx, %ecx
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    push    $0
    call    cpu_wave_abi
    add     $8, %rsp
    ret
    .size cpu_init, .-cpu_init

    .globl irq_dispatch
    .type irq_dispatch,@function
irq_dispatch:
    mov     %rdx, %r8
    mov     %rsi, %rcx
    mov     %rdi, %rdx
    lea     .Lwave_cpu_state(%rip), %rsi
    mov     $5, %edi
    xor     %r9d, %r9d
    push    $0
    call    cpu_wave_abi
    add     $8, %rsp
    ret
    .size irq_dispatch, .-irq_dispatch

    .globl cpu_tables
    .type cpu_tables,@function
cpu_tables:
    mov     %rcx, %r9
    mov     %rdx, %r8
    mov     %rsi, %rcx
    mov     %rdi, %rdx
    lea     .Lwave_cpu_state(%rip), %rsi
    mov     $1, %edi
    push    $0
    call    cpu_wave_abi
    add     $8, %rsp
    ret
    .size cpu_tables, .-cpu_tables

    .macro cpu_core_arg name, op
    .globl \name
    .type \name,@function
\name:
    mov     %rdi, %rdx
    lea     .Lwave_cpu_state(%rip), %rsi
    mov     $\op, %edi
    xor     %ecx, %ecx
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    push    $0
    call    cpu_wave_abi
    add     $8, %rsp
    ret
    .size \name, .-\name
    .endm

    .globl cpu_ap_tss
    .type cpu_ap_tss,@function
cpu_ap_tss:
    mov     %rcx, %r9
    mov     %rdx, %r8
    mov     %rsi, %rcx
    mov     %rdi, %rdx
    lea     .Lwave_cpu_state(%rip), %rsi
    mov     $2, %edi
    push    $0
    call    cpu_wave_abi
    add     $8, %rsp
    ret
    .size cpu_ap_tss, .-cpu_ap_tss
    cpu_core_arg cpu_ap_ltr, 3
    cpu_simple  cpu_ap_load, 4
    cpu_simple  cpu_ticks, 7
    cpu_simple  cpu_halt, 8
    cpu_simple  cpu_reboot, 9
    cpu_core_arg cpu_syscall_setup, 10
    cpu_core_arg cpu_prepare_processors, 11

    .macro smp_simple name, op
    .globl \name
    .type \name,@function
\name:
    lea     wave_smp_state(%rip), %rsi
    mov     $\op, %edi
    xor     %edx, %edx
    xor     %ecx, %ecx
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    push    $0
    call    smp_wave_abi
    add     $8, %rsp
    ret
    .size \name, .-\name
    .endm

    .macro smp_arg1 name, op
    .globl \name
    .type \name,@function
\name:
    mov     %rdi, %rdx
    lea     wave_smp_state(%rip), %rsi
    mov     $\op, %edi
    xor     %ecx, %ecx
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    push    $0
    call    smp_wave_abi
    add     $8, %rsp
    ret
    .size \name, .-\name
    .endm

    .macro smp_arg2 name, op
    .globl \name
    .type \name,@function
\name:
    mov     %rsi, %rcx
    mov     %rdi, %rdx
    lea     wave_smp_state(%rip), %rsi
    mov     $\op, %edi
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    push    $0
    call    smp_wave_abi
    add     $8, %rsp
    ret
    .size \name, .-\name
    .endm

    smp_simple smp_cpu, 0
    smp_simple kern_lock, 1
    smp_simple kern_unlock, 2
    smp_simple kern_release_all, 3
    smp_simple kern_depth, 4
    smp_simple kern_held_by_ap, 5
    smp_arg1   smp_core_free, 6
    smp_arg2   smp_assign, 7
    smp_arg1   smp_release, 8
    smp_arg1   proc_ap_slot, 9
    smp_arg1   smp_start, 10
    smp_arg1   smp_fresh, 13
    smp_arg2   smp_fresh_set, 14
    smp_arg1   smp_sys_regs_ptr, 15
    smp_arg1   smp_ap_tick, 16
    smp_simple smp_ap_fault, 17
    smp_simple smp_on_ap, 18
    smp_simple smp_apic_id, 19
    smp_simple smp_enable_x2apic, 22

    .globl smp_prepare
    .type smp_prepare,@function
smp_prepare:
    lea     smp_tramp_start(%rip), %rdx
    lea     smp_tramp_end(%rip), %rcx
    sub     %rdx, %rcx
    lea     smp_tramp_pm(%rip), %r8
    lea     smp_tramp_lm(%rip), %r9
    lea     .Lwave_smp_runtime(%rip), %rax
    push    %rax
    lea     wave_smp_state(%rip), %rsi
    mov     $20, %edi
    call    smp_wave_abi
    add     $8, %rsp
    ret
    .size smp_prepare, .-smp_prepare

    .p2align 4
.Lwave_isr_tab:
    .quad isr0,  isr1,  isr2,  isr3,  isr4,  isr5,  isr6,  isr7
    .quad isr8,  isr9,  isr10, isr11, isr12, isr13, isr14, isr15
    .quad isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
    .quad isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31
    .quad isr32, isr33, isr34, isr35, isr36, isr37, isr38, isr39
    .quad isr40, isr41, isr42, isr43, isr44, isr45, isr46, isr47
    .quad isr48, isr49

    .p2align 3
.Lwave_cpu_callbacks:
    .quad proc_on_fault, input_tick, cpu_desk_pump, ps2_irq
    .quad time_refresh, watch_tick, proc_on_tick, smp_ap_tick
    .quad resume_parent_now, smp_on_ap, smp_ap_fault, crash_note
    .quad ps2_init
    .quad table_arena_alloc
    .quad table_arena_free

    .p2align 3
.Lwave_smp_runtime:
    .quad proc_ap_state
    .quad proc_ap_run
    .quad proc_ap_save_frame
    .quad proc_ap_fault_done
    .quad proc_ap_syscall_enter
    .quad proc_ap_syscall_leave
    .quad proc_ap_exited
    .quad syscall_dispatch
    .quad cpu_ap_load
    .quad cpu_ap_ltr
    .quad mmu_ap_prepare
    .quad mmu_ap_enter
    .quad mmu_ap_cr3
    .quad mmu_map_os
    .quad cpu_tables
    .quad time_refresh
    .quad ap_syscall_entry
    .quad smp_ap_entry
    .quad cpu_ap_tss
    .quad ap_park_land
    .quad syscall_entry
    .quad cpu_prepare_processors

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
.Lwave_cpu_image:
#include "../out/cpu_core.inc"
    .p2align 4
.Lwave_smp_image:
#include "../out/smp_core.inc"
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
    .p2align 4
.Lwave_tile_image:
#include "../out/tile_core.inc"
    .p2align 4
.Lwave_fate_image:
#include "../out/fate_core.inc"
    .p2align 4
.Lwave_fd_image:
#include "../out/fd_core.inc"
    .p2align 4
.Lwave_boot_image:
#include "../out/boot_core.inc"
    .p2align 4
.Lwave_proc_image:
#include "../out/proc_core.inc"
    .p2align 4
.Lwave_sys_image:
#include "../out/sys_core.inc"

    .section .bss.wave_native,"aw",@nobits
    .p2align 3
.Lwave_cpu_state:
    /* BSP descriptors/stacks plus the dynamic AP GDT metadata. */
    .zero 16688
    .globl wave_smp_state
wave_smp_state:
    /* Includes the +1472 x2APIC request flag and keeps the next state aligned. */
    .zero 1488
.Lwave_mmu_state:
    .zero 80
.Lwave_ps2_state:
    .zero 248
.Lwave_blk_state:
    .zero 96
