#include "dynamic_frames.S"
    /* X86-64 context transitions for syscalls and Wave service packs. */
    .section .text.sys_asm,"ax",@progbits
    .code64

    .globl ksvc_enter
    .type ksvc_enter,@function
ksvc_enter:
    movq %rbx, ksvc_saved_regs+0(%rip)
    movq %rbp, ksvc_saved_regs+8(%rip)
    movq %r12, ksvc_saved_regs+16(%rip)
    movq %r13, ksvc_saved_regs+24(%rip)
    movq %r14, ksvc_saved_regs+32(%rip)
    movq %r15, ksvc_saved_regs+40(%rip)
    movq %rsp, ksvc_ret_rsp(%rip)
    leaq ksvc_wave_stack+16384(%rip), %rsp
    movq $1, (%rsp)
    movq $0x600000, 8(%rsp)
    movq $0, 16(%rsp)
    mov ksvc_entry(%rip), %eax
    add $0x401000, %rax
    jmp *%rax
    .size ksvc_enter, .-ksvc_enter

    .globl ksvc_leave
    .type ksvc_leave,@function
ksvc_leave:
    movq ksvc_saved_regs+0(%rip), %rbx
    movq ksvc_saved_regs+8(%rip), %rbp
    movq ksvc_saved_regs+16(%rip), %r12
    movq ksvc_saved_regs+24(%rip), %r13
    movq ksvc_saved_regs+32(%rip), %r14
    movq ksvc_saved_regs+40(%rip), %r15
    movq ksvc_ret_rsp(%rip), %rsp
    ret
    .size ksvc_leave, .-ksvc_leave

    .globl vfs_enter
    .type vfs_enter,@function
vfs_enter:
    movq %rbx, vfs_saved_regs+0(%rip)
    movq %rbp, vfs_saved_regs+8(%rip)
    movq %r12, vfs_saved_regs+16(%rip)
    movq %r13, vfs_saved_regs+24(%rip)
    movq %r14, vfs_saved_regs+32(%rip)
    movq %r15, vfs_saved_regs+40(%rip)
    movq %rsp, vfs_ret_rsp(%rip)
    leaq vfs_wave_stack+16384(%rip), %rsp
    movq $1, (%rsp)
    movq $0x600000, 8(%rsp)
    movq $0, 16(%rsp)
    mov vfs_entry(%rip), %eax
    add $0x401000, %rax
    jmp *%rax
    .size vfs_enter, .-vfs_enter

    .globl vfs_leave
    .type vfs_leave,@function
vfs_leave:
    movq vfs_saved_regs+0(%rip), %rbx
    movq vfs_saved_regs+8(%rip), %rbp
    movq vfs_saved_regs+16(%rip), %r12
    movq vfs_saved_regs+24(%rip), %r13
    movq vfs_saved_regs+32(%rip), %r14
    movq vfs_saved_regs+40(%rip), %r15
    movq vfs_ret_rsp(%rip), %rsp
    ret
    .size vfs_leave, .-vfs_leave

    .globl nsvc_enter
    .type nsvc_enter,@function
nsvc_enter:
    movq %rbx, nsvc_saved_regs+0(%rip)
    movq %rbp, nsvc_saved_regs+8(%rip)
    movq %r12, nsvc_saved_regs+16(%rip)
    movq %r13, nsvc_saved_regs+24(%rip)
    movq %r14, nsvc_saved_regs+32(%rip)
    movq %r15, nsvc_saved_regs+40(%rip)
    movq %rsp, nsvc_ret_rsp(%rip)
    leaq nsvc_wave_stack+16384(%rip), %rsp
    movq $1, (%rsp)
    movq $0x600000, 8(%rsp)
    movq $0, 16(%rsp)
    mov nsvc_entry(%rip), %eax
    add $0x401000, %rax
    jmp *%rax
    .size nsvc_enter, .-nsvc_enter

    .globl nsvc_leave
    .type nsvc_leave,@function
