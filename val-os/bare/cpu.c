/* IDT, TSS, PIC, PIT, and IRQ keyboard. Faults halt instead of triple-faulting. */

#include <stdint.h>
#include <stddef.h>

void serial_putc(char c);
void serial_write(const char *s, size_t n);
void proc_on_tick(uint64_t *frame);
void crash_note(uint64_t vec, uint64_t err, uint64_t rip);
void watch_tick(void);
void time_refresh(void);
uint64_t irq_wave_abi(uint64_t op, uint64_t a, uint64_t b, uint64_t c,
                      uint64_t d, uint64_t e, uint64_t f);

#define IDT_N 256

struct idt_entry {
    uint16_t off_lo;
    uint16_t sel;
    uint8_t ist;
    uint8_t type;
    uint16_t off_mid;
    uint32_t off_hi;
    uint32_t zero;
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

struct tss {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap;
} __attribute__((packed));

static struct idt_entry idt[IDT_N];
static struct tss tss;
static uint8_t df_stack[4096] __attribute__((aligned(16)));
static uint8_t irq_stack[8192] __attribute__((aligned(16)));
static volatile uint32_t g_ticks;
static uint64_t gdt[9 + 16];
static struct tss ap_tss[8];
#define AP_IRQSTACK 0x16C0000ull
#define AP_DFSTACK 0x16E0000ull

extern void isr0(void);  extern void isr1(void);  extern void isr2(void);  extern void isr3(void);
extern void isr4(void);  extern void isr5(void);  extern void isr6(void);  extern void isr7(void);
extern void isr8(void);  extern void isr9(void);  extern void isr10(void); extern void isr11(void);
extern void isr12(void); extern void isr13(void); extern void isr14(void); extern void isr15(void);
extern void isr16(void); extern void isr17(void); extern void isr18(void); extern void isr19(void);
extern void isr20(void); extern void isr21(void); extern void isr22(void); extern void isr23(void);
extern void isr24(void); extern void isr25(void); extern void isr26(void); extern void isr27(void);
extern void isr28(void); extern void isr29(void); extern void isr30(void); extern void isr31(void);
extern void isr32(void); extern void isr33(void); extern void isr34(void); extern void isr35(void);
extern void isr36(void); extern void isr37(void); extern void isr38(void); extern void isr39(void);
extern void isr40(void); extern void isr41(void); extern void isr42(void); extern void isr43(void);
extern void isr44(void); extern void isr45(void); extern void isr46(void); extern void isr47(void);
extern void isr48(void); extern void isr49(void);
void smp_ap_tick(uint64_t *frame);
int smp_on_ap(void);
void smp_ap_fault(void);

static inline void outb(uint16_t p, uint8_t v) {
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p));
}
static inline void lidt(struct idt_ptr *p) {
    __asm__ volatile("lidt %0" : : "m"(*p));
}
static inline uint64_t read_cr2(void) {
    uint64_t v;
    __asm__ volatile("mov %%cr2, %0" : "=r"(v));
    return v;
}
static void sse_init(void) {
    uint64_t cr0, cr4;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~(1ull << 2);
    cr0 |= 1ull << 1;
    __asm__ volatile("mov %0, %%cr0" : : "r"(cr0));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ull << 9) | (1ull << 10);
    __asm__ volatile("mov %0, %%cr4" : : "r"(cr4));
}

static void serial_hex(uint64_t v) {
    static const char *h = "0123456789abcdef";
    int i;
    serial_write("0x", 2);
    for (i = 60; i >= 0; i -= 4) serial_putc(h[(v >> i) & 15u]);
}

void ps2_init(void);
void ps2_irq(void);
void cpu_desk_pump(void);
void input_tick(void);

uint32_t cpu_ticks(void) { return g_ticks; }

int proc_on_fault(uint64_t vec, uint64_t err, uint64_t cr2);
void resume_parent_now(void);

void cpu_halt(void) {
    serial_write("Val halt\n", 9);
    for (;;) __asm__ volatile("cli; hlt");
}

void cpu_reboot(void) {
    serial_write("Val reboot\n", 11);
    outb(0x64, 0xFE);
    for (;;) __asm__ volatile("cli; hlt");
}

