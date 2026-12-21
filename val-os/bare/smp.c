/* Machine wrapper for application processors.
   Wave walks ACPI and decides which processors to start.
   This file installs the trampoline, loads each core's tables, sends INIT/SIPI,
   and runs the job that the process record already placed on that core. */

#include <stdint.h>
#include <stddef.h>

void cpu_ap_load(void);
void cpu_ap_tss(int cpu);
void cpu_ap_ltr(int cpu);
void cpu_tables(uint16_t *gdt_limit, uint64_t *gdt_base, uint16_t *idt_limit, uint64_t *idt_base);
int mmu_ap_prepare(int cpu);
void mmu_ap_enter(int cpu);
uint64_t mmu_ap_cr3(int cpu);
void mmu_map_os(void);
int proc_ap_slot(int core);
int proc_ap_state(int core);
void proc_ap_run(int core);
void proc_ap_save_frame(int core, uint64_t *frame);
void proc_ap_fault_done(int core);
uint64_t syscall_dispatch(uint64_t nr, uint64_t a, uint64_t b, uint64_t c);
void proc_ap_syscall_enter(int core);
void proc_ap_syscall_leave(int core);
int proc_ap_exited(void);

#define CPU_MAX 8
#define TRAMP 0x7000u
#define TRAMP_GDT 0x7100u
#define TRAMP_PARAM 0x7F00u
#define LAPIC 0xFEE00000u

extern char smp_tramp_start[];
extern char smp_tramp_end[];
extern char smp_tramp_pm[];
extern char smp_tramp_lm[];

static int g_ready;
static int g_slot;
static volatile uint32_t g_ap_up;
#define AP_KSTACK 0x1680000ull
static uint64_t ap_kstack_top(int slot) { return AP_KSTACK + (uint64_t)(slot + 1) * 8192ull; }
static int g_core_of_apic[256];
static volatile int g_boot_core;
static volatile uint32_t g_lock;
static volatile int g_lock_core = -1;
static volatile int g_lock_depth;
static int g_job_slot[CPU_MAX];
static volatile int g_job_live[CPU_MAX];
int g_ap_leave;
uint64_t ap_save[16];
uint64_t ap_sys_regs[CPU_MAX][16];
#define AP_SYSSTACK 0x16A0000ull
uint64_t ap_loop_rsp[CPU_MAX];
static uint8_t ap_park_stack[CPU_MAX][4096] __attribute__((aligned(16)));

static void *kmemcpy_local(void *d, const void *s, size_t n) {
    uint8_t *a = d;
    const uint8_t *b = s;
    while (n--) *a++ = *b++;
    return d;
}

static uint32_t lapic_read(uint32_t reg) {
    return *(volatile uint32_t *)(uintptr_t)(LAPIC + reg);
}

static void lapic_write(uint32_t reg, uint32_t v) {
    *(volatile uint32_t *)(uintptr_t)(LAPIC + reg) = v;
}

static void lapic_wait(void) {
    int i;
    for (i = 0; i < 100000; i++) {
        if ((lapic_read(0x300) & (1u << 12)) == 0) return;
    }
}

static void delay_loops(uint32_t n) {
    volatile uint32_t i;
    for (i = 0; i < n; i++) {
        __asm__ volatile("pause");
    }
}

int smp_cpu(void) {
    uint64_t cr3;
    uint32_t id;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    if ((cr3 & ~0xFFFull) == 0x90000ull) return 0;
    id = (lapic_read(0x20) >> 24) & 0xFFu;
    return g_core_of_apic[id];
}

int smp_on_ap(void) {
    return smp_cpu() != 0;
}

void kern_lock(void) {
    int me = smp_cpu();
    if (g_lock && g_lock_core == me) {
        g_lock_depth++;
        return;
    }
    for (;;) {
        if (__sync_bool_compare_and_swap(&g_lock, 0, 1)) {
            g_lock_core = me;
            g_lock_depth = 1;
            return;
        }
        __asm__ volatile("pause");
    }
}

void kern_unlock(void) {
    if (!g_lock || g_lock_core != smp_cpu()) return;
    if (g_lock_depth > 1) {
        g_lock_depth--;
        return;
    }
    g_lock_depth = 0;
    g_lock_core = -1;
    __sync_lock_release(&g_lock);
}