nsvc_leave:
    movq nsvc_saved_regs+0(%rip), %rbx
    movq nsvc_saved_regs+8(%rip), %rbp
    movq nsvc_saved_regs+16(%rip), %r12
    movq nsvc_saved_regs+24(%rip), %r13
    movq nsvc_saved_regs+32(%rip), %r14
    movq nsvc_saved_regs+40(%rip), %r15
    movq nsvc_ret_rsp(%rip), %rsp
    ret
    .size nsvc_leave, .-nsvc_leave

    .globl psvc_enter
    .type psvc_enter,@function
psvc_enter:
    movq %rbx, psvc_saved_regs+0(%rip)
    movq %rbp, psvc_saved_regs+8(%rip)
    movq %r12, psvc_saved_regs+16(%rip)
    movq %r13, psvc_saved_regs+24(%rip)
    movq %r14, psvc_saved_regs+32(%rip)
    movq %r15, psvc_saved_regs+40(%rip)
    movq %rsp, psvc_ret_rsp(%rip)
    leaq psvc_wave_stack+16384(%rip), %rsp
    movq $1, (%rsp)
    movq $0x600000, 8(%rsp)
    movq $0, 16(%rsp)
    mov psvc_entry(%rip), %eax
    add $0x401000, %rax
    jmp *%rax
    .size psvc_enter, .-psvc_enter

    .globl psvc_leave
    .type psvc_leave,@function
psvc_leave:
    movq psvc_saved_regs+0(%rip), %rbx
    movq psvc_saved_regs+8(%rip), %rbp
    movq psvc_saved_regs+16(%rip), %r12
    movq psvc_saved_regs+24(%rip), %r13
    movq psvc_saved_regs+32(%rip), %r14
    movq psvc_saved_regs+40(%rip), %r15
    movq psvc_ret_rsp(%rip), %rsp
    ret
    .size psvc_leave, .-psvc_leave

    .globl syscall_entry
    .type syscall_entry,@function
syscall_entry:
    cmpl $0, g_ring3(%rip)
    jne 6f
    STORE_FRAME cur_regs, 0, %rax
    STORE_FRAME cur_regs, 8, %rbx
    STORE_FRAME cur_regs, 16, %rcx
    STORE_FRAME cur_regs, 24, %rdx
    STORE_FRAME cur_regs, 32, %rsi
    STORE_FRAME cur_regs, 40, %rdi
    STORE_FRAME cur_regs, 48, %rbp
    STORE_FRAME_RSP cur_regs, 56
    STORE_FRAME cur_regs, 64, %r8
    STORE_FRAME cur_regs, 72, %r9
    STORE_FRAME_R10 cur_regs, 80
    STORE_FRAME cur_regs, 88, %r11
    STORE_FRAME cur_regs, 96, %r12
    STORE_FRAME cur_regs, 104, %r13
    STORE_FRAME cur_regs, 112, %r14
    STORE_FRAME cur_regs, 120, %r15
    jmp 5f
6:
    STORE_FRAME child_sys_regs, 0, %rax
    STORE_FRAME child_sys_regs, 8, %rbx
    STORE_FRAME child_sys_regs, 16, %rcx
    STORE_FRAME child_sys_regs, 24, %rdx
    STORE_FRAME child_sys_regs, 32, %rsi
    STORE_FRAME child_sys_regs, 40, %rdi
    STORE_FRAME child_sys_regs, 48, %rbp
    STORE_FRAME_RSP child_sys_regs, 56
    STORE_FRAME child_sys_regs, 64, %r8
    STORE_FRAME child_sys_regs, 72, %r9
    STORE_FRAME_R10 child_sys_regs, 80
    STORE_FRAME child_sys_regs, 88, %r11
    STORE_FRAME child_sys_regs, 96, %r12
    STORE_FRAME child_sys_regs, 104, %r13
    STORE_FRAME child_sys_regs, 112, %r14
    STORE_FRAME child_sys_regs, 120, %r15
5:
    cmpl $0, g_in_vfs(%rip)
    jne 4f
    cmpl $0, g_in_ksvc(%rip)
    jne 8f
    cmpl $0, g_in_nsvc(%rip)
    jne 10f
    cmpl $0, g_in_psvc(%rip)
    jne 11f
    cmpl $0, g_ring3(%rip)
    jne 7f
    leaq syscall_stack+16384(%rip), %rsp
    jmp 9f
7:
    leaq proc_sys_stack+16384(%rip), %rsp
    jmp 9f