static void irq_fault(uint64_t vec, uint64_t err, uint64_t *frame) {
    serial_write("EXC ", 4);
    serial_hex(vec);
    serial_write(" err ", 5);
    serial_hex(err);
    if (vec == 14) {
        serial_write(" cr2 ", 5);
        serial_hex(read_cr2());
    }
    serial_write(" rip ", 5);
    serial_hex(frame[17]);
    serial_write(" cs ", 4);
    serial_hex(frame[18]);
    serial_write("\n", 1);
    if (proc_on_fault(vec, err, vec == 14 ? read_cr2() : 0)) {
        if (smp_on_ap()) smp_ap_fault();
        else resume_parent_now();
    }
    crash_note(vec, err, frame[17]);
    cpu_reboot();
}

static const uintptr_t irq_callbacks[] = {
    (uintptr_t)irq_fault, (uintptr_t)input_tick, (uintptr_t)cpu_desk_pump,
    (uintptr_t)ps2_irq, (uintptr_t)time_refresh, (uintptr_t)watch_tick,
    (uintptr_t)proc_on_tick, (uintptr_t)smp_ap_tick
};

void irq_dispatch(uint64_t vec, uint64_t err, uint64_t *frame) {
    irq_wave_abi(3, vec, err, (uintptr_t)frame, (uintptr_t)&g_ticks,
                 (uintptr_t)irq_callbacks, 0);
}

static struct idt_ptr g_idtr;
static struct { uint16_t limit; uint64_t base; } __attribute__((packed)) g_gdtr;

void cpu_tables(uint16_t *gdt_limit, uint64_t *gdt_base, uint16_t *idt_limit, uint64_t *idt_base) {
    if (gdt_limit) *gdt_limit = g_gdtr.limit;
    if (gdt_base) *gdt_base = g_gdtr.base;
    if (idt_limit) *idt_limit = g_idtr.limit;
    if (idt_base) *idt_base = g_idtr.base;
}

void cpu_ap_tss(int cpu) {
    if (cpu <= 0 || cpu >= 8) return;
    irq_wave_abi(5, (uintptr_t)&ap_tss[cpu], (uintptr_t)gdt, 9 + (cpu - 1) * 2,
                 AP_IRQSTACK + (uint64_t)cpu * 8192ull,
                 AP_DFSTACK + (uint64_t)cpu * 4096ull, 0);
}

void cpu_ap_ltr(int cpu) {
    uint16_t sel;
    if (cpu <= 0 || cpu >= 8) return;
    sel = (uint16_t)(0x48 + (cpu - 1) * 16);
    __asm__ volatile("ltr %0" : : "r"(sel));
}

void cpu_ap_load(void) {
    __asm__ volatile("lgdt %0" : : "m"(g_gdtr));
    lidt(&g_idtr);
    __asm__ volatile(
        "mov $0x20, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%ss\n"
        "pushq $0x18\n"
        "lea 1f(%%rip), %%rax\n"
        "pushq %%rax\n"
        "lretq\n"
        "1:\n"
        : : : "rax", "memory");
    sse_init();
    __asm__ volatile("cli");
}

void cpu_init(void) {
    void (*tab[50])(void) = {
        isr0,isr1,isr2,isr3,isr4,isr5,isr6,isr7,isr8,isr9,isr10,isr11,isr12,isr13,isr14,isr15,
        isr16,isr17,isr18,isr19,isr20,isr21,isr22,isr23,isr24,isr25,isr26,isr27,isr28,isr29,isr30,isr31,
        isr32,isr33,isr34,isr35,isr36,isr37,isr38,isr39,isr40,isr41,isr42,isr43,isr44,isr45,isr46,isr47,
        isr48,isr49
    };
    irq_wave_abi(4, (uintptr_t)&tss, (uintptr_t)gdt,
                 (uintptr_t)(irq_stack + sizeof(irq_stack)),
                 (uintptr_t)(df_stack + sizeof(df_stack)), 0, 0);
    g_gdtr.limit = (uint16_t)(sizeof(gdt) - 1);
    g_gdtr.base = (uint64_t)(uintptr_t)gdt;
    __asm__ volatile("lgdt %0" : : "m"(g_gdtr));
    __asm__ volatile(
        "mov $0x20, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%ss\n"
        "pushq $0x18\n"
        "lea 1f(%%rip), %%rax\n"
        "pushq %%rax\n"
        "lretq\n"
        "1:\n"
        "mov $0x28, %%ax\n"
        "ltr %%ax\n"
        : : : "rax", "memory");

    irq_wave_abi(0, (uintptr_t)idt, (uintptr_t)tab, (uintptr_t)&g_idtr,
                 sizeof(tab) / sizeof(tab[0]), IDT_N, 0x18);
    sse_init();
    irq_wave_abi(1, 0, 0, 0, 0, 0, 0);
    ps2_init();
    __asm__ volatile("sti");
    serial_write("IDT ready\n", 10);
}