void kern_release_all(void) {
    while (g_lock && g_lock_core == smp_cpu()) kern_unlock();
}

int kern_depth(void) { return g_lock_depth; }

int kern_held_by_ap(void) {
    return g_lock && g_lock_core > 0;
}

static int g_core_online[CPU_MAX];

int smp_core_free(int core) {
    if (core <= 0 || core >= CPU_MAX) return 0;
    if (!g_core_online[core]) return 0;
    return !g_job_live[core];
}

void smp_assign(int core, int slot) {
    if (core <= 0 || core >= CPU_MAX) return;
    g_job_slot[core] = slot;
    g_job_live[core] = 1;
    lapic_write(0x310, 0);
    /* Wake the target core. The APIC id is recovered from the online map. */
    {
        int id;
        for (id = 0; id < 256; id++) {
            if (g_core_of_apic[id] == core) {
                lapic_write(0x310, (uint32_t)id << 24);
                lapic_write(0x300, 0x00004000u | 49u);
                lapic_wait();
                break;
            }
        }
    }
}

void smp_release(int core) {
    if (core <= 0 || core >= CPU_MAX) return;
    g_job_live[core] = 0;
    g_job_slot[core] = 0;
}

int proc_ap_slot(int core) {
    if (core <= 0 || core >= CPU_MAX || !g_job_live[core]) return 0;
    return g_job_slot[core];
}

extern uint64_t irq_wave_abi(uint64_t op, uint64_t a, uint64_t b, uint64_t c,
                              uint64_t d, uint64_t e, uint64_t f);

static void ap_syscall_setup(void) {
    extern void ap_syscall_entry(void);
    irq_wave_abi(2, (uintptr_t)ap_syscall_entry, 0, 0, 0, 0, 0);
}

static void ap_timer_on(void) {
    lapic_write(0x3E0, 0x3);
    lapic_write(0x320, 0x20000u | 48u);
    lapic_write(0x380, 2000000u);
}

__attribute__((naked)) void ap_park_land(void) {
    __asm__ volatile(
        "mov smp_cpu_slot(%%rip), %%eax\n"
        "lea ap_loop_rsp(%%rip), %%rcx\n"
        "mov (%%rcx,%%rax,8), %%rsp\n"
        "ret\n"
        : : : "memory");
}

/* Set just before park so the naked land routine can find this core. */
int smp_cpu_slot;

__attribute__((naked)) void ap_enter_user(uint64_t rip, uint64_t rsp) {
    __asm__ volatile(
        "pushq %%rdi\n"
        "pushq %%rsi\n"
        "call smp_cpu\n"
        "lea ap_loop_rsp(%%rip), %%rcx\n"
        "lea 16(%%rsp), %%rdx\n"
        "mov %%rdx, (%%rcx,%%rax,8)\n"
        "popq %%rsi\n"
        "popq %%rdi\n"
        "movw $0x43, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "pushq $0x43\n"
        "pushq %%rsi\n"
        "pushfq\n"
        "popq %%rax\n"
        "orq $0x200, %%rax\n"
        "pushq %%rax\n"
        "pushq $0x3B\n"
        "pushq %%rdi\n"
        "iretq\n"
        : : : "memory");
}

__attribute__((naked)) void ap_resume_user(void) {
    __asm__ volatile(
        "call smp_cpu\n"
        "lea ap_loop_rsp(%%rip), %%rcx\n"
        "mov %%rsp, (%%rcx,%%rax,8)\n"
        "movw $0x43, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "movq child_sys_regs+8(%%rip), %%rbx\n"
        "movq child_sys_regs+24(%%rip), %%rdx\n"
        "movq child_sys_regs+32(%%rip), %%rsi\n"
        "movq child_sys_regs+40(%%rip), %%rdi\n"
        "movq child_sys_regs+48(%%rip), %%rbp\n"
        "movq child_sys_regs+64(%%rip), %%r8\n"
        "movq child_sys_regs+72(%%rip), %%r9\n"
        "movq child_sys_regs+80(%%rip), %%r10\n"
        "movq child_sys_regs+96(%%rip), %%r12\n"
        "movq child_sys_regs+104(%%rip), %%r13\n"
        "movq child_sys_regs+112(%%rip), %%r14\n"
        "movq child_sys_regs+120(%%rip), %%r15\n"
        "movq child_sys_regs+0(%%rip), %%rax\n"
        "pushq $0x43\n"
        "pushq g_child_rsp(%%rip)\n"
        "pushq g_child_rflags(%%rip)\n"
        "pushq $0x3B\n"
        "pushq g_child_rip(%%rip)\n"
        "movq child_sys_regs+16(%%rip), %%rcx\n"
        "movq child_sys_regs+88(%%rip), %%r11\n"
        "iretq\n"
        : : : "memory");
}

