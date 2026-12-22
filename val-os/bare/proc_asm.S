#include "dynamic_frames.S"
    /* Process context switches. Register-frame logic lives in val/proc_core.wave;
       these routines only move registers between the saved frames and the CPU. */

    .section .text.proc_asm,"ax",@progbits
    .code64

    .globl restore_child_now
    .type restore_child_now,@function
restore_child_now:
    movw $0x43, %ax
    movw %ax, %ds
    movw %ax, %es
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
    pushq $0x43
    pushq g_child_rsp(%rip)
    pushq g_child_rflags(%rip)
    pushq $0x3B
    pushq g_child_rip(%rip)
    LOAD_FRAME cur_regs, 16, %rcx
    LOAD_FRAME cur_regs, 88, %r11
    iretq
    .size restore_child_now, .-restore_child_now

    .globl idle_save
    .type idle_save,@function
idle_save:
    movq %rbx, idle_saved+0(%rip)
    movq %rbp, idle_saved+8(%rip)
    movq %r12, idle_saved+16(%rip)
    movq %r13, idle_saved+24(%rip)
    movq %r14, idle_saved+32(%rip)
    movq %r15, idle_saved+40(%rip)
    movq %rsp, idle_saved+48(%rip)
    xorl %eax, %eax
    ret
    .size idle_save, .-idle_save

    .globl idle_back
    .type idle_back,@function
idle_back:
    movq idle_saved+0(%rip), %rbx
    movq idle_saved+8(%rip), %rbp
    movq idle_saved+16(%rip), %r12
    movq idle_saved+24(%rip), %r13
    movq idle_saved+32(%rip), %r14
    movq idle_saved+40(%rip), %r15
    movq idle_saved+48(%rip), %rsp
    movl $1, %eax
    ret
    .size idle_back, .-idle_back

    .globl resume_parent_now
    .type resume_parent_now,@function
resume_parent_now:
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
    .size resume_parent_now, .-resume_parent_now

    .globl enter_user
    .type enter_user,@function
enter_user:
    movw $0x43, %ax
    movw %ax, %ds
    movw %ax, %es
    pushq $0x43
    pushq %rsi
    pushfq
    popq %rax
    orq $0x200, %rax
    pushq %rax
    pushq $0x3B
    pushq %rdi
    iretq
    .size enter_user, .-enter_user
