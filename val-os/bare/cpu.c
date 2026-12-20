/* IDT, TSS, PIC, PIT, and IRQ keyboard. Faults halt instead of triple-faulting. */

#include <stdint.h>
#include <stddef.h>

void serial_putc(char c);
void serial_write(const char *s, size_t n);

#define IDT_N 256
#define KBD_Q 64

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
static volatile uint8_t kbd_q[KBD_Q];
static volatile uint32_t kbd_r, kbd_w;
static int g_shift;
static uint64_t gdt[7];
static uint8_t mouse_pkt[3];
static int mouse_n;
static int mouse_x = 512;
static int mouse_y = 384;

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

static inline void outb(uint16_t p, uint8_t v) {
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p));
}
static inline uint8_t inb(uint16_t p) {
    uint8_t v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline void lidt(struct idt_ptr *p) {
    __asm__ volatile("lidt %0" : : "m"(*p));
}
static inline uint64_t read_cr2(void) {
    uint64_t v;
    __asm__ volatile("mov %%cr2, %0" : "=r"(v));
    return v;
}

static void serial_hex(uint64_t v) {
    static const char *h = "0123456789abcdef";
    int i;
    serial_write("0x", 2);
    for (i = 60; i >= 0; i -= 4) serial_putc(h[(v >> i) & 15u]);
}

static void idt_set(int n, void (*fn)(void), uint8_t ist) {
    uint64_t a = (uint64_t)(uintptr_t)fn;
    idt[n].off_lo = (uint16_t)a;
    idt[n].sel = 0x18;
    idt[n].ist = ist;
    idt[n].type = 0x8E;
    idt[n].off_mid = (uint16_t)(a >> 16);
    idt[n].off_hi = (uint32_t)(a >> 32);
    idt[n].zero = 0;
}

static void pic_remap(void) {
    outb(0x20, 0x11);
    outb(0xA0, 0x11);
    outb(0x21, 0x20);
    outb(0xA1, 0x28);
    outb(0x21, 0x04);
    outb(0xA1, 0x02);
    outb(0x21, 0x01);
    outb(0xA1, 0x01);
    outb(0x21, 0xF8);
    outb(0xA1, 0xEF);
}

static void pit_init(void) {
    uint16_t div = 1193;
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)div);
    outb(0x40, (uint8_t)(div >> 8));
}

static void ps2_wait(void) {
    int i;
    for (i = 0; i < 100000; i++) if ((inb(0x64) & 2) == 0) return;
}

static void ps2_init(void) {
    uint8_t cfg = 0;
    int i;
    ps2_wait();
    outb(0x64, 0xAD);
    ps2_wait();
    outb(0x64, 0xA7);
    while (inb(0x64) & 1) (void)inb(0x60);
    ps2_wait();
    outb(0x64, 0x20);
    for (i = 0; i < 100000; i++) if (inb(0x64) & 1) { cfg = inb(0x60); break; }
    cfg |= 3;
    cfg &= (uint8_t)~0x30;
    ps2_wait();
    outb(0x64, 0x60);
    ps2_wait();
    outb(0x60, cfg);
    ps2_wait();
    outb(0x64, 0xAE);
    ps2_wait();
    outb(0x64, 0xA8);
    ps2_wait();
    outb(0x64, 0xD4);
    ps2_wait();
    outb(0x60, 0xF4);
    for (i = 0; i < 100000; i++) {
        uint8_t st = inb(0x64);
        if (st & 1) {
            (void)inb(0x60);
            if (st & 0x20) break;
        }
    }
}

static char keymap(uint8_t sc, int shift) {
    static const char map[128] = {
        0,27,'1','2','3','4','5','6','7','8','9','0','-','=',8,
        '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
        0,'a','s','d','f','g','h','j','k','l',';','\'','`',
        0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' '
    };
    static const char maps[128] = {
        0,27,'!','@','#','$','%','^','&','*','(',')','_','+',8,
        '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
        0,'A','S','D','F','G','H','J','K','L',':','"','~',
        0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' '
    };
    if (sc >= 128) return 0;
    return shift ? maps[sc] : map[sc];
}

void input_tick(void);
static void kbd_push(uint8_t c);
static void mouse_byte(uint8_t b) {
    int dx, dy;
    if (mouse_n == 0 && (b & 8) == 0) return;
    mouse_pkt[mouse_n++] = b;
    if (mouse_n < 3) return;
    mouse_n = 0;
    dx = mouse_pkt[1];
    dy = mouse_pkt[2];
    if (mouse_pkt[0] & 0x10) dx -= 256;
    if (mouse_pkt[0] & 0x20) dy -= 256;
    mouse_x += dx;
    mouse_y -= dy;
    if (mouse_x < 0) mouse_x = 0;
    if (mouse_y < 0) mouse_y = 0;
    if (mouse_x > 1023) mouse_x = 1023;
    if (mouse_y > 767) mouse_y = 767;
    *(volatile uint32_t *)(uintptr_t)0x602010 = (uint32_t)mouse_x;
    *(volatile uint32_t *)(uintptr_t)0x602014 = (uint32_t)mouse_y;
    *(volatile uint32_t *)(uintptr_t)0x602018 = (uint32_t)(mouse_pkt[0] & 7);
}