void smp_ap_tick(uint64_t *frame) {
    int core = smp_cpu();
    int slot;
    extern void time_refresh(void);
    if (core <= 0 || !frame) return;
    smp_cpu_slot = core;
    time_refresh();
    slot = proc_ap_slot(core);
    if (!slot) return;
    if (frame[18] != 0x3B) return;
    if (proc_ap_state(core) == 4 || proc_ap_state(core) == 3) {
        proc_ap_save_frame(core, frame);
        frame[17] = (uint64_t)(uintptr_t)ap_park_land;
        frame[18] = 0x18;
        frame[19] = 0x2;
        frame[20] = (uint64_t)(uintptr_t)(ap_park_stack[core] + sizeof(ap_park_stack[core]));
        frame[21] = 0x20;
        if (proc_ap_state(core) == 3) smp_release(core);
    }
}

void smp_ap_fault(void) {
    int core = smp_cpu();
    proc_ap_fault_done(core);
    smp_release(core);
    smp_cpu_slot = core;
    ap_park_land();
}

uint64_t ap_syscall_c(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    int core = smp_cpu();
    uint64_t rc;
    g_ap_leave = 0;
    kern_lock();
    proc_ap_syscall_enter(core);
    rc = syscall_dispatch(nr, a, b, c);
    if (proc_ap_exited()) {
        proc_ap_syscall_leave(core);
        kern_release_all();
        g_ap_leave = 1;
        smp_release(core);
        return rc;
    }
    proc_ap_syscall_leave(core);
    kern_release_all();
    return rc;
}

