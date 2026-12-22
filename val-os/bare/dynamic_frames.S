/* Indirect access to Wave-published register-frame pointers.
 * The base symbol contains a pointer, not an inline array.  Every access is
 * bracketed by the shared reader count: publication happens before retirement,
 * and reaping requires a zero count.  Early bootstrap frames keep the pointers
 * valid before the first dynamic process block is published. */
.macro LOAD_FRAME base, off, dst
    lock incq table_reader_count(%rip)
    pushq %r11
    pushq %r10
    movq \base(%rip), %r10
    movq \off(%r10), %r11
    lock decq table_reader_count(%rip)
    pushq %r11
    movq 8(%rsp), %r10
    movq 16(%rsp), %r11
    movq 0(%rsp), \dst
    addq $24, %rsp
.endm

.macro LOAD_FRAME_RSP base, off
    lock incq table_reader_count(%rip)
    pushq %r11
    pushq %r10
    movq \base(%rip), %r10
    movq \off(%r10), %r11
    lock decq table_reader_count(%rip)
    pushq %r11
    movq 8(%rsp), %r10
    movq 16(%rsp), %r11
    movq 0(%rsp), %rsp
.endm

.macro STORE_FRAME base, off, src
    lock incq table_reader_count(%rip)
    pushq %r11
    pushq %r10
    movq \base(%rip), %r10
    movq \src, %r11
    movq %r11, \off(%r10)
    lock decq table_reader_count(%rip)
    popq %r10
    popq %r11
.endm

.macro STORE_FRAME_R10 base, off
    lock incq table_reader_count(%rip)
    pushq %r11
    pushq %r10
    movq \base(%rip), %r10
    movq 0(%rsp), %r11
    movq %r11, \off(%r10)
    lock decq table_reader_count(%rip)
    popq %r10
    popq %r11
.endm

.macro STORE_FRAME_RSP base, off
    lock incq table_reader_count(%rip)
    pushq %r11
    pushq %r10
    movq %rsp, %r11
    addq $16, %r11
    movq \base(%rip), %r10
    movq %r11, \off(%r10)
    lock decq table_reader_count(%rip)
    popq %r10
    popq %r11
.endm

.macro PUSH_FRAME base, off
    LOAD_FRAME \base, \off, %r11
    pushq %r11
.endm