static void ps2_irq(void) {
    uint8_t st = inb(0x64);
    uint8_t b;
    if ((st & 1) == 0) return;
    b = inb(0x60);
    if (st & 0x20) {
        mouse_byte(b);
        return;
    }
    if (b == 0x2A || b == 0x36) g_shift = 1;
    else if (b == 0xAA || b == 0xB6) g_shift = 0;
    else if ((b & 0x80) == 0) {
        char c = keymap(b, g_shift);
        if (c) kbd_push((uint8_t)c);
    }
}

static void desk_mbox_fill(void) {
    volatile uint32_t *box = (volatile uint32_t *)(uintptr_t)0x6030C4;
    if (*(volatile uint32_t *)(uintptr_t)0x6030C8 == 0) return;
    if (*box) return;
    if (kbd_r == kbd_w) return;
    *box = kbd_q[kbd_r];
    kbd_r = (kbd_r + 1u) % KBD_Q;
}

static void kbd_push(uint8_t c) {
    uint32_t n;
    volatile uint32_t *box = (volatile uint32_t *)(uintptr_t)0x6030C4;
    if (*(volatile uint32_t *)(uintptr_t)0x6030C8) {
        desk_mbox_fill();
        if (*box == 0) {
            *box = c;
            return;
        }
    } else {
        *box = c;
    }
    n = (kbd_w + 1u) % KBD_Q;
    if (n == kbd_r) return;
    kbd_q[kbd_w] = c;
    kbd_w = n;
}

void cpu_kbd_push(uint8_t c) { kbd_push(c); }
void cpu_desk_pump(void) { desk_mbox_fill(); }

int cpu_kbd_get(void) {
    uint8_t c;
    if (kbd_r == kbd_w) return -1;
    c = kbd_q[kbd_r];
    kbd_r = (kbd_r + 1u) % KBD_Q;
    return c;
}

uint32_t cpu_ticks(void) { return g_ticks; }

void irq_dispatch(uint64_t vec, uint64_t err, uint64_t *frame) {
    (void)frame;
    if (vec < 32) {
        serial_write("EXC ", 4);
        serial_hex(vec);
        serial_write(" err ", 5);
        serial_hex(err);
        if (vec == 14) {
            serial_write(" cr2 ", 5);
            serial_hex(read_cr2());
        }
        serial_write("\n", 1);
        for (;;) __asm__ volatile("cli; hlt");
    }
    if (vec == 32) {
        g_ticks++;
        input_tick();
        desk_mbox_fill();
    }
    if (vec == 33 || vec == 44) ps2_irq();
    if (vec >= 40) outb(0xA0, 0x20);
    if (vec >= 32) outb(0x20, 0x20);
}

void cpu_init(void) {
    struct idt_ptr p;
    void (*tab[48])(void) = {
        isr0,isr1,isr2,isr3,isr4,isr5,isr6,isr7,isr8,isr9,isr10,isr11,isr12,isr13,isr14,isr15,
        isr16,isr17,isr18,isr19,isr20,isr21,isr22,isr23,isr24,isr25,isr26,isr27,isr28,isr29,isr30,isr31,
        isr32,isr33,isr34,isr35,isr36,isr37,isr38,isr39,isr40,isr41,isr42,isr43,isr44,isr45,isr46,isr47
    };
    int i;
    struct { uint16_t limit; uint64_t base; } __attribute__((packed)) gdtr;
    uint64_t tss_base = (uint64_t)(uintptr_t)&tss;
    uint64_t tss_lim = sizeof(tss) - 1;

    for (i = 0; i < (int)sizeof(tss); i++) ((uint8_t *)&tss)[i] = 0;
    tss.rsp0 = (uint64_t)(uintptr_t)(irq_stack + sizeof(irq_stack));
    tss.ist1 = (uint64_t)(uintptr_t)(df_stack + sizeof(df_stack));
    tss.iomap = sizeof(tss);

    gdt[0] = 0;
    gdt[1] = 0x00CF9A000000FFFFULL;
    gdt[2] = 0x00CF92000000FFFFULL;
    gdt[3] = 0x00AF9A000000FFFFULL;
    gdt[4] = 0x00AF92000000FFFFULL;
    gdt[5] = (tss_lim & 0xFFFFull) | ((tss_base & 0xFFFFFFull) << 16) |
             (0x89ULL << 40) | (((tss_lim >> 16) & 0xFull) << 48) |
             (((tss_base >> 24) & 0xFFull) << 56);
    gdt[6] = tss_base >> 32;
    gdtr.limit = (uint16_t)(sizeof(gdt) - 1);
    gdtr.base = (uint64_t)(uintptr_t)gdt;
    __asm__ volatile("lgdt %0" : : "m"(gdtr));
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

    for (i = 0; i < IDT_N; i++) {
        idt[i].off_lo = 0;
        idt[i].sel = 0;
        idt[i].ist = 0;
        idt[i].type = 0;
        idt[i].off_mid = 0;
        idt[i].off_hi = 0;
        idt[i].zero = 0;
    }
    for (i = 0; i < 48; i++) idt_set(i, tab[i], i == 8 ? 1 : 0);
    p.limit = (uint16_t)(sizeof(idt) - 1);
    p.base = (uint64_t)(uintptr_t)idt;
    lidt(&p);
    pic_remap();
    pit_init();
    ps2_init();
    __asm__ volatile("sti");
    serial_write("IDT ready\n", 10);
}