__attribute__((naked)) void ap_syscall_entry(void) {
    __asm__ volatile(
        "movq %%rax, ap_save+0(%%rip)\n"
        "movq %%rbx, ap_save+8(%%rip)\n"
        "movq %%rcx, ap_save+16(%%rip)\n"
        "movq %%rdx, ap_save+24(%%rip)\n"
        "movq %%rsi, ap_save+32(%%rip)\n"
        "movq %%rdi, ap_save+40(%%rip)\n"
        "movq %%rbp, ap_save+48(%%rip)\n"
        "movq %%rsp, ap_save+56(%%rip)\n"
        "movq %%r8, ap_save+64(%%rip)\n"
        "movq %%r9, ap_save+72(%%rip)\n"
        "movq %%r10, ap_save+80(%%rip)\n"
        "movq %%r11, ap_save+88(%%rip)\n"
        "movq %%r12, ap_save+96(%%rip)\n"
        "movq %%r13, ap_save+104(%%rip)\n"
        "movq %%r14, ap_save+112(%%rip)\n"
        "movq %%r15, ap_save+120(%%rip)\n"
        "call smp_cpu\n"
        "lea ap_sys_regs(%%rip), %%r9\n"
        "imul $128, %%rax, %%r10\n"
        "add %%r10, %%r9\n"
        "movq ap_save+0(%%rip), %%r8\n"
        "movq %%r8, 0(%%r9)\n"
        "movq ap_save+8(%%rip), %%r8\n"
        "movq %%r8, 8(%%r9)\n"
        "movq ap_save+16(%%rip), %%r8\n"
        "movq %%r8, 16(%%r9)\n"
        "movq ap_save+24(%%rip), %%r8\n"
        "movq %%r8, 24(%%r9)\n"
        "movq ap_save+32(%%rip), %%r8\n"
        "movq %%r8, 32(%%r9)\n"
        "movq ap_save+40(%%rip), %%r8\n"
        "movq %%r8, 40(%%r9)\n"
        "movq ap_save+48(%%rip), %%r8\n"
        "movq %%r8, 48(%%r9)\n"
        "movq ap_save+56(%%rip), %%r8\n"
        "movq %%r8, 56(%%r9)\n"
        "movq ap_save+64(%%rip), %%r8\n"
        "movq %%r8, 64(%%r9)\n"
        "movq ap_save+72(%%rip), %%r8\n"
        "movq %%r8, 72(%%r9)\n"
        "movq ap_save+80(%%rip), %%r8\n"
        "movq %%r8, 80(%%r9)\n"
        "movq ap_save+88(%%rip), %%r8\n"
        "movq %%r8, 88(%%r9)\n"
        "movq ap_save+96(%%rip), %%r8\n"
        "movq %%r8, 96(%%r9)\n"
        "movq ap_save+104(%%rip), %%r8\n"
        "movq %%r8, 104(%%r9)\n"
        "movq ap_save+112(%%rip), %%r8\n"
        "movq %%r8, 112(%%r9)\n"
        "movq ap_save+120(%%rip), %%r8\n"
        "movq %%r8, 120(%%r9)\n"
        "call smp_cpu\n"
        "imul $16384, %%rax, %%rsp\n"
        "add $0x16A0000, %%rsp\n"
        "add $16384, %%rsp\n"
        "movq ap_save+24(%%rip), %%rcx\n"
        "movq ap_save+32(%%rip), %%rdx\n"
        "movq ap_save+40(%%rip), %%rsi\n"
        "movq ap_save+0(%%rip), %%rdi\n"
        "pushq %%r9\n"
        "call ap_syscall_c\n"
        "popq %%r9\n"
        "movq %%rax, 0(%%r9)\n"
        "cmpl $0, g_ap_leave(%%rip)\n"
        "jne 1f\n"
        "movq 8(%%r9), %%rbx\n"
        "movq 24(%%r9), %%rdx\n"
        "movq 32(%%r9), %%rsi\n"
        "movq 40(%%r9), %%rdi\n"
        "movq 48(%%r9), %%rbp\n"
        "movq 64(%%r9), %%r8\n"
        "movq 80(%%r9), %%r10\n"
        "movq 96(%%r9), %%r12\n"
        "movq 104(%%r9), %%r13\n"
        "movq 112(%%r9), %%r14\n"
        "movq 120(%%r9), %%r15\n"
        "movw $0x43, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "movq 0(%%r9), %%rax\n"
        "pushq $0x43\n"
        "pushq 56(%%r9)\n"
        "pushq 88(%%r9)\n"
        "pushq $0x3B\n"
        "pushq 16(%%r9)\n"
        "movq 16(%%r9), %%rcx\n"
        "movq 88(%%r9), %%r11\n"
        "iretq\n"
        "1:\n"
        "call smp_cpu\n"
        "mov %%eax, smp_cpu_slot(%%rip)\n"
        "jmp ap_park_land\n"
        : : : "memory");
}

static void ap_loop(int core) {
    for (;;) {
        int state;
        if (!g_job_live[core]) {
            __asm__ volatile("sti; hlt");
            continue;
        }
        state = proc_ap_state(core);
        if (state == 4) {
            __asm__ volatile("sti; hlt");
            continue;
        }
        if (state == 3 || state == 0) {
            smp_release(core);
            continue;
        }
        proc_ap_run(core);
    }
}

static void ap_entry(void) {
    int core = g_boot_core;
    uint32_t id;
    cpu_ap_load();
    mmu_ap_enter(core);
    cpu_ap_ltr(core);
    lapic_write(0xF0, lapic_read(0xF0) | 0x100u);
    lapic_write(0x80, 0);
    lapic_write(0xE0, 0xF0000000u);
    lapic_write(0xD0, 0);
    lapic_write(0x320, 0x10000u);
    lapic_write(0x350, 0x10000u);
    lapic_write(0x360, 0x10000u);
    id = (lapic_read(0x20) >> 24) & 0xFFu;
    g_core_of_apic[id] = core;
    g_core_online[core] = 1;
    ap_syscall_setup();
    ap_timer_on();
    mmu_map_os();
    g_ap_up = 1;
    ap_loop(core);
}