8:
    leaq ksvc_sys_stack+16384(%rip), %rsp
    jmp 9f
4:
    leaq vfs_sys_stack+16384(%rip), %rsp
    jmp 9f
10:
    leaq nsvc_sys_stack+16384(%rip), %rsp
    jmp 9f
11:
    leaq psvc_sys_stack+16384(%rip), %rsp
9:
    movq %rdx, %rcx
    movq %rsi, %rdx
    movq %rdi, %rsi
    movq %rax, %rdi
    call syscall_gate
    cmpl $0, g_resume_parent(%rip)
    jne 2f
    cmpl $0, g_ring3(%rip)
    jne 3f
    STORE_FRAME cur_regs, 0, %rax
    LOAD_FRAME cur_regs, 8, %rbx
    LOAD_FRAME cur_regs, 24, %rdx
    LOAD_FRAME cur_regs, 32, %rsi
    LOAD_FRAME cur_regs, 40, %rdi
    LOAD_FRAME cur_regs, 48, %rbp
    LOAD_FRAME cur_regs, 64, %r8
    LOAD_FRAME cur_regs, 72, %r9
    LOAD_FRAME cur_regs, 80, %r10
    LOAD_FRAME cur_regs, 96, %r12
    LOAD_FRAME cur_regs, 104, %r13
    LOAD_FRAME cur_regs, 112, %r14
    LOAD_FRAME cur_regs, 120, %r15
    LOAD_FRAME cur_regs, 0, %rax
    LOAD_FRAME_RSP cur_regs, 56
    LOAD_FRAME cur_regs, 88, %r11
    LOAD_FRAME cur_regs, 16, %rcx
    pushq %r11
    popfq
    jmp *%rcx
3:
    STORE_FRAME child_sys_regs, 0, %rax
    LOAD_FRAME child_sys_regs, 8, %rbx
    LOAD_FRAME child_sys_regs, 24, %rdx
    LOAD_FRAME child_sys_regs, 32, %rsi
    LOAD_FRAME child_sys_regs, 40, %rdi
    LOAD_FRAME child_sys_regs, 48, %rbp
    LOAD_FRAME child_sys_regs, 64, %r8
    LOAD_FRAME child_sys_regs, 72, %r9
    LOAD_FRAME child_sys_regs, 80, %r10
    LOAD_FRAME child_sys_regs, 96, %r12
    LOAD_FRAME child_sys_regs, 104, %r13
    LOAD_FRAME child_sys_regs, 112, %r14
    LOAD_FRAME child_sys_regs, 120, %r15
    movw $0x43, %ax
    movw %ax, %ds
    movw %ax, %es
    LOAD_FRAME child_sys_regs, 0, %rax
    pushq $0x43
    PUSH_FRAME child_sys_regs, 56
    PUSH_FRAME child_sys_regs, 88
    pushq $0x3B
    PUSH_FRAME child_sys_regs, 16
    LOAD_FRAME child_sys_regs, 16, %rcx
    LOAD_FRAME child_sys_regs, 88, %r11
    iretq
2:
    movl $0, g_resume_parent(%rip)
    movq g_child_rc(%rip), %rax
    STORE_FRAME parent_regs, 0, %rax
    LOAD_FRAME parent_regs, 8, %rbx
    LOAD_FRAME parent_regs, 24, %rdx
    LOAD_FRAME parent_regs, 32, %rsi
    LOAD_FRAME parent_regs, 40, %rdi
    LOAD_FRAME parent_regs, 48, %rbp
    LOAD_FRAME parent_regs, 64, %r8
    LOAD_FRAME parent_regs, 72, %r9
    LOAD_FRAME parent_regs, 80, %r10
    LOAD_FRAME parent_regs, 96, %r12
    LOAD_FRAME parent_regs, 104, %r13
    LOAD_FRAME parent_regs, 112, %r14
    LOAD_FRAME parent_regs, 120, %r15
    LOAD_FRAME parent_regs, 0, %rax
    LOAD_FRAME_RSP parent_regs, 56
    LOAD_FRAME parent_regs, 88, %r11
    LOAD_FRAME parent_regs, 16, %rcx
    pushq %r11
    popfq
    jmp *%rcx
    .size syscall_entry, .-syscall_entry
