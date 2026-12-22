    /* AP register transitions. Each AP syscall uses its own GS record. */
    .section .text.ap_asm,"ax",@progbits
    .code64

    .macro ap_save_kernel_callee
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    .endm

    .globl ap_park_land
    .type ap_park_land,@function
ap_park_land:
    andq $-16, %rsp
    call smp_cpu
    mov wave_smp_state+176(%rip), %rcx
    mov (%rcx,%rax,8), %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
    .size ap_park_land, .-ap_park_land

    .globl ap_enter_user
    .type ap_enter_user,@function
ap_enter_user:
    ap_save_kernel_callee
    pushq %rdi
    pushq %rsi
    subq $8, %rsp
    call smp_cpu
    addq $8, %rsp
    mov wave_smp_state+176(%rip), %rcx
    lea 16(%rsp), %rdx
    mov %rdx, (%rcx,%rax,8)
    popq %rsi
    popq %rdi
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
    .size ap_enter_user, .-ap_enter_user

    .globl ap_resume_user
    .type ap_resume_user,@function
ap_resume_user:
    ap_save_kernel_callee
    pushq %rdi
    pushq %rsi
    pushq %rdx
    pushq %rcx
    subq $8, %rsp
    call smp_cpu
    addq $8, %rsp
    mov wave_smp_state+176(%rip), %rcx
    lea 32(%rsp), %rdx
    mov %rdx, (%rcx,%rax,8)
    popq %r10
    popq %r8
    popq %rsi
    popq %r9
    movw $0x43, %ax
    movw %ax, %ds
    movw %ax, %es
    pushq $0x43
    pushq %r8
    pushq %r10
    pushq $0x3B
    pushq %rsi
    /* r9 is the published child-syscall frame.  The C adapter has already
       quiesced Wave readers; bracket these direct frame loads as well. */
    lock incq table_reader_count(%rip)
    movq 0(%r9), %rax
    movq 8(%r9), %rbx
    movq 16(%r9), %rcx
    movq 24(%r9), %rdx
    movq 32(%r9), %rsi
    movq 40(%r9), %rdi
    movq 48(%r9), %rbp
    movq 64(%r9), %r8
    movq 80(%r9), %r10
    movq 88(%r9), %r11
    movq 96(%r9), %r12
    movq 104(%r9), %r13
    movq 112(%r9), %r14
    movq 120(%r9), %r15
    movq 72(%r9), %r9
    lock decq table_reader_count(%rip)
    iretq
    .size ap_resume_user, .-ap_resume_user

    .globl ap_syscall_entry
    .type ap_syscall_entry,@function
ap_syscall_entry:
    swapgs
    movq %rax, %gs:0
    movq %rbx, %gs:8
    movq %rcx, %gs:16
    movq %rdx, %gs:24
    movq %rsi, %gs:32
    movq %rdi, %gs:40
    movq %rbp, %gs:48
    movq %rsp, %gs:56
    movq %r8, %gs:64
    movq %r9, %gs:72
    movq %r10, %gs:80
    movq %r11, %gs:88
    movq %r12, %gs:96
    movq %r13, %gs:104
    movq %r14, %gs:112
    movq %r15, %gs:120
    movq %gs:152, %rsp
    movq %gs:144, %rdx
    lea wave_smp_state(%rip), %rsi
    mov $11, %edi
    xor %ecx, %ecx
    xor %r8d, %r8d
    xor %r9d, %r9d
    subq $8, %rsp
    pushq $0
    call smp_wave_abi
    movq %gs:144, %r9
    movq %rax, 0(%r9)
    cmpq $0, 128(%r9)
    jne 1f
    movw $0x43, %ax
    movw %ax, %ds
    movw %ax, %es
    movq 0(%r9), %rax
    movq 8(%r9), %rbx
    movq 16(%r9), %rcx
    movq 24(%r9), %rdx
    movq 32(%r9), %rsi
    movq 40(%r9), %rdi
    movq 48(%r9), %rbp
    movq 64(%r9), %r8
    movq 80(%r9), %r10
    movq 88(%r9), %r11
    movq 96(%r9), %r12
    movq 104(%r9), %r13
    movq 112(%r9), %r14
    movq 120(%r9), %r15
    pushq $0x43
    pushq 56(%r9)
    pushq 88(%r9)
    pushq $0x3B
    pushq 16(%r9)
    movq 72(%r9), %r9
    swapgs
    iretq
1:
    swapgs
    jmp ap_park_land
    .size ap_syscall_entry, .-ap_syscall_entry

    .globl smp_ap_entry
    .type smp_ap_entry,@function
smp_ap_entry:
    lea wave_smp_state(%rip), %rsi
    mov $21, %edi
    xor %edx, %edx
    xor %ecx, %ecx
    xor %r8d, %r8d
    xor %r9d, %r9d
    push $0
    call smp_wave_abi
    add $8, %rsp
    ret
    .size smp_ap_entry, .-smp_ap_entry