static void write_tramp_gdt(void) {
    uint64_t *gdt = (uint64_t *)(uintptr_t)TRAMP_GDT;
    uint8_t *p = (uint8_t *)(uintptr_t)TRAMP_PARAM;
    gdt[0] = 0;
    gdt[1] = 0x00CF9A000000FFFFULL;
    gdt[2] = 0x00CF92000000FFFFULL;
    gdt[3] = 0x00AF9A000000FFFFULL;
    gdt[4] = 0x00AF92000000FFFFULL;
    *(uint16_t *)(p + 0) = 5 * 8 - 1;
    *(uint32_t *)(p + 2) = TRAMP_GDT;
}

void smp_prepare(void) {
    uint32_t tramp_n;
    uint32_t pm, lm;
    uint8_t *dst;
    int i;
    if (g_ready) return;
    tramp_n = (uint32_t)(smp_tramp_end - smp_tramp_start);
    if (tramp_n == 0 || tramp_n >= 0x100) return;
    pm = TRAMP + (uint32_t)(smp_tramp_pm - smp_tramp_start);
    lm = TRAMP + (uint32_t)(smp_tramp_lm - smp_tramp_start);
    dst = (uint8_t *)(uintptr_t)TRAMP;
    kmemcpy_local(dst, smp_tramp_start, tramp_n);
    for (i = 0; i + 7 < (int)tramp_n; i++) {
        if (dst[i] == 0xEA && dst[i + 1] == 0x00 && dst[i + 2] == 0x70 && dst[i + 3] == 0x00 && dst[i + 4] == 0x00 && dst[i + 5] == 0x08) {
            dst[i + 1] = (uint8_t)pm;
            dst[i + 2] = (uint8_t)(pm >> 8);
            dst[i + 3] = (uint8_t)(pm >> 16);
            dst[i + 4] = (uint8_t)(pm >> 24);
        }
        if (dst[i] == 0xEA && dst[i + 1] == 0x00 && dst[i + 2] == 0x70 && dst[i + 3] == 0x00 && dst[i + 4] == 0x00 && dst[i + 5] == 0x18) {
            dst[i + 1] = (uint8_t)lm;
            dst[i + 2] = (uint8_t)(lm >> 8);
            dst[i + 3] = (uint8_t)(lm >> 16);
            dst[i + 4] = (uint8_t)(lm >> 24);
        }
    }
    g_ready = 1;
}

int smp_start(uint32_t id) {
    uint8_t *param = (uint8_t *)(uintptr_t)TRAMP_PARAM;
    uint64_t cr3;
    uint16_t gl, il;
    uint64_t gb, ib;
    int spins;
    int slot;
    int core;
    smp_prepare();
    if (!g_ready || g_slot >= CPU_MAX - 1) return 0;
    slot = g_slot++;
    core = slot + 1;
    if (!mmu_ap_prepare(core)) return 0;
    cpu_ap_tss(core);
    g_boot_core = core;
    g_core_of_apic[id & 0xFFu] = core;
    cr3 = mmu_ap_cr3(core);
    cpu_tables(&gl, &gb, &il, &ib);
    write_tramp_gdt();
    *(uint32_t *)(param + 0x10) = (uint32_t)cr3;
    *(uint16_t *)(param + 0x18) = gl;
    *(uint64_t *)(param + 0x1A) = gb;
    *(uint16_t *)(param + 0x28) = il;
    *(uint64_t *)(param + 0x2A) = ib;
    *(uint64_t *)(param + 0x38) = ap_kstack_top(slot);
    *(uint64_t *)(param + 0x40) = (uint64_t)(uintptr_t)ap_entry;
    g_ap_up = 0;

    lapic_write(0x310, id << 24);
    lapic_write(0x300, 0x0000C500u);
    lapic_wait();
    delay_loops(200000);
    lapic_write(0x310, id << 24);
    lapic_write(0x300, 0x00008500u);
    lapic_wait();
    delay_loops(20000);
    lapic_write(0x310, id << 24);
    lapic_write(0x300, 0x00000600u | (TRAMP >> 12));
    lapic_wait();
    delay_loops(20000);
    lapic_write(0x310, id << 24);
    lapic_write(0x300, 0x00000600u | (TRAMP >> 12));
    lapic_wait();
    for (spins = 0; spins < 1000000; spins++) {
        if (g_ap_up) return 1;
        __asm__ volatile("pause");
    }
    return 0;
}
