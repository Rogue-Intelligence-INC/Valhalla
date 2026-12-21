/* Freestanding Val kernel. Hosts a Wave payload after the BIOS boot. */

#include "../gpu.h"
#include "../gpu_drv.h"

#include <stdint.h>
#include <stddef.h>

#define MEM_BASE     0x600000ull
#define CODE_BASE    0x401000ull
#define MEM_SIZE     (1u << 20)
#define OS_RESERVE   0x4000
#define PATH_MAX     192

#define GPU_OFF      WAVE_GPU_OFF
#define FATE_OFF     0xD8000ull
#define TILE_OFF     0xD9000ull
#define LANG_OFF     0xDA000ull

extern uint64_t irq_wave_abi(uint64_t op, uint64_t a, uint64_t b, uint64_t c,
                              uint64_t d, uint64_t e, uint64_t f);

enum { KSVC_ROUTE, KSVC_USER_SPAN, KSVC_USER_ADDR, KSVC_LINEAR_SPAN };
extern uint64_t ksvc_wave_abi(uint64_t mode, uint64_t a, uint64_t b, uint64_t c,
                              uint64_t d, uint64_t e, uint64_t f);

static int ksvc_linear_ok(uint64_t offset, uint64_t bytes) {
    return (int)ksvc_wave_abi(KSVC_LINEAR_SPAN, offset, bytes, 0, 0, 0, 0);
}

static uint8_t *M = (uint8_t *)(uintptr_t)MEM_BASE;

static uint64_t wave_ptr(uint64_t p) {
    if (p < MEM_SIZE) return (uint64_t)(uintptr_t)(M + p);
    return p;
}

void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);

static void *kmemset(void *d, int c, size_t n) {
    uint8_t *p = d;
    while (n--) *p++ = (uint8_t)c;
    return d;
}
void *memset(void *d, int c, size_t n) { return kmemset(d, c, n); }
static void *kmemcpy(void *d, const void *s, size_t n) {
    uint8_t *a = d;
    const uint8_t *b = s;
    while (n--) *a++ = *b++;
    return d;
}
void *memcpy(void *d, const void *s, size_t n) { return kmemcpy(d, s, n); }
static size_t kstrlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}
static int kstrcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
static void kstrcpy(char *d, const char *s) {
    while ((*d++ = *s++)) {}
}

static uint32_t rd32(uint64_t off) { return *(uint32_t *)(M + off); }
static void wr32(uint64_t off, uint32_t v) { *(uint32_t *)(M + off) = v; }
static uint64_t *slot64(uint64_t off) { return (uint64_t *)(M + off); }

static inline void outb(uint16_t p, uint8_t v) {
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p));
}
static inline uint8_t inb(uint16_t p) {
    uint8_t v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline void outw(uint16_t p, uint16_t v) {
    __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(p));
}
static inline uint16_t inw(uint16_t p) {
    uint16_t v;
    __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline void outl(uint16_t p, uint32_t v) {
    __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(p));
}
static inline uint32_t inl(uint16_t p) {
    uint32_t v;
    __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline uint64_t rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}
void serial_putc(char c) {
    while ((inb(0x3FD) & 0x20) == 0) {}
    outb(0x3F8, (uint8_t)c);
}
void serial_write(const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\n' && (i == 0 || s[i - 1] != '\r')) serial_putc('\r');
        serial_putc(s[i]);
    }
}

static uint32_t g_gpu_vendor;
static uint32_t g_gpu_device;
static uint32_t g_gpu_backend = GPU_BACKEND_CPU;
static uint64_t g_gpu_vram;
static int g_gpu_ready;
static uint32_t gpu_workgroups[1001];
static uint32_t gpu_min_batch;
static GpuTransportState gpu_transport_state;
void kern_lock(void);
void kern_unlock(void);

static void serial_hex16(uint32_t v) {
    char buf[4];
    int i;
    for (i = 3; i >= 0; i--) {
        uint32_t d = (v >> (i * 4)) & 15u;
        buf[3 - i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    }
    serial_write(buf, 4);
}

static uint64_t boot_tsc;
static uint64_t g_tsc_hz = 2000000ull;
void time_refresh(void) {
    uint64_t dt = rdtsc() - boot_tsc;
    /* QEMU TSC is close to host; publish milliseconds. */
    uint32_t ms = (uint32_t)(dt / (g_tsc_hz / 1000ull ? g_tsc_hz / 1000ull : 2000000ull));
    wr32(0x3000, ms);
    wr32(0x3004, 1000);
}

void wave_os_refresh(void) {
    time_refresh();
}

/* ---- Tile ---- */
static uint64_t *tile_slot(int off) { return slot64(TILE_OFF + (uint64_t)off); }
static uint64_t *fate_slot(int off);
static uint64_t *tile_pool(int idx, int field) {
    return tile_slot(0x80 + idx * 0x20 + field);
}
static void tile_refresh(void) {
    uint64_t used = 0, total = 0;
    for (int i = 0; i < 4; i++) {
        used += *tile_pool(i, 0x18);
        total += *tile_pool(i, 0x08);
    }
    *tile_slot(0x38) = used;
    *tile_slot(0x40) = total;
    *tile_slot(0x48) = total ? (used * 1000) / total : 0;
}
static uint64_t tile_pool_free(int idx) {
    uint64_t size = *tile_pool(idx, 0x08);
    uint64_t bump = *tile_pool(idx, 0x10);
    if (size <= bump) return 0;
    return size - bump;
}
static int tile_pool_fits(int idx, uint64_t size) {
    size = (size + 7) & ~7ull;
    if (size == 0) size = 8;
    return tile_pool_free(idx) >= size;
}
static uint64_t tile_pool_score(int idx, uint64_t need, uint64_t hits) {
    uint64_t free = tile_pool_free(idx);
    uint64_t fit, mix;
    if (need < 8) need = 8;
    if (free < need) return 0;
    fit = free - need;
    if (fit > 1000000ull) fit = 1000000ull;
    mix = *tile_slot(0x68) * (uint64_t)(idx + 1);
    mix += *tile_slot(0x70) * (uint64_t)(idx + 2);
    mix += *tile_slot(0x78) * (uint64_t)(idx + 4);
    mix += *fate_slot(0x30) * (uint64_t)(idx + 3);
    mix += hits * (uint64_t)(idx + 5);
    mix %= 251ull;
    return 1000ull + fit / 64ull + mix;
}
static int tile_select_pool(uint64_t need) {
    int best = -1, idx;
    uint64_t bests = 0;
    uint32_t fresh = *(volatile uint32_t *)(uintptr_t)0x121301c;
    uint32_t chosen = *(volatile uint32_t *)(uintptr_t)0x1213018;
    if (fresh && chosen < 4 && tile_pool_fits((int)chosen, need)) {
        *(volatile uint32_t *)(uintptr_t)0x121301c = 0;
        return (int)chosen;
    }
    *(volatile uint32_t *)(uintptr_t)0x121301c = 0;
    for (idx = 0; idx < 4; idx++) {
        uint64_t sc = tile_pool_score(idx, need, 0);
        if (!sc) continue;
        if (best < 0 || sc > bests ||
            (sc == bests && tile_pool_free(idx) > tile_pool_free(best)) ||
            (sc == bests && tile_pool_free(idx) == tile_pool_free(best) &&
             idx == (int)(*fate_slot(0x30) % 4ull))) {
            best = idx;
            bests = sc;
        }
    }
    return best;
}
static uint64_t tile_alloc_from(int idx, uint64_t size) {
    size = (size + 7) & ~7ull;
    if (size == 0) size = 8;
    uint64_t base = *tile_pool(idx, 0x00);
    uint64_t psize = *tile_pool(idx, 0x08);
    uint64_t bump = *tile_pool(idx, 0x10);
    if (bump + size > psize) return 0;
    *tile_pool(idx, 0x10) = bump + size;
    *tile_pool(idx, 0x18) += size;
    tile_refresh();
    return base + bump;
}
uint64_t wave_tile_dispatch(void) {
    uint64_t op = *tile_slot(0x18);
    uint64_t size = *tile_slot(0x20);
    uint64_t addr = *tile_slot(0x28);
    uint64_t result = 0;
    if (op == 1) {
        int idx = tile_select_pool(size);
        if (idx >= 0) result = tile_alloc_from(idx, size);
        if (!result) {
            int again = tile_select_pool(size);
            if (again >= 0) result = tile_alloc_from(again, size);
        }
        *tile_slot(0x30) = result;
        return result;
    }
    if (op == 2) {
        for (int i = 0; i < 4; i++) {
            uint64_t base = *tile_pool(i, 0x00);
            uint64_t psize = *tile_pool(i, 0x08);
            uint64_t bump = *tile_pool(i, 0x10);
            uint64_t used = *tile_pool(i, 0x18);
            if (addr >= base && addr < base + psize) {
                used = used >= size ? used - size : 0;
                if (addr + ((size + 7) & ~7ull) == base + bump) bump = addr - base;
                *tile_pool(i, 0x10) = bump;
                *tile_pool(i, 0x18) = used;
                break;
            }
        }
        tile_refresh();
        *tile_slot(0x30) = 0;
        return 0;
    }
    if (op == 3) {
        tile_refresh();
        *tile_slot(0x30) = *tile_slot(0x38);
        return *tile_slot(0x38);
    }
    tile_refresh();
    *tile_slot(0x30) = *tile_slot(0x38);
    return *tile_slot(0x38);
}

/* ---- Fate ---- */
static uint64_t *fate_slot(int off) { return slot64(FATE_OFF + (uint64_t)off); }
static uint64_t clamp1000(uint64_t v) { return v > 1000 ? 1000 : v; }
uint64_t wave_fate_dispatch(void) {
    uint64_t op = *fate_slot(0x98);
    uint64_t path = *fate_slot(0x28);
    if (op == 3) {
        time_refresh();
        uint32_t display = rd32(0x1014);
        uint32_t input = rd32(0x200C);
        uint32_t w = rd32(0x1004);
        uint32_t h = rd32(0x1008);
        uint64_t pixels = (uint64_t)w * (uint64_t)h;
        uint64_t quality = *fate_slot(0xC0);
        uint64_t batch = *fate_slot(0xC8);
        uint64_t i = *fate_slot(0x58);
        uint64_t e = *fate_slot(0x60);
        uint64_t r = *fate_slot(0x68);
        if (!quality) quality = 1000;
        if (!batch) batch = 1;
        *fate_slot(0xA8) = display;
        *fate_slot(0xB0) = input;
        *fate_slot(0xB8) = pixels;
        if (pixels) {
            i = pixels * 1000 / 4000000;
            if (i > 1000) i = 1000;
        }
        if (input) r = r < 500 ? 500 : r;
        *fate_slot(0x58) = i;
        *fate_slot(0x60) = e;
        *fate_slot(0x68) = r;
        *fate_slot(0xC0) = quality;
        *fate_slot(0xC8) = batch;
        return pixels;
    }
    if (op == 2) {
        uint64_t on = *fate_slot(0x18);
        uint64_t collapsed = *fate_slot(0x20);
        uint64_t ticks = *fate_slot(0x30);
        uint64_t best0 = *fate_slot(0x48);
        uint64_t best1 = *fate_slot(0x50);
        uint64_t gpu_used = *slot64(GPU_OFF + GPU_SLOT_USED);
        uint64_t i = *fate_slot(0x58);
        if (!on || collapsed) return path;
        if (ticks < 4) path = ticks & 1;
        else {
            if (best0 && best1) path = best1 < best0 ? 1 : 0;
            if (gpu_used || i > 700) path = 1;
        }
        *fate_slot(0x28) = path;
        return path;
    }
    if (op != 1) return path;
    uint64_t ticks = *fate_slot(0x30) + 1;
    *fate_slot(0x30) = ticks;
    if (!*fate_slot(0x18)) return path;
    uint64_t dt = *fate_slot(0x38);
    uint64_t prev_dt = *fate_slot(0x40);
    if (path == 0) {
        uint64_t best0 = *fate_slot(0x48);
        if (!best0 || dt < best0) best0 = dt ? dt : 1;
        *fate_slot(0x48) = best0;
    } else {
        uint64_t best1 = *fate_slot(0x50);
        if (!best1 || dt < best1) best1 = dt ? dt : 1;
        *fate_slot(0x50) = best1;
    }
    uint64_t usage = *tile_slot(0x48);
    if (usage == 0) usage = dt / 64;
    usage = clamp1000(usage);
    *fate_slot(0x88) = usage;
    uint64_t gain = 0;
    if (prev_dt && dt < prev_dt) gain = ((prev_dt - dt) * 1000) / prev_dt;
    *fate_slot(0x78) = gain;
    uint64_t i = *fate_slot(0x58);
    uint64_t e = *fate_slot(0x60);
    uint64_t r = *fate_slot(0x68);
    if (usage > 700) e = clamp1000(e + 100);
    if (ticks > 1) r = clamp1000(r + 50);
    if (*slot64(GPU_OFF + GPU_SLOT_USED)) i = 1000;
    else if (prev_dt && dt < prev_dt) i = clamp1000(i + 10);
    else if (prev_dt && dt > prev_dt && i > 20) i -= 5;
    *fate_slot(0x58) = i;
    *fate_slot(0x60) = e;
    *fate_slot(0x68) = r;
    uint64_t limit = *fate_slot(0x70);
    if (limit == 0) limit = 100;
    if (!*fate_slot(0x20) && ticks >= 4 && *fate_slot(0x48) && *fate_slot(0x50)) {
        int64_t delta = (int64_t)gain - (int64_t)*fate_slot(0xA0);
        if (delta < 50 || usage > limit * 10) {
            *fate_slot(0x20) = 1;
            *fate_slot(0x18) = 0;
            path = (*fate_slot(0x50) && (!*fate_slot(0x48) || *fate_slot(0x50) < *fate_slot(0x48))) ? 1 : 0;
            *fate_slot(0x28) = path;
        }
    }
    *fate_slot(0xA0) = gain;
    *fate_slot(0x40) = dt;
    return path;
}

/* ---- GPU: PCI device owned by Val, CUDA or CPU ---- */
static int64_t *gpu_a = (int64_t *)(uintptr_t)0xA00000ull;
static int64_t *gpu_b = (int64_t *)(uintptr_t)0xA80000ull;
static int64_t *gpu_c = (int64_t *)(uintptr_t)0xB00000ull;

static int64_t *wave_i64(uint64_t off) {
    return (int64_t *)(M + off);
}

static void gpu_publish_vec(const int64_t *c, uint32_t n) {
    *slot64(GPU_OFF + GPU_SLOT_C0) = n ? (uint64_t)c[0] : 0;
    *slot64(GPU_OFF + GPU_SLOT_C1) = n > 1 ? (uint64_t)c[1] : 0;
    *slot64(GPU_OFF + GPU_SLOT_CLAST) = n ? (uint64_t)c[n - 1] : 0;
    *slot64(GPU_OFF + GPU_SLOT_RESULT) = *slot64(GPU_OFF + GPU_SLOT_CLAST);
}

uint32_t pci_read(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)slot << 11) |
                    ((uint32_t)func << 8) | (off & 0xFCu);
    outl(0xCF8, addr);
    return inl(0xCFC);
}

uint32_t mmio_r32(uint64_t addr);
void mmio_w32(uint64_t addr, uint32_t v);
uint8_t mmio_r8(uint64_t addr);
void mmio_w8(uint64_t addr, uint8_t v);
uint64_t mmio_r64(uint64_t addr);
void mmio_w64(uint64_t addr, uint64_t v);
void pci_write(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off, uint32_t v) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)slot << 11) |
                    ((uint32_t)func << 8) | (off & 0xFCu);
    outl(0xCF8, addr);
    outl(0xCFC, v);
}

static uint64_t pci_bar_size(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off) {
    uint32_t orig = pci_read(bus, slot, func, off);
    uint32_t mask;
    if (orig & 1u) return 0;
    pci_write(bus, slot, func, off, 0xFFFFFFFFu);
    mask = pci_read(bus, slot, func, off);
    pci_write(bus, slot, func, off, orig);
    mask &= 0xFFFFFFF0u;
    if (!mask) return 0;
    return (uint64_t)(~mask + 1u);
}

static int g_gl_ready;
static int g_gl_vx, g_gl_vy, g_gl_vw, g_gl_vh;

static void gpu_publish_iface(void) {
    *slot64(GPU_OFF + GPU_SLOT_VENDOR) = g_gpu_vendor;
    *slot64(GPU_OFF + GPU_SLOT_DEVICE) = g_gpu_device;
    *slot64(GPU_OFF + GPU_SLOT_BACKEND) = g_gpu_ready ? g_gpu_backend : GPU_BACKEND_COMPUTE;
    *slot64(GPU_OFF + GPU_SLOT_VRAM) = g_gpu_vram;
    *slot64(GPU_OFF + GPU_SLOT_UNITS) = g_gpu_ready ? 0 : 1;
    *slot64(GPU_OFF + GPU_SLOT_DEVREADY) = (uint64_t)g_gpu_ready;
    *slot64(GPU_OFF + GPU_SLOT_DISPLAY) = g_gl_ready ? GPU_DISPLAY_GL : (rd32(0x1014) ? GPU_DISPLAY_VBE : GPU_DISPLAY_NONE);
    *slot64(GPU_OFF + GPU_SLOT_CAPS) = GPU_CAP_COMPUTE | (rd32(0x1014) ? (GPU_CAP_DISPLAY | GPU_CAP_GL) : 0);
    *slot64(GPU_OFF + GPU_SLOT_GLREADY) = (uint64_t)g_gl_ready;
}

static void vbe_put(int x, int y, uint32_t color) {
    uint32_t fb = rd32(0x1000);
    uint32_t w = rd32(0x1004);
    uint32_t h = rd32(0x1008);
    uint32_t pitch = rd32(0x100C);
    uint32_t format = rd32(0x1010);
    uint8_t *p;
    if (!fb || x < 0 || y < 0 || (uint32_t)x >= w || (uint32_t)y >= h) return;
    p = (uint8_t *)(uintptr_t)(fb + (uint32_t)y * pitch);
    if (format == 0) {
        *(uint32_t *)(p + x * 4) = color;
    } else {
        p[x * 3] = (uint8_t)(color & 0xff);
        p[x * 3 + 1] = (uint8_t)((color >> 8) & 0xff);
        p[x * 3 + 2] = (uint8_t)((color >> 16) & 0xff);
    }
}

static void gl_init_vbe(void) {
    if (!rd32(0x1014)) return;
    g_gl_ready = 1;
    g_gl_vx = 0;
    g_gl_vy = 0;
    g_gl_vw = (int)rd32(0x1004);
    g_gl_vh = (int)rd32(0x1008);
}

static uint32_t gpu_workgroup_for(uint32_t n) {
    const uint64_t field = *slot64(GPU_OFF + GPU_SLOT_FIELD);
    const uint32_t local = gpu_workgroups[field <= 1000 ? field : 1000];
    return n && n < local ? n : local;
}

static void gl_fill_span(uint32_t *dst, uint32_t n, uint32_t color) {
    gpu_wave_cpu(GPU_OP_PIXFILL, n, color, 0, 0, 0, dst);
}

static void vbe_span(int x, int y, int n, uint32_t color) {
    uint32_t fb = rd32(0x1000);
    uint32_t fw = rd32(0x1004);
    uint32_t fh = rd32(0x1008);
    uint32_t pitch = rd32(0x100C);
    uint32_t format = rd32(0x1010);
    uint8_t *p;
    int i;
    if (!fb || !pitch || y < 0 || (uint32_t)y >= fh || n <= 0) return;
    if (x < 0) {
        n += x;
        x = 0;
    }
    if (n <= 0 || x >= (int)fw) return;
    if ((uint32_t)(x + n) > fw) n = (int)fw - x;
    p = (uint8_t *)(uintptr_t)(fb + (uint32_t)y * pitch);
    if (format == 0) {
        gl_fill_span((uint32_t *)(p + (uint32_t)x * 4u), (uint32_t)n, color);
        return;
    }
    p += x * 3;
    for (i = 0; i < n; i++) {
        p[0] = (uint8_t)(color & 0xff);
        p[1] = (uint8_t)((color >> 8) & 0xff);
        p[2] = (uint8_t)((color >> 16) & 0xff);
        p += 3;
    }
}

static void gl_clear_vbe(uint32_t color) {
    uint32_t fb = rd32(0x1000);
    uint32_t w = rd32(0x1004);
    uint32_t h = rd32(0x1008);
    uint32_t pitch = rd32(0x100C);
    uint32_t format = rd32(0x1010);
    uint32_t y;
    if (fb && format == 0 && pitch == w * 4u) {
        gl_fill_span((uint32_t *)(uintptr_t)fb, w * h, color);
        return;
    }
    for (y = 0; y < h; y++) vbe_span(0, (int)y, (int)w, color);
}

static void gl_rect_vbe(int x, int y, int w, int h, uint32_t color) {
    int r;
    for (r = 0; r < h; r++) vbe_span(g_gl_vx + x, g_gl_vy + y + r, w, color);
}

static int gpu_bind_cuda(uint8_t bus, uint8_t slot, uint8_t func) {
    uint32_t cmd = pci_read(bus, slot, func, 0x04);
    uint64_t bar0;
    (void)func;
    pci_write(bus, slot, func, 0x04, cmd | 0x6u);
    bar0 = pci_bar_size(bus, slot, func, 0x10);
    if (bar0) g_gpu_vram = bar0;
    {
        uint32_t lo = pci_read(bus, slot, func, 0x10);
        uint64_t mmio = lo & ~0xFull;
        uint32_t boot0;
        if ((lo & 6u) == 4u) mmio |= (uint64_t)pci_read(bus, slot, func, 0x14) << 32;
        if (!mmio) return -1;
        boot0 = mmio_r32(mmio);
        wr32(0x3078, boot0 && boot0 != 0xFFFFFFFFu ? 1u : 0u);
        /* Registers respond, but CUDA launch still needs a Val NVIDIA path.
           Compute stays the independent backend until that path exists. */
        (void)boot0;
    }
    return -1;
}
int nvidia_bind(void) { return rd32(0x3078) ? 1 : 0; }

static void gpu_probe(void) {
    uint8_t bus, slot, func;
    g_gpu_vendor = 0;
    g_gpu_device = 0;
    g_gpu_backend = GPU_BACKEND_CPU;
    g_gpu_vram = 0;
    g_gpu_ready = 0;
    const GpuJobHdr probe = { GPU_JOB_MAGIC, GPU_OP_FILL, 1, 1, 0, 1, 0 };
    GpuRspHdr reply;
    int64_t value;
    gpu_transport_state.timeout = g_tsc_hz * 3;
    if (gpu_wave_transport(0, &gpu_transport_state, &probe, 0, 0, &value, &reply)) {
        g_gpu_vendor = 0x10de;
        g_gpu_backend = GPU_BACKEND_CUDA;
        g_gpu_ready = 1;
        return;
    }
    for (bus = 0; bus < 8; bus++) {
        for (slot = 0; slot < 32; slot++) {
            for (func = 0; func < 8; func++) {
                uint32_t id = pci_read(bus, slot, func, 0x00);
                uint32_t cls;
                uint16_t vendor, device;
                uint8_t base;
                if (id == 0xFFFFFFFFu) {
                    if (func == 0) break;
                    continue;
                }
                vendor = (uint16_t)id;
                device = (uint16_t)(id >> 16);
                cls = pci_read(bus, slot, func, 0x08);
                base = (uint8_t)(cls >> 24);
                if (base != 0x03 && vendor != 0x10DE) {
                    if (func == 0 && ((pci_read(bus, slot, 0, 0x0C) >> 16) & 0x80u) == 0) break;
                    continue;
                }
                if (!g_gpu_vendor || vendor == 0x10DE) {
                    g_gpu_vendor = vendor;
                    g_gpu_device = device;
                    g_gpu_vram = pci_bar_size(bus, slot, func, 0x10);
                    if (vendor == 0x10DE && gpu_bind_cuda(bus, slot, func) == 0) {
                        g_gpu_backend = GPU_BACKEND_CUDA;
                        g_gpu_ready = 1;
                    }
                }
                if (func == 0 && ((pci_read(bus, slot, 0, 0x0C) >> 16) & 0x80u) == 0) break;
            }
        }
    }
}

static uint64_t gpu_elapsed_us(uint64_t started) {
    return (rdtsc() - started) * 1000000ull / g_tsc_hz;
}

static uint64_t gpu_dispatch_job(void) {
    uint32_t op = (uint32_t)*slot64(GPU_OFF + GPU_SLOT_OP);
    uint64_t count = *slot64(GPU_OFF + GPU_SLOT_N);
    uint32_t n = (uint32_t)count;
    uint32_t rules = (uint32_t)*slot64(GPU_OFF + GPU_SLOT_RULES);
    int64_t start = (int64_t)*slot64(GPU_OFF + GPU_SLOT_START);
    int64_t step = (int64_t)*slot64(GPU_OFF + GPU_SLOT_STEP);
    uint64_t aoff = *slot64(GPU_OFF + GPU_SLOT_A);
    uint64_t boff = *slot64(GPU_OFF + GPU_SLOT_B);
    uint64_t coff = *slot64(GPU_OFF + GPU_SLOT_C);
    GpuJobHdr job = { GPU_JOB_MAGIC, op, n, 0, rules, start, step };
    GpuRspHdr reply;
    int64_t result = 0;
    int used = 0;
    const uint64_t started = rdtsc();
    *slot64(GPU_OFF + GPU_SLOT_USED) = 0;
    *slot64(GPU_OFF + GPU_SLOT_TIME_US) = 0;
    *slot64(GPU_OFF + GPU_SLOT_BRIDGE_US) = 0;
    if (op == GPU_OP_PROBE) {
        gpu_publish_iface();
        return *slot64(GPU_OFF + GPU_SLOT_DEVREADY);
    }

    if (count > GPU_JOB_MAX_N || op < GPU_OP_RULE || op > GPU_OP_PIXFILL) {
        gpu_publish_vec(gpu_c, 0);
        return 0;
    }
    if (op == GPU_OP_RULE)
        job.op = (uint32_t)gpu_wave_cpu(op, n, rules, aoff, gpu_a, gpu_b, 0);
    const int pixels = job.op == GPU_OP_PIXFILL;
    const int needs_a = job.op != GPU_OP_FILL && !pixels;
    const int needs_b = gpu_job_needs_b(job.op);
    const int vector = gpu_job_has_vector(job.op);
    const uint64_t dst = needs_a ? coff : aoff;
    const size_t bytes = (size_t)n * (pixels ? 4 : 8);
    const int64_t *a = gpu_a, *b = gpu_b;
    if (op != GPU_OP_RULE) {
        if ((needs_a && !ksvc_linear_ok(aoff, bytes)) ||
            (needs_b && !ksvc_linear_ok(boff, bytes)) ||
            (vector && !ksvc_linear_ok(dst, bytes))) {
            gpu_publish_vec(gpu_c, 0);
            return 0;
        }
        if (needs_a) a = wave_i64(aoff);
        if (needs_b) b = wave_i64(boff);
    }
    const int device = g_gpu_ready && gpu_transport_state.ready > 0 &&
                       *slot64(GPU_OFF + GPU_SLOT_ON);
    job.local = gpu_workgroup_for(n);
    if (device && gpu_min_batch && job.local && n >= gpu_min_batch) {
        const uint64_t transfer_started = rdtsc();
        used = (int)gpu_wave_transport(1, &gpu_transport_state, &job, needs_a ? a : 0,
                                       needs_b ? b : 0, vector ? gpu_c : 0, &reply);
        *slot64(GPU_OFF + GPU_SLOT_BRIDGE_US) = gpu_elapsed_us(transfer_started);
        if (gpu_transport_state.ready <= 0) {
            gpu_probe();
            gpu_publish_iface();
        }
    }
    if (pixels) {
        if (used) kmemcpy(M + dst, gpu_c, bytes);
        else gpu_wave_cpu(job.op, n, start, step, 0, 0, M + dst);
        *slot64(GPU_OFF + GPU_SLOT_RESULT) = (uint32_t)start;
    } else {
        if (used) result = reply.result;
        else result = gpu_wave_cpu(job.op, n, start, step, a, b, gpu_c);
        if (vector) {
            if (op != GPU_OP_RULE) kmemcpy(M + dst, gpu_c, bytes);
            gpu_publish_vec(gpu_c, n);
        } else {
            *slot64(GPU_OFF + GPU_SLOT_RESULT) = (uint64_t)result;
        }
    }
    *slot64(GPU_OFF + GPU_SLOT_USED) = (uint64_t)used;
    *slot64(GPU_OFF + GPU_SLOT_TIME_US) = gpu_elapsed_us(started);
    return *slot64(GPU_OFF + GPU_SLOT_RESULT);
}

uint64_t wave_gpu_dispatch(void) {
    kern_lock();
    uint64_t result = gpu_dispatch_job();
    kern_unlock();
    return result;
}

/* Sector I/O for the boot disk. VALVOL2 containers live in val/vfs.wave. */
#define FS_BOUNCE    0xF00000ull
#define VOL_SUPER    1
#define FD_MAX       32
static char cwd[PATH_MAX] = "/";
static int g_disk_ready;
static int g_disk_backend;
static int vfs_ready;
static uint64_t vfs_result;
static uint64_t vfs_count;
static uint32_t g_vfs_mnt;
static uint32_t g_vfs_auxn;
static uint8_t vfs_io[4096];
static char vfs_path_out[PATH_MAX];
static char vfs_cwd_out[PATH_MAX];
static uint64_t vfs_type_out, vfs_size_out, vfs_perm_out, vfs_owner_out;
static uint64_t vfs_ask(uint64_t nr, uint64_t a, uint64_t b, uint64_t c, const char *p0, const char *p1);
static void copy_user_str(char *dst, uint64_t ptr, size_t cap);
static int user_from_ring(void);
static int user_span_ok(uint64_t ptr, uint64_t n, int wr);
static uint64_t user_addr(uint64_t ptr, uint64_t n, int wr);
int blk_probe(void);
int blk_rw(uint32_t lba, int write, uint8_t *buf);
static uint32_t g_data_lba;
static uint32_t g_data_secs;
static uint32_t g_user = 0;
static uint8_t *vol_bounce = (uint8_t *)(uintptr_t)FS_BOUNCE;

extern int64_t ata_wave_abi(uint64_t mode, uint64_t lba, uint64_t write, uint64_t address,
                             uint64_t reserved_a, uint64_t reserved_b, uint64_t reserved_c);

static int disk_read(uint32_t lba, uint32_t n, uint8_t *dst) {
    for (uint32_t i = 0; i < n; i++) {
        if (g_disk_backend) {
            if (blk_rw(lba + i, 0, dst + i * 512) != 0) return -1;
        } else if (ata_wave_abi(1, lba + i, 0, (uintptr_t)(dst + i * 512), 0, 0, 0) != 0) return -1;
    }
    return 0;
}
static int disk_write(uint32_t lba, uint32_t n, const uint8_t *src) {
    for (uint32_t i = 0; i < n; i++) {
        kmemcpy(vol_bounce, src + i * 512, 512);
        if (g_disk_backend) {
            if (blk_rw(lba + i, 1, vol_bounce) != 0) return -1;
        } else if (ata_wave_abi(1, lba + i, 1, (uintptr_t)vol_bounce, 0, 0, 0) != 0) return -1;
    }
    return 0;
}
typedef struct {
    int used;
    int node;
    uint32_t pos;
    int dir;
    int kind;
    int pend;
    uint32_t owner;
    uint32_t perm;
    uint32_t size;
    char path[PATH_MAX];
} Fd;
static Fd fds[FD_MAX];
#define PIPE_MAX 4
#define PIPE_SZ 4096
typedef struct {
    int used;
    int n;
    int r;
    int w;
    int readers;
    int writers;
    uint8_t buf[PIPE_SZ];
} Pipe;
static Pipe pipes[PIPE_MAX];
static void disk_boot(void) {
    g_data_lba = *(uint32_t *)(uintptr_t)0x8030;
    g_data_secs = *(uint32_t *)(uintptr_t)0x8034;
    g_disk_ready = 0;
    g_disk_backend = 0;
    if (!g_data_lba || g_data_secs < VOL_SUPER + 2) {
        serial_write("Disk none\r\n", 11);
        return;
    }
    if (ata_wave_abi(0, 0, 0, 0, 0, 0, 0)) {
        g_disk_ready = 1;
        serial_write("Disk ata\r\n", 10);
        return;
    }
    g_disk_backend = blk_probe();
    if (g_disk_backend) {
        g_disk_ready = 1;
        if (g_disk_backend == 1) serial_write("Disk ahci\r\n", 11);
        else serial_write("Disk nvme\r\n", 11);
        return;
    }
    serial_write("Disk none\r\n", 11);
}
static int fd_alloc(int node, int dir) {
    for (int i = 3; i < FD_MAX; i++) if (!fds[i].used) {
        fds[i].used = 1;
        fds[i].node = node;
        fds[i].pos = 0;
        fds[i].dir = dir;
        fds[i].kind = 0;
        fds[i].pend = 0;
        return i;
    }
    return -1;
}

int g_in_ksvc;
int g_in_vfs;
int g_in_nsvc;
int g_in_psvc;
static int nsvc_ready;
static int psvc_ready;
static uint32_t g_gid;
static uint64_t nsvc_ask(uint64_t nr, uint64_t a, uint64_t b, uint64_t c);
void smp_prepare(void);
int smp_start(uint32_t id);
int smp_on_ap(void);
int smp_core_free(int core);
void smp_assign(int core, int slot);
void kern_release_all(void);
int kern_depth(void);
int kern_held_by_ap(void);
uint64_t mmu_user_stack_phys(int cpu);
extern uint64_t ap_sys_regs[8][16];
void ap_enter_user(uint64_t rip, uint64_t rsp);
void ap_resume_user(void);
static int svc_pack_load(void);
static int g_ksvc_run;
static int g_crash_busy;
static int g_input_wait;
static uint32_t g_watch_tick;
static int g_watch_hit;
static int g_idle;
uint64_t idle_saved[7];
void watch_kick(void);
void crash_note(uint64_t vec, uint64_t err, uint64_t rip);
void watch_tick(void);
static void idle_run_bg(void);
void idle_back(void);
uint32_t cpu_ticks(void);
static void fd_drop(int fd) {
    if (fd < 0 || fd >= FD_MAX || !fds[fd].used) return;
    if (fds[fd].kind == 1) {
        int p = fds[fd].node;
        if (p >= 0 && p < PIPE_MAX && pipes[p].used) {
            if (fds[fd].pend) pipes[p].writers--;
            else pipes[p].readers--;
            if (pipes[p].readers <= 0 && pipes[p].writers <= 0) pipes[p].used = 0;
        }
    }
    fds[fd].used = 0;
    fds[fd].kind = 0;
}

static int fd_dup_to(int old, int neu) {
    if (old < 0 || old >= FD_MAX || neu < 0 || neu >= FD_MAX) return -1;
    if (old >= 3 && !fds[old].used) return -1;
    if (old < 3 && !fds[old].used) return -1;
    if (neu < 3 && fds[neu].used) fd_drop(neu);
    else if (neu >= 3 && fds[neu].used) fd_drop(neu);
    fds[neu] = fds[old];
    fds[neu].used = 1;
    if (fds[neu].kind == 1) {
        int p = fds[neu].node;
        if (p >= 0 && p < PIPE_MAX && pipes[p].used) {
            if (fds[neu].pend) pipes[p].writers++;
            else pipes[p].readers++;
        }
    }
    return neu;
}

static uint64_t pipe_read(int p, uint8_t *buf, uint64_t n) {
    uint64_t i = 0;
    if (p < 0 || p >= PIPE_MAX || !pipes[p].used || !buf) return (uint64_t)-1;
    while (i < n) {
        while (pipes[p].n == 0) {
            if (pipes[p].writers <= 0) return i;
            time_refresh();
            __asm__ volatile("sti; hlt");
        }
        buf[i++] = pipes[p].buf[pipes[p].r];
        pipes[p].r = (pipes[p].r + 1) % PIPE_SZ;
        pipes[p].n--;
    }
    return i;
}

static uint64_t pipe_write(int p, const uint8_t *buf, uint64_t n) {
    uint64_t i = 0;
    if (p < 0 || p >= PIPE_MAX || !pipes[p].used || !buf) return (uint64_t)-1;
    while (i < n) {
        while (pipes[p].n >= PIPE_SZ) {
            if (pipes[p].readers <= 0) return i ? i : (uint64_t)-1;
            time_refresh();
            __asm__ volatile("sti; hlt");
        }
        pipes[p].buf[pipes[p].w] = buf[i++];
        pipes[p].w = (pipes[p].w + 1) % PIPE_SZ;
        pipes[p].n++;
    }
    return i;
}

static int sys_pipe(uint64_t dstp) {
    int p, rfd, wfd;
    uint64_t *dst = (uint64_t *)(uintptr_t)wave_ptr(dstp);
    if (!dst) return -1;
    for (p = 0; p < PIPE_MAX; p++) if (!pipes[p].used) break;
    if (p >= PIPE_MAX) return -1;
    rfd = fd_alloc(-1, 0);
    wfd = fd_alloc(-1, 0);
    if (rfd < 0 || wfd < 0) {
        if (rfd >= 0) fds[rfd].used = 0;
        if (wfd >= 0) fds[wfd].used = 0;
        return -1;
    }
    pipes[p].used = 1;
    pipes[p].n = pipes[p].r = pipes[p].w = 0;
    pipes[p].readers = 1;
    pipes[p].writers = 1;
    fds[rfd].kind = 1;
    fds[rfd].node = p;
    fds[rfd].pend = 0;
    fds[wfd].kind = 1;
    fds[wfd].node = p;
    fds[wfd].pend = 1;
    dst[0] = (uint64_t)rfd;
    dst[1] = (uint64_t)wfd;
    return 0;
}

static void stdio_restore(void) {
    if (fds[0].used) fd_drop(0);
    if (fds[1].used) fd_drop(1);
}

/* ---- input ---- */
int blk_scan(void);
int blk_rw_ahci(uint32_t lba, int write, uint8_t *buf);
int blk_rw_nvme(uint32_t lba, int write, uint8_t *buf);
static char keymap(uint8_t sc) {
    static const char map[128] = {
        0,27,'1','2','3','4','5','6','7','8','9','0','-','=',8,
        '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
        0,'a','s','d','f','g','h','j','k','l',';','\'','`',
        0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' '
    };
    if (sc & 0x80) return 0;
    if (sc < 128) return map[sc];
    return 0;
}
int cpu_kbd_get(void);
uint32_t mmio_r32(uint64_t addr);
void mmio_w32(uint64_t addr, uint32_t v);
uint64_t mmio_r64(uint64_t addr);
void mmio_w64(uint64_t addr, uint64_t v);
static uint64_t rd_mem64(uint64_t off) {
    return *(uint64_t *)(M + off);
}
static void usb_hid_requeue(void) {
    uint32_t slot = rd32(0x3088);
    uint32_t dci = rd32(0x308C);
    uint32_t idx = rd32(0x30AC);
    uint32_t cycle = rd32(0x30B0);
    uint64_t ring = 0x1480000ull + ((uint64_t)slot * 32ull + dci) * 256ull;
    uint64_t trb;
    if (!slot || !dci) return;
    if (idx == 15) {
        trb = ring + 240;
        mmio_w32(trb, (uint32_t)ring);
        mmio_w32(trb + 4, 0);
        mmio_w32(trb + 8, 0);
        mmio_w32(trb + 12, 6144 + 2 + cycle);
        idx = 0;
        cycle ^= 1u;
    }
    trb = ring + (uint64_t)idx * 16ull;
    mmio_w32(trb, 0x1451000);
    mmio_w32(trb + 4, 0);
    mmio_w32(trb + 8, 8);
    mmio_w32(trb + 12, 1024 + 32 + cycle);
    mmio_w32(rd_mem64(0x3094) + (uint64_t)slot * 4ull, dci);
    wr32(0x30AC, idx + 1);
    wr32(0x30B0, cycle);
}
static void usb_hid_poll(void) {
    uint32_t evt_i, cycle, n;
    uint64_t rt;
    if (rd32(0x3090) != 1) return;
    rt = rd_mem64(0x309C);
    evt_i = rd32(0x30A4);
    cycle = rd32(0x30A8);
    for (n = 0; n < 16; n++) {
        uint64_t trb = 0x1442000ull + (uint64_t)evt_i * 16ull;
        uint32_t ctrl = mmio_r32(trb + 12);
        uint32_t typ, slot, dci;
        if ((ctrl & 1u) != cycle) break;
        typ = (ctrl >> 10) & 63u;
        slot = ctrl >> 24;
        dci = (ctrl >> 16) & 31u;
        if (typ == 32 && rd32(0x30C8) && slot == rd32(0x30B4) && dci == rd32(0x30B8)) break;
        evt_i++;
        if (evt_i == 16) {
            evt_i = 0;
            cycle ^= 1u;
        }
        mmio_w64(rt + 56, 0x1442000ull + (uint64_t)evt_i * 16ull + 8ull);
        wr32(0x30A4, evt_i);
        wr32(0x30A8, cycle);
        if (typ == 32 && slot == rd32(0x3088) && dci == rd32(0x308C)) usb_hid_requeue();
    }
}
static int usb_hid_get(void) {
    static uint8_t prev;
    uint8_t *rep;
    uint8_t key, mods;
    char c;
    usb_hid_poll();
    if (!rd32(0x3088)) return -1;
    rep = (uint8_t *)(uintptr_t)0x1451000ull;
    key = rep[2];
    mods = rep[0];
    if (!key || key == prev) {
        prev = key;
        return -1;
    }
    prev = key;
    c = 0;
    if (key >= 4 && key <= 29) c = (char)('a' + key - 4);
    else if (key >= 30 && key <= 38) c = (char)('1' + key - 30);
    else if (key == 39) c = '0';
    else if (key == 40) c = '\n';
    else if (key == 42) c = 8;
    else if (key == 44) c = ' ';
    if (c >= 'a' && c <= 'z' && (mods & 0x22)) c = (char)(c - 32);
    return c ? (unsigned char)c : -1;
}
void cpu_kbd_push(uint8_t c);
static void input_echo(int c) {
    if (rd32(0x30C0) == 0) return;
    serial_putc((char)c);
}
void input_tick(void) {
    int k, n;
    if (rd32(0x30C8) == 0) return;
    for (n = 0; n < 16 && (inb(0x3FD) & 1); n++) {
        int c = inb(0x3F8);
        if (c == '\r') c = '\n';
        cpu_kbd_push((uint8_t)c);
    }
    k = usb_hid_get();
    if (k >= 0) cpu_kbd_push((uint8_t)k);
}
static int read_byte(void) {
    g_input_wait = 1;
    for (;;) {
        int k;
        time_refresh();
        __asm__ volatile("sti");
        if (rd32(0x30C8) == 0 && (inb(0x3FD) & 1)) {
            int c = inb(0x3F8);
            if (c == '\r') c = '\n';
            input_echo(c);
            g_input_wait = 0;
            return c;
        }
        k = cpu_kbd_get();
        if (k >= 0) {
            input_echo(k);
            g_input_wait = 0;
            return k;
        }
        if (rd32(0x30C8) == 0) {
            k = usb_hid_get();
            if (k >= 0) {
                input_echo(k);
                g_input_wait = 0;
                return k;
            }
        }
        idle_run_bg();
        /* Preempt returns from the timer IRQ with interrupts still off. */
        if (!smp_on_ap()) { kern_release_all(); }
        __asm__ volatile("sti; hlt");
        if (!smp_on_ap()) { kern_lock(); }
    }
}

/* ---- lang dispatch subset ---- */
uint64_t wave_lang_dispatch(void) {
    uint64_t op = *slot64(LANG_OFF + 0x18);
    uint64_t result = 0;
    if (op == 70 || op == 71 || op == 86) result = 3;
    else if (op == 72) result = 0;
    else if (op == 73) {
        uint32_t flags = 0;
        if (rd32(0x1014)) flags |= 1;
        if (rd32(0x200C)) flags |= 2;
        flags |= 4 | 8;
        wr32(0x3018, flags);
        result = flags;
    } else if (op == 74) {
        time_refresh();
        result = rd32(0x1014) ? rd32(0x3018) : 0;
        if (!result && rd32(0x1014)) result = 15;
    } else if (op == 75) { time_refresh(); result = rd32(0x3000); }
    else if (op == 82) { time_refresh(); result = rd32(0x3004); }
    else if (op == 76) result = rd32(0x1004);
    else if (op == 77) result = rd32(0x1008);
    else if (op == 78) result = rd32(0x1014);
    else if (op == 85) {
        time_refresh();
        if (!rd32(0x200C)) {
            wr32(0x2000, 0x2100);
            wr32(0x2004, 0);
            wr32(0x2008, 0);
            wr32(0x200C, 1);
        }
        result = rd32(0x1014);
    } else if (op == 79) {
        uint32_t fb = rd32(0x1000);
        uint32_t pitch = rd32(0x100C);
        uint32_t x = (uint32_t)*slot64(LANG_OFF + 0x80);
        uint32_t y = (uint32_t)*slot64(LANG_OFF + 0x88);
        uint32_t color = (uint32_t)*slot64(LANG_OFF + 0x90);
        if (fb && pitch) *(uint32_t *)(uintptr_t)(fb + y * pitch + x * 4) = color;
        result = 1;
    } else if (op == 110) {
        gl_init_vbe();
        gpu_publish_iface();
        result = (uint64_t)g_gl_ready;
    } else if (op == 111) {
        gl_clear_vbe((uint32_t)*slot64(LANG_OFF + 0x80));
    } else if (op == 112) {
        g_gl_vx = (int)*slot64(LANG_OFF + 0x80);
        g_gl_vy = (int)*slot64(LANG_OFF + 0x90);
        g_gl_vw = (int)*slot64(LANG_OFF + 0xA0);
        g_gl_vh = (int)*slot64(LANG_OFF + 0xB0);
    } else if (op == 113) {
        gl_rect_vbe((int)*slot64(LANG_OFF + 0x80), (int)*slot64(LANG_OFF + 0x90),
                    (int)*slot64(LANG_OFF + 0xA0), (int)*slot64(LANG_OFF + 0xB0),
                    (uint32_t)*slot64(LANG_OFF + 0xC0));
    } else if (op == 114) {
        result = (uint64_t)g_gl_ready;
    } else if (op == 115) {
        result = (uint64_t)g_gl_ready;
    }
    *slot64(LANG_OFF + 0x28) = result;
    *slot64(LANG_OFF + 0x30) = 0;
    return result;
}

/* ---- syscalls ---- */
static uint64_t sys_open(const char *path, uint64_t flags) {
    if (!path) return (uint64_t)-1;
    if (vfs_ready) {
        char pbuf[PATH_MAX];
        uint64_t node;
        int fd, dir;
        copy_user_str(pbuf, (uint64_t)(uintptr_t)path, sizeof(pbuf));
        node = vfs_ask(2, 0, flags, 0, pbuf, cwd);
        if ((int64_t)node < 0) return (uint64_t)-1;
        dir = vfs_type_out == 2;
        fd = fd_alloc((int)node, dir);
        if (fd < 0) return (uint64_t)-1;
        fds[fd].owner = (uint32_t)vfs_owner_out;
        fds[fd].perm = (uint32_t)vfs_perm_out;
        fds[fd].size = (uint32_t)vfs_size_out;
        kstrcpy(fds[fd].path, vfs_path_out);
        return (uint64_t)fd;
    }
    return (uint64_t)-1;
}

static uint64_t sys_read(uint64_t fd, uint8_t *buf, uint64_t n) {
    if (fd == 0 && !fds[0].used) {
        uint64_t i = 0;
        while (i < n) {
            buf[i++] = (uint8_t)read_byte();
            if (buf[i - 1] == '\n' || buf[i - 1] == '\r') break;
        }
        return i;
    }
    if (fd >= FD_MAX || !fds[fd].used || fds[fd].dir) return (uint64_t)-1;
    if (fds[fd].kind == 1) return pipe_read(fds[fd].node, buf, n);
    if (vfs_ready) {
        uint64_t got;
        if (n > 4096) n = 4096;
        vfs_count = n;
        got = vfs_ask(0, 0, (uint64_t)fds[fd].node, fds[fd].pos, fds[fd].path, cwd);
        if ((int64_t)got < 0) return (uint64_t)-1;
        if (got > n) got = n;
        kmemcpy(buf, vfs_io, (size_t)got);
        fds[fd].pos += (uint32_t)got;
        return got;
    }
    return (uint64_t)-1;
}

static uint64_t sys_write(uint64_t fd, const uint8_t *buf, uint64_t n) {
    if ((fd == 1 || fd == 2) && !fds[fd].used) {
        serial_write((const char *)buf, (size_t)n);
        return n;
    }
    if (fd >= FD_MAX || !fds[fd].used || fds[fd].dir) return (uint64_t)-1;
    if (fds[fd].kind == 1) return pipe_write(fds[fd].node, buf, n);
    if (vfs_ready) {
        uint64_t wrote;
        if (n > 4096) n = 4096;
        vfs_count = n;
        kmemcpy(vfs_io, buf, (size_t)n);
        wrote = vfs_ask(1, 0, (uint64_t)fds[fd].node, fds[fd].pos, fds[fd].path, cwd);
        if ((int64_t)wrote < 0) return (uint64_t)-1;
        fds[fd].pos += (uint32_t)wrote;
        if (fds[fd].pos > fds[fd].size) fds[fd].size = fds[fd].pos;
        return wrote;
    }
    return (uint64_t)-1;
}

static void os_boot(void);
#define SAVE_CODE 0x1000000ull
#define SAVE_MEM  0x1100000ull
#define SAVE_CODE_N 0x100000u
#define PAYLOAD_PARK 0x2000000ull
#define PAYLOAD_MAX  0x400000u
static int g_nest;
static uint32_t g_code_bytes;
static uint32_t g_save_bytes;
static uint64_t g_exit_status;
uint64_t g_child_rc;
int g_resume_parent;
uint64_t cur_regs[16];
uint64_t child_sys_regs[16];
uint64_t parent_regs[16];
static char exec_a0[PATH_MAX], exec_a1[PATH_MAX], exec_a2[PATH_MAX], exec_a3[PATH_MAX];
static Fd saved_fds[FD_MAX];
static char saved_cwd[PATH_MAX];

static void copy_user_str(char *dst, uint64_t ptr, size_t cap) {
    const char *s;
    size_t i = 0;
    dst[0] = 0;
    if (!ptr || !cap) return;
    if (user_from_ring()) {
        ptr = user_addr(ptr, 1, 0);
        if (!ptr) return;
    }
    s = (const char *)(uintptr_t)ptr;
    while (i + 1 < cap) {
        if (user_from_ring() && !user_span_ok(ptr + i, 1, 0)) { dst[0] = 0; return; }
        if (!s[i]) break;
        dst[i] = s[i];
        i++;
    }
    dst[i] = 0;
}
static int ends_wave(const char *s) {
    size_t n = kstrlen(s);
    return n >= 5 && s[n - 5] == '.' && s[n - 4] == 'w' && s[n - 3] == 'a' && s[n - 2] == 'v' && s[n - 1] == 'e';
}
static int has_wave0(const char *s) {
    for (; *s; s++) if (s[0] == 'w' && s[1] == 'a' && s[2] == 'v' && s[3] == 'e' && s[4] == '0') return 1;
    return 0;
}
static void publish_dispatch(void) {
    *slot64(GPU_OFF + GPU_SLOT_DISPATCH) = (uint64_t)(uintptr_t)wave_gpu_dispatch;
    *slot64(GPU_OFF + GPU_SLOT_READY) = 1;
    *slot64(FATE_OFF + 0x08) = (uint64_t)(uintptr_t)wave_fate_dispatch;
    *slot64(FATE_OFF + 0x10) = 1;
    *slot64(TILE_OFF + 0x08) = (uint64_t)(uintptr_t)wave_tile_dispatch;
    *slot64(TILE_OFF + 0x10) = 1;
    *slot64(LANG_OFF + 0x08) = (uint64_t)(uintptr_t)wave_lang_dispatch;
    *slot64(LANG_OFF + 0x10) = 1;
}
static int load_wave_file(const char *path, uint32_t *entry_out) {
    if (!vfs_ready) return -1;
    {
        uint64_t node, size, off = 0;
        uint8_t hdr[16];
        uint16_t entry;
        uint32_t payload;
        node = vfs_ask(2, 0, 0, 0, path, cwd);
        if ((int64_t)node < 0) return -1;
        size = vfs_size_out;
        if (size < 16 || size > SAVE_CODE_N + 16) return -1;
        vfs_count = size < 4096 ? size : 4096;
        if (vfs_ask(0, 0, node, 0, path, cwd) == (uint64_t)-1) return -1;
        /* First chunk carries the Wave header. */
        {
            uint64_t got = vfs_result;
            if (got < 16) return -1;
            kmemcpy(hdr, vfs_io, 16);
            if (hdr[0] != 'W' || hdr[1] != 'A' || hdr[2] != 'V' || hdr[3] != 'E') return -1;
            entry = (uint16_t)hdr[6] | ((uint16_t)hdr[7] << 8);
            if (entry < 16 || entry > size) return -1;
            payload = (uint32_t)size - 16;
            if (got > 16) {
                uint64_t n = got - 16;
                if (n > payload) n = payload;
                kmemcpy((void *)(uintptr_t)CODE_BASE, vfs_io + 16, (size_t)n);
                off = n;
            }
        }
        while (off < payload) {
            uint64_t chunk = payload - off;
            if (chunk > 4096) chunk = 4096;
            vfs_count = chunk;
            if (vfs_ask(0, 0, node, 16 + off, path, cwd) == (uint64_t)-1) return -1;
            if (vfs_result == 0 || vfs_result > chunk) return -1;
            kmemcpy((void *)(uintptr_t)(CODE_BASE + off), vfs_io, (size_t)vfs_result);
            off += vfs_result;
        }
        g_code_bytes = payload;
        *entry_out = (uint32_t)(entry - 16);
        return 0;
    }
}

#define PROC_MAX 32
#define PROC_BASE 0x4000000ull
#define CAP_HW 1u
#define CAP_ADMIN 2u
#define PST_FREE 0
#define PST_RUN 1
#define PST_WAIT 2
#define PST_ZOMBIE 3
#define PST_STOP 4

typedef struct {
    uint32_t pid;
    uint32_t ppid;
    uint32_t uid;
    uint32_t caps;
    uint32_t state;
    uint32_t pool;
    uint64_t code_phys;
    uint64_t mem_phys;
    uint64_t exit_status;
    uint32_t core;
} Proc;

static Proc procs[PROC_MAX];
static int g_proc_lim = 2;
static int g_cur;
static uint32_t g_next_pid = 2;
static int g_session;
int g_ring3;

static int user_from_ring(void) {
    return g_ring3 && !g_in_vfs && !g_in_nsvc && !g_in_psvc;
}

static int user_span_ok(uint64_t ptr, uint64_t n, int wr) {
    return (int)ksvc_wave_abi(KSVC_USER_SPAN, ptr, n, (uint64_t)wr, 0, 0, 0);
}

static uint64_t user_addr(uint64_t ptr, uint64_t n, int wr) {
    if (!user_from_ring()) return ptr;
    return ksvc_wave_abi(KSVC_USER_ADDR, ptr, n, (uint64_t)wr, 0, 0, 0);
}

#define KSVC_CODE 0x3000000ull
#define KSVC_MEM  0x3200000ull
#define KSVC_MB   0x3E000ull
#define VFS_CODE  0x3400000ull
#define VFS_MEM   0x3600000ull
#define VFS_MB    0x3E000ull
#define VFS_IO    0x40000ull
static int ksvc_ready;
uint32_t ksvc_entry;
uint64_t ksvc_ret_rsp;
uint64_t ksvc_saved_regs[6];
static uint64_t ksvc_caller_regs[16];
static uint64_t ksvc_result;
static char ksvc_p0[PATH_MAX], ksvc_p1[PATH_MAX];
static int ksvc_saved_ring;
static int ksvc_saved_cur;
static int ksvc_saved_nest;
static uint64_t ksvc_fd_owner, ksvc_fd_perm, ksvc_fd_kind, ksvc_fd_used;
uint32_t vfs_entry;
uint64_t vfs_ret_rsp;
uint64_t vfs_saved_regs[6];
static uint64_t vfs_caller_regs[16];
static int vfs_saved_ring;
static int vfs_saved_cur;

void mmu_map_os(void);
void mmu_map_proc(uint64_t code_phys, uint64_t mem_phys);

static void ksvc_map_caller(void) {
    if (ksvc_saved_nest && ksvc_saved_cur > 0)
        mmu_map_proc(procs[ksvc_saved_cur].code_phys, procs[ksvc_saved_cur].mem_phys);
    else
        mmu_map_os();
}

static void ksvc_boot_mem(void) {
    kmemset(M, 0, MEM_SIZE);
    wr32(0x2000, 0x2100);
    wr32(0x2004, 0);
    wr32(0x2008, 0);
    wr32(0x200C, 1);
    wr32(0x3010, 3);
    wr32(0x3014, 0);
    wr32(0x3028, 64);
    wr32(0x302C, 64);
    *(uint64_t *)(M + 0x3020) = (uint64_t)(uintptr_t)wave_os_refresh;
    publish_dispatch();
}

__attribute__((naked)) void ksvc_enter(void) {
    __asm__ volatile(
        "movq %%rbx, ksvc_saved_regs+0(%%rip)\n"
        "movq %%rbp, ksvc_saved_regs+8(%%rip)\n"
        "movq %%r12, ksvc_saved_regs+16(%%rip)\n"
        "movq %%r13, ksvc_saved_regs+24(%%rip)\n"
        "movq %%r14, ksvc_saved_regs+32(%%rip)\n"
        "movq %%r15, ksvc_saved_regs+40(%%rip)\n"
        "movq %%rsp, ksvc_ret_rsp(%%rip)\n"
        "leaq ksvc_wave_stack+16384(%%rip), %%rsp\n"
        "movq $1, (%%rsp)\n"
        "movq $0x600000, 8(%%rsp)\n"
        "movq $0, 16(%%rsp)\n"
        "mov ksvc_entry(%%rip), %%eax\n"
        "add $0x401000, %%rax\n"
        "jmp *%%rax\n"
        : : : "memory");
}

__attribute__((naked)) void ksvc_leave(void) {
    __asm__ volatile(
        "movq ksvc_saved_regs+0(%%rip), %%rbx\n"
        "movq ksvc_saved_regs+8(%%rip), %%rbp\n"
        "movq ksvc_saved_regs+16(%%rip), %%r12\n"
        "movq ksvc_saved_regs+24(%%rip), %%r13\n"
        "movq ksvc_saved_regs+32(%%rip), %%r14\n"
        "movq ksvc_saved_regs+40(%%rip), %%r15\n"
        "movq ksvc_ret_rsp(%%rip), %%rsp\n"
        "ret\n"
        : : : "memory");
}

static uint64_t ksvc_decide(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint8_t *km;
    if (!ksvc_ready || g_in_ksvc) return (uint64_t)-1;
    ksvc_saved_ring = g_ring3;
    ksvc_saved_cur = g_cur;
    ksvc_saved_nest = g_nest;
    kmemcpy(ksvc_caller_regs, g_ring3 ? child_sys_regs : cur_regs, sizeof(cur_regs));
    ksvc_p0[0] = ksvc_p1[0] = 0;
    ksvc_fd_owner = ksvc_fd_perm = ksvc_fd_kind = ksvc_fd_used = 0;
    if (nr == 2 || nr == 4 || nr == 80 || nr == 82 || nr == 83 || nr == 84 || nr == 87 || nr == 92) {
        copy_user_str(ksvc_p0, a, sizeof(ksvc_p0));
        if (!ksvc_p0[0]) return (uint64_t)-1;
    }
    if (nr == 82) {
        copy_user_str(ksvc_p1, b, sizeof(ksvc_p1));
        if (!ksvc_p1[0]) return (uint64_t)-1;
    }
    if (nr == 97) {
        uint64_t path = wave_ptr(b);
        if (user_from_ring() && !user_span_ok(path, 1, 0)) return (uint64_t)-1;
        copy_user_str(ksvc_p0, path, sizeof(ksvc_p0));
        if (!ksvc_p0[0]) return (uint64_t)-1;
    }
    if (nr == 217) {
        uint64_t qp = a;
        if (!user_from_ring() && qp && qp < MEM_SIZE) qp += MEM_BASE;
        copy_user_str(ksvc_p0, qp, sizeof(ksvc_p0));
        if (!ksvc_p0[0]) return (uint64_t)-1;
    }
    if (nr == 1) {
        if (a < FD_MAX && fds[a].used) {
            ksvc_fd_used = 1;
            ksvc_fd_kind = (uint64_t)fds[a].kind;
            if (fds[a].kind == 0) {
                ksvc_fd_owner = fds[a].owner;
                ksvc_fd_perm = fds[a].perm;
            }
        }
    }
    mmu_map_proc(KSVC_CODE, KSVC_MEM);
    ksvc_boot_mem();
    km = (uint8_t *)(uintptr_t)MEM_BASE;
    *(uint64_t *)(km + KSVC_MB + 0) = nr;
    *(uint64_t *)(km + KSVC_MB + 8) = a;
    *(uint64_t *)(km + KSVC_MB + 16) = b;
    *(uint64_t *)(km + KSVC_MB + 24) = c;
    *(uint64_t *)(km + KSVC_MB + 32) = ksvc_fd_owner;
    *(uint64_t *)(km + KSVC_MB + 40) = ksvc_fd_perm;
    *(uint64_t *)(km + KSVC_MB + 48) = ksvc_fd_kind;
    *(uint64_t *)(km + KSVC_MB + 56) = ksvc_fd_used;
    kstrcpy((char *)(km + KSVC_MB + 64), ksvc_p0);
    kstrcpy((char *)(km + KSVC_MB + 256), ksvc_p1);
    g_in_ksvc = 1;
    g_ksvc_run = 1;
    g_ring3 = 0;
    ksvc_result = (uint64_t)-1;
    ksvc_enter();
    g_ksvc_run = 0;
    g_in_ksvc = 0;
    g_ring3 = ksvc_saved_ring;
    g_cur = ksvc_saved_cur;
    ksvc_map_caller();
    /* Ring 3 cannot call kernel helpers. Leave the child dispatch slots empty. */
    if (!ksvc_saved_ring) publish_dispatch();
    kmemcpy(ksvc_saved_ring ? child_sys_regs : cur_regs, ksvc_caller_regs, sizeof(cur_regs));
    return ksvc_result;
}

static void vfs_map_caller(void) {
    /* g_in_ksvc stays set while the caller syscall runs after policy.
       Only a live ksvc image should be remapped here. */
    if (g_ksvc_run)
        mmu_map_proc(KSVC_CODE, KSVC_MEM);
    else if (vfs_saved_cur > 0)
        mmu_map_proc(procs[vfs_saved_cur].code_phys, procs[vfs_saved_cur].mem_phys);
    else
        mmu_map_os();
}

static void vfs_boot_mem(void) {
    kmemset(M, 0, MEM_SIZE);
    time_refresh();
    wr32(0x2000, 0x2100);
    wr32(0x2004, 0);
    wr32(0x2008, 0);
    wr32(0x200C, 1);
    wr32(0x3010, 3);
    wr32(0x3014, 0);
    wr32(0x3028, 64);
    wr32(0x302C, 64);
    wr32(0x30FC, g_vfs_mnt);
    wr32(0x3100, g_vfs_auxn);
    *(uint64_t *)(M + 0x3020) = 0;
    publish_dispatch();
}

__attribute__((naked)) void vfs_enter(void) {
    __asm__ volatile(
        "movq %%rbx, vfs_saved_regs+0(%%rip)\n"
        "movq %%rbp, vfs_saved_regs+8(%%rip)\n"
        "movq %%r12, vfs_saved_regs+16(%%rip)\n"
        "movq %%r13, vfs_saved_regs+24(%%rip)\n"
        "movq %%r14, vfs_saved_regs+32(%%rip)\n"
        "movq %%r15, vfs_saved_regs+40(%%rip)\n"
        "movq %%rsp, vfs_ret_rsp(%%rip)\n"
        "leaq vfs_wave_stack+16384(%%rip), %%rsp\n"
        "movq $1, (%%rsp)\n"
        "movq $0x600000, 8(%%rsp)\n"
        "movq $0, 16(%%rsp)\n"
        "mov vfs_entry(%%rip), %%eax\n"
        "add $0x401000, %%rax\n"
        "jmp *%%rax\n"
        : : : "memory");
}

__attribute__((naked)) void vfs_leave(void) {
    __asm__ volatile(
        "movq vfs_saved_regs+0(%%rip), %%rbx\n"
        "movq vfs_saved_regs+8(%%rip), %%rbp\n"
        "movq vfs_saved_regs+16(%%rip), %%r12\n"
        "movq vfs_saved_regs+24(%%rip), %%r13\n"
        "movq vfs_saved_regs+32(%%rip), %%r14\n"
        "movq vfs_saved_regs+40(%%rip), %%r15\n"
        "movq vfs_ret_rsp(%%rip), %%rsp\n"
        "ret\n"
        : : : "memory");
}

static uint64_t vfs_ask(uint64_t nr, uint64_t a, uint64_t b, uint64_t c, const char *p0, const char *p1) {
    uint8_t *vm;
    if (!vfs_ready || g_in_vfs) return (uint64_t)-1;
    vfs_saved_ring = g_ring3;
    vfs_saved_cur = g_cur;
    kmemcpy(vfs_caller_regs, g_ring3 ? child_sys_regs : cur_regs, sizeof(cur_regs));
    mmu_map_proc(VFS_CODE, VFS_MEM);
    vfs_boot_mem();
    vm = (uint8_t *)(uintptr_t)MEM_BASE;
    *(uint64_t *)(vm + VFS_MB + 0) = nr;
    *(uint64_t *)(vm + VFS_MB + 8) = a;
    *(uint64_t *)(vm + VFS_MB + 16) = b;
    *(uint64_t *)(vm + VFS_MB + 24) = c;
    *(uint64_t *)(vm + VFS_MB + 32) = g_user;
    *(uint64_t *)(vm + VFS_MB + 56) = vfs_count;
    kstrcpy((char *)(vm + VFS_MB + 64), p0 ? p0 : "");
    kstrcpy((char *)(vm + VFS_MB + 256), p1 ? p1 : cwd);
    if (nr == 1) {
        uint64_t n = vfs_count > 4096 ? 4096 : vfs_count;
        kmemcpy(vm + VFS_IO, vfs_io, (size_t)n);
    }
    g_in_vfs = 1;
    g_ring3 = 0;
    vfs_result = (uint64_t)-1;
    vfs_enter();
    kmemcpy(vfs_io, vm + VFS_IO, sizeof(vfs_io));
    kstrcpy(vfs_path_out, (char *)(vm + VFS_MB + 64));
    kstrcpy(vfs_cwd_out, (char *)(vm + VFS_MB + 256));
    vfs_type_out = *(uint64_t *)(vm + VFS_MB + 40);
    vfs_size_out = *(uint64_t *)(vm + VFS_MB + 48);
    vfs_perm_out = *(uint64_t *)(vm + VFS_MB + 56);
    vfs_owner_out = *(uint64_t *)(vm + VFS_MB + 24);
    g_in_vfs = 0;
    g_ring3 = vfs_saved_ring;
    g_cur = vfs_saved_cur;
    vfs_map_caller();
    /* Ring 3 cannot call kernel helpers. ksvc and pid 1 keep their own slots. */
    if (!vfs_saved_ring) {
        if (!g_ksvc_run)
            *(uint64_t *)(M + 0x3020) = (uint64_t)(uintptr_t)wave_os_refresh;
        publish_dispatch();
    }
    kmemcpy(vfs_saved_ring ? child_sys_regs : cur_regs, vfs_caller_regs, sizeof(cur_regs));
    return vfs_result;
}

#define NSVC_CODE 0x3800000ull
#define NSVC_MEM  0x3A00000ull
#define PSVC_CODE 0x3C00000ull
#define PSVC_MEM  0x3E00000ull
#define SVC_MB    0x3E000ull
#define SVC_IO    0x40000ull
uint32_t nsvc_entry;
uint32_t psvc_entry;
uint64_t nsvc_ret_rsp;
uint64_t psvc_ret_rsp;
uint64_t nsvc_saved_regs[6];
uint64_t psvc_saved_regs[6];
static uint64_t nsvc_caller_regs[16];
static uint64_t psvc_caller_regs[16];
static uint64_t nsvc_result;
static uint64_t psvc_result;
static int nsvc_saved_ring;
static int psvc_saved_ring;
static int nsvc_saved_cur;
static int psvc_saved_cur;
static int nsvc_live;
static char nsvc_name[96];
static uint8_t nsvc_bounce[512];

static int wave_install(const uint8_t *f, uint32_t sz, uint64_t code, uint64_t mem, uint32_t *entry_out) {
    uint16_t entry;
    uint32_t payload;
    if (!f || sz < 16 || f[0] != 'W' || f[1] != 'A' || f[2] != 'V' || f[3] != 'E') return -1;
    entry = (uint16_t)f[6] | ((uint16_t)f[7] << 8);
    if (entry < 16 || entry > sz) return -1;
    payload = sz - 16;
    if (payload == 0 || payload > 0x100000u) return -1;
    kmemset((void *)(uintptr_t)code, 0, 0x200000);
    kmemset((void *)(uintptr_t)mem, 0, MEM_SIZE);
    kmemcpy((void *)(uintptr_t)(code + 0x1000ull), f + 16, payload);
    *entry_out = (uint32_t)(entry - 16);
    return 0;
}

static int svc_pack_load(void) {
    uint32_t pack_lba = *(uint32_t *)(uintptr_t)0x8038;
    uint8_t dir[512];
    uint32_t i, n, lba, bytes, got;
    uint8_t *dst;
    if (!pack_lba || !g_disk_ready) return -1;
    if (disk_read(pack_lba, 1, dir) != 0) return -1;
    if (dir[0] != 'S' || dir[1] != 'V' || dir[2] != 'C' || dir[3] != 'P') return -1;
    n = *(uint32_t *)(dir + 8);
    if (n > 4) n = 4;
    for (i = 0; i < n; i++) {
        uint8_t *rec = dir + 16 + i * 16;
        uint32_t kind = *(uint32_t *)rec;
        lba = *(uint32_t *)(rec + 4);
        bytes = *(uint32_t *)(rec + 8);
        if (!bytes || bytes > 0x100000u) return -1;
        dst = (uint8_t *)(uintptr_t)(0x1800000ull + i * 0x100000ull);
        got = 0;
        while (got < bytes) {
            if (disk_read(lba + got / 512, 1, dst + got) != 0) return -1;
            got += 512;
        }
        if (kind == 1) {
            if (wave_install(dst, bytes, VFS_CODE, VFS_MEM, &vfs_entry) != 0) return -1;
            vfs_ready = 1;
        } else if (kind == 2) {
            if (wave_install(dst, bytes, KSVC_CODE, KSVC_MEM, &ksvc_entry) != 0) return -1;
            ksvc_ready = 1;
        } else if (kind == 3) {
            if (wave_install(dst, bytes, NSVC_CODE, NSVC_MEM, &nsvc_entry) != 0) return -1;
            nsvc_ready = 1;
        } else if (kind == 4) {
            if (wave_install(dst, bytes, PSVC_CODE, PSVC_MEM, &psvc_entry) != 0) return -1;
            psvc_ready = 1;
        }
    }
    return (vfs_ready && ksvc_ready) ? 0 : -1;
}

static void svc_boot_mem(uint64_t mem, int keep) {
    uint8_t *sm = (uint8_t *)(uintptr_t)mem;
    if (!keep) kmemset(sm, 0, MEM_SIZE);
    time_refresh();
    *(uint32_t *)(sm + 0x2000) = 0x2100;
    *(uint32_t *)(sm + 0x3010) = 3;
    *(uint32_t *)(sm + 0x3028) = 64;
    *(uint32_t *)(sm + 0x302C) = 64;
    *(uint32_t *)(sm + 0x3000) = rd32(0x3000);
    *(uint32_t *)(sm + 0x3004) = 1000;
    *(uint64_t *)(sm + 0x3020) = 0;
}

__attribute__((naked)) void nsvc_enter(void) {
    __asm__ volatile(
        "movq %%rbx, nsvc_saved_regs+0(%%rip)\n"
        "movq %%rbp, nsvc_saved_regs+8(%%rip)\n"
        "movq %%r12, nsvc_saved_regs+16(%%rip)\n"
        "movq %%r13, nsvc_saved_regs+24(%%rip)\n"
        "movq %%r14, nsvc_saved_regs+32(%%rip)\n"
        "movq %%r15, nsvc_saved_regs+40(%%rip)\n"
        "movq %%rsp, nsvc_ret_rsp(%%rip)\n"
        "leaq nsvc_wave_stack+16384(%%rip), %%rsp\n"
        "movq $1, (%%rsp)\n"
        "movq $0x600000, 8(%%rsp)\n"
        "movq $0, 16(%%rsp)\n"
        "mov nsvc_entry(%%rip), %%eax\n"
        "add $0x401000, %%rax\n"
        "jmp *%%rax\n"
        : : : "memory");
}
__attribute__((naked)) void nsvc_leave(void) {
    __asm__ volatile(
        "movq nsvc_saved_regs+0(%%rip), %%rbx\n"
        "movq nsvc_saved_regs+8(%%rip), %%rbp\n"
        "movq nsvc_saved_regs+16(%%rip), %%r12\n"
        "movq nsvc_saved_regs+24(%%rip), %%r13\n"
        "movq nsvc_saved_regs+32(%%rip), %%r14\n"
        "movq nsvc_saved_regs+40(%%rip), %%r15\n"
        "movq nsvc_ret_rsp(%%rip), %%rsp\n"
        "ret\n"
        : : : "memory");
}
__attribute__((naked)) void psvc_enter(void) {
    __asm__ volatile(
        "movq %%rbx, psvc_saved_regs+0(%%rip)\n"
        "movq %%rbp, psvc_saved_regs+8(%%rip)\n"
        "movq %%r12, psvc_saved_regs+16(%%rip)\n"
        "movq %%r13, psvc_saved_regs+24(%%rip)\n"
        "movq %%r14, psvc_saved_regs+32(%%rip)\n"
        "movq %%r15, psvc_saved_regs+40(%%rip)\n"
        "movq %%rsp, psvc_ret_rsp(%%rip)\n"
        "leaq psvc_wave_stack+16384(%%rip), %%rsp\n"
        "movq $1, (%%rsp)\n"
        "movq $0x600000, 8(%%rsp)\n"
        "movq $0, 16(%%rsp)\n"
        "mov psvc_entry(%%rip), %%eax\n"
        "add $0x401000, %%rax\n"
        "jmp *%%rax\n"
        : : : "memory");
}
__attribute__((naked)) void psvc_leave(void) {
    __asm__ volatile(
        "movq psvc_saved_regs+0(%%rip), %%rbx\n"
        "movq psvc_saved_regs+8(%%rip), %%rbp\n"
        "movq psvc_saved_regs+16(%%rip), %%r12\n"
        "movq psvc_saved_regs+24(%%rip), %%r13\n"
        "movq psvc_saved_regs+32(%%rip), %%r14\n"
        "movq psvc_saved_regs+40(%%rip), %%r15\n"
        "movq psvc_ret_rsp(%%rip), %%rsp\n"
        "ret\n"
        : : : "memory");
}

static uint64_t nsvc_ask(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint8_t *sm;
    uint64_t n;
    (void)c;
    if (!nsvc_ready || g_in_nsvc || g_in_vfs || g_in_ksvc) return (uint64_t)-1;
    nsvc_saved_ring = g_ring3;
    nsvc_saved_cur = g_cur;
    kmemcpy(nsvc_caller_regs, g_ring3 ? child_sys_regs : cur_regs, sizeof(cur_regs));
    /* Copy caller bytes before the service mapping replaces 0x600000. */
    if (nr == 54) {
        uint64_t name = wave_ptr(a);
        if (user_from_ring() && !user_span_ok(name, 1, 0)) return (uint64_t)-1;
        copy_user_str(nsvc_name, name, sizeof(nsvc_name));
    }
    if (nr == 65) {
        if (a == 0) nsvc_name[0] = 0;
        else {
            uint64_t name = wave_ptr(a);
            if (user_from_ring() && !user_span_ok(name, 1, 0)) return (uint64_t)-1;
            copy_user_str(nsvc_name, name, sizeof(nsvc_name));
        }
    }
    if (nr == 55) kmemcpy(nsvc_bounce, (void *)(uintptr_t)wave_ptr(262144), 3);
    if (nr == 57) {
        n = b;
        if (n > 512) n = 512;
        kmemcpy(nsvc_bounce, (void *)(uintptr_t)wave_ptr(262144), (size_t)n);
    }
    mmu_map_proc(NSVC_CODE, NSVC_MEM);
    svc_boot_mem(NSVC_MEM, nsvc_live);
    publish_dispatch();
    *(uint64_t *)(M + 0x3020) = 0;
    sm = (uint8_t *)(uintptr_t)NSVC_MEM;
    *(uint64_t *)(sm + SVC_MB + 0) = nr;
    *(uint64_t *)(sm + SVC_MB + 8) = a;
    *(uint64_t *)(sm + SVC_MB + 16) = b;
    *(uint64_t *)(sm + SVC_MB + 24) = 512;
    if (nr == 54 || nr == 65) kstrcpy((char *)(sm + SVC_MB + 64), nsvc_name);
    if (nr == 55) {
        n = 3;
        *(uint64_t *)(sm + SVC_MB + 8) = a;
        *(uint64_t *)(sm + SVC_MB + 16) = b & 65535u;
        *(uint64_t *)(sm + SVC_MB + 24) = n;
        *(uint64_t *)(sm + SVC_MB + 32) = (b >> 16) & 65535u;
        kmemcpy(sm + SVC_IO, nsvc_bounce, 3);
    }
    if (nr == 57) {
        n = b;
        if (n > 512) n = 512;
        *(uint64_t *)(sm + SVC_MB + 8) = a;
        *(uint64_t *)(sm + SVC_MB + 24) = n;
        kmemcpy(sm + SVC_IO, nsvc_bounce, (size_t)n);
    }
    if (nr == 58) {
        *(uint64_t *)(sm + SVC_MB + 8) = a;
        *(uint64_t *)(sm + SVC_MB + 16) = b;
        *(uint64_t *)(sm + SVC_MB + 24) = 512;
    }
    g_in_nsvc = 1;
    g_ring3 = 0;
    nsvc_result = (uint64_t)-1;
    nsvc_enter();
    if (nr == 58 || nr == 63) {
        n = nsvc_result;
        if ((int64_t)n > 0) {
            if (n > 512) n = 512;
            kmemcpy(nsvc_bounce, sm + SVC_IO, (size_t)n);
        }
    }
    nsvc_live = 1;
    g_in_nsvc = 0;
    g_ring3 = nsvc_saved_ring;
    g_cur = nsvc_saved_cur;
    if (nsvc_saved_cur > 0) mmu_map_proc(procs[nsvc_saved_cur].code_phys, procs[nsvc_saved_cur].mem_phys);
    else mmu_map_os();
    if ((nr == 58 || nr == 63) && (int64_t)nsvc_result > 0) {
        n = nsvc_result;
        if (n > 512) n = 512;
        kmemcpy((void *)(uintptr_t)wave_ptr(262144), nsvc_bounce, (size_t)n);
    }
    if (!nsvc_saved_ring) publish_dispatch();
    kmemcpy(nsvc_saved_ring ? child_sys_regs : cur_regs, nsvc_caller_regs, sizeof(cur_regs));
    return nsvc_result;
}

static uint64_t psvc_ask(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint8_t *sm;
    (void)c;
    if (!psvc_ready || g_in_psvc || g_in_nsvc || g_in_vfs || g_in_ksvc) return (uint64_t)-1;
    psvc_saved_ring = g_ring3;
    psvc_saved_cur = g_cur;
    kmemcpy(psvc_caller_regs, g_ring3 ? child_sys_regs : cur_regs, sizeof(cur_regs));
    mmu_map_proc(PSVC_CODE, PSVC_MEM);
    svc_boot_mem(PSVC_MEM, 0);
    publish_dispatch();
    *slot64(GPU_OFF + GPU_SLOT_DISPATCH) = 0;
    *slot64(GPU_OFF + GPU_SLOT_READY) = 0;
    wr32(0x30D8, (uint32_t)g_proc_lim);
    sm = (uint8_t *)(uintptr_t)PSVC_MEM;
    *(uint64_t *)(sm + SVC_MB + 0) = nr;
    *(uint64_t *)(sm + SVC_MB + 8) = a;
    *(uint64_t *)(sm + SVC_MB + 16) = b;
    g_in_psvc = 1;
    g_ring3 = 0;
    psvc_result = (uint64_t)-1;
    psvc_enter();
    if (nr == 6 && psvc_result > 0 && psvc_result <= GPU_JOB_MAX_N) {
        kmemcpy(gpu_workgroups, sm + SVC_MB + 64, sizeof(gpu_workgroups));
        gpu_min_batch = (uint32_t)psvc_result;
    }
    g_in_psvc = 0;
    g_ring3 = psvc_saved_ring;
    g_cur = psvc_saved_cur;
    if (psvc_saved_cur > 0) mmu_map_proc(procs[psvc_saved_cur].code_phys, procs[psvc_saved_cur].mem_phys);
    else mmu_map_os();
    if (!psvc_saved_ring) publish_dispatch();
    kmemcpy(psvc_saved_ring ? child_sys_regs : cur_regs, psvc_caller_regs, sizeof(cur_regs));
    return psvc_result;
}

static uint8_t ipc_from[PROC_MAX];
static uint8_t ipc_n[PROC_MAX];
static uint8_t ipc_data[PROC_MAX][256];
static uint64_t child_regs[PROC_MAX][16];
static uint64_t child_rip[PROC_MAX];
static uint64_t child_rsp[PROC_MAX];
static uint64_t child_rflags[PROC_MAX];
static Fd child_fds[PROC_MAX][FD_MAX];
static char child_cwd[PROC_MAX][PATH_MAX];
static int child_live[PROC_MAX];
static char proc_path[PROC_MAX][PATH_MAX];
static int g_want_bg;
static int g_bg;
static uint32_t g_slice;
static uint32_t g_slice_lim = 40;
static uint32_t proc_slice(void);
static void proc_slice_refresh(void);
uint64_t g_child_rip;
uint64_t g_child_rsp;
uint64_t g_child_rflags;
static int g_ap_fresh[8];
static int g_ap_exited;
static int ap_saved_cur, ap_saved_ring, ap_saved_nest, ap_saved_bg;
static Fd ap_saved_fds[FD_MAX];
static char ap_saved_cwd[PATH_MAX];

void mmu_map_os(void);
void mmu_map_proc(uint64_t code_phys, uint64_t mem_phys);
void cpu_halt(void);
void cpu_reboot(void);
void resume_parent_now(void);

static int fate_pool_for(uint32_t caps) {
    int pool;
    (void)caps;
    pool = tile_select_pool(64);
    if (pool < 0) pool = 0;
    return pool;
}
static uint32_t proc_slice(void) {
    if (g_slice_lim < 8) return 40;
    return g_slice_lim;
}
static void proc_slice_refresh(void) {
    uint64_t fi = *fate_slot(0x58);
    uint64_t fe = *fate_slot(0x60);
    uint64_t got;
    g_slice_lim = 40;
    if (!psvc_ready || g_ring3 || g_cur) return;
    got = psvc_ask(1, fi, fe, 0);
    if (got >= 8 && got <= 200) g_slice_lim = (uint32_t)got;
}
static uint8_t cmos_read(uint8_t reg) {
    outb(0x70, reg);
    return inb(0x71);
}
static uint32_t ram_bytes(void) {
    uint32_t kb = (uint32_t)cmos_read(0x30) | ((uint32_t)cmos_read(0x31) << 8);
    uint32_t blk = (uint32_t)cmos_read(0x34) | ((uint32_t)cmos_read(0x35) << 8);
    uint32_t bytes = 0x100000u + kb * 1024u + blk * 65536u;
    if (bytes < PROC_BASE + 0x400000ull) bytes = (uint32_t)(PROC_BASE + 0x400000ull);
    return bytes;
}
static void proc_boot_table(void) {
    uint32_t ram = ram_bytes();
    uint32_t room;
    kmemset(procs, 0, sizeof(procs));
    room = ram > (uint32_t)PROC_BASE ? (ram - (uint32_t)PROC_BASE) / 0x400000u : 0;
    g_proc_lim = 1 + (int)room;
    if (g_proc_lim < 2) g_proc_lim = 2;
    if (g_proc_lim > PROC_MAX) g_proc_lim = PROC_MAX;
    wr32(0x30D8, (uint32_t)g_proc_lim);
    procs[0].pid = 1;
    procs[0].uid = g_user;
    procs[0].caps = CAP_HW | CAP_ADMIN;
    procs[0].state = PST_RUN;
    procs[0].pool = (uint32_t)fate_pool_for(procs[0].caps);
    procs[0].core = 0;
    procs[0].code_phys = 0x400000ull;
    procs[0].mem_phys = 0x600000ull;
    g_cur = 0;
    g_ring3 = 0;
}
static uint32_t proc_pick_core(void) {
    uint64_t fi = *fate_slot(0x58);
    uint64_t got;
    int n = (int)rd32(0x30D4);
    if (n < 1) n = 1;
    if (!psvc_ready || g_ring3 || g_cur) return 0;
    {
        int c;
        for (c = 0; c < 8; c++) wr32(0x30DC + (uint32_t)c * 4, smp_core_free(c) ? 0 : 1);
    }
    got = psvc_ask(4, (uint64_t)n, fi, 0);
    if (got < (uint64_t)n) return (uint32_t)got;
    return 0;
}
static int proc_alloc(void) {
    int i;
    for (i = 1; i < g_proc_lim; i++) if (procs[i].state == PST_FREE || procs[i].state == PST_ZOMBIE) {
        uint64_t pool;
        kmemset(&procs[i], 0, sizeof(procs[i]));
        procs[i].pid = g_next_pid++;
        procs[i].ppid = procs[g_cur].pid;
        procs[i].uid = g_user;
        procs[i].caps = 0;
        procs[i].state = PST_RUN;
        pool = psvc_ask(5, 0, 0, 0);
        if (pool > 3) pool = psvc_ask(5, 0, 0, 0);
        if (pool > 3) pool = (uint64_t)fate_pool_for(0);
        procs[i].pool = (uint32_t)pool;
        procs[i].core = proc_pick_core();
        procs[i].code_phys = PROC_BASE + (uint64_t)(i - 1) * 0x400000ull;
        procs[i].mem_phys = procs[i].code_phys + 0x200000ull;
        ipc_n[i] = 0;
        return i;
    }
    return -1;
}
static void nest_restore(void) {
    if (smp_on_ap()) {
        mmu_map_os();
        if (g_cur > 0) {
            procs[g_cur].state = PST_ZOMBIE;
            child_live[g_cur] = 0;
        }
        g_cur = 0;
        g_nest = 0;
        g_ring3 = 0;
        g_bg = 0;
        g_ap_exited = 1;
        return;
    }
    mmu_map_os();
    kmemcpy(fds, saved_fds, sizeof(fds));
    kstrcpy(cwd, saved_cwd);
    publish_dispatch();
    if (g_cur > 0) {
        procs[g_cur].state = PST_ZOMBIE;
        child_live[g_cur] = 0;
    }
    procs[0].state = PST_RUN;
    g_cur = 0;
    g_nest = 0;
    g_ring3 = 0;
    g_bg = 0;
    /* Child execution reused the resume snapshot. The blocked parent syscall still returns through cur_regs. */
    kmemcpy(cur_regs, parent_regs, sizeof(cur_regs));
    if (g_idle) idle_back();
    else g_resume_parent = 1;
}

static void proc_preempt_to_parent(void) {
    int slot = g_cur;
    mmu_map_os();
    kmemcpy(child_fds[slot], fds, sizeof(fds));
    kstrcpy(child_cwd[slot], cwd);
    kmemcpy(fds, saved_fds, sizeof(fds));
    kstrcpy(cwd, saved_cwd);
    publish_dispatch();
    procs[slot].state = PST_WAIT;
    child_live[slot] = 1;
    procs[0].state = PST_RUN;
    g_child_rc = procs[slot].pid;
    g_cur = 0;
    g_nest = 0;
    g_ring3 = 0;
    g_bg = 0;
    kmemcpy(cur_regs, parent_regs, sizeof(cur_regs));
}

void proc_on_tick(uint64_t *frame) {
    int slot;
    if (kern_held_by_ap()) return;
    if (!g_bg || !g_nest || !g_ring3 || g_cur <= 0 || !frame) return;
    if (frame[18] != 0x3B) return;
    g_slice++;
    if (g_slice < proc_slice()) return;
    slot = g_cur;
    child_regs[slot][0] = frame[14];
    child_regs[slot][1] = frame[13];
    child_regs[slot][2] = frame[12];
    child_regs[slot][3] = frame[11];
    child_regs[slot][4] = frame[10];
    child_regs[slot][5] = frame[9];
    child_regs[slot][6] = frame[8];
    child_regs[slot][7] = frame[20];
    child_regs[slot][8] = frame[7];
    child_regs[slot][9] = frame[6];
    child_regs[slot][10] = frame[5];
    child_regs[slot][11] = frame[4];
    child_regs[slot][12] = frame[3];
    child_regs[slot][13] = frame[2];
    child_regs[slot][14] = frame[1];
    child_regs[slot][15] = frame[0];
    child_rip[slot] = frame[17];
    child_rsp[slot] = frame[20];
    child_rflags[slot] = frame[19] | 0x200ull;
    proc_preempt_to_parent();
    if (g_idle) idle_back();
    else {
        g_resume_parent = 1;
        resume_parent_now();
    }
}

__attribute__((naked)) void restore_child_now(void) {
    __asm__ volatile(
        "movw $0x43, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "movq cur_regs+8(%%rip), %%rbx\n"
        "movq cur_regs+24(%%rip), %%rdx\n"
        "movq cur_regs+32(%%rip), %%rsi\n"
        "movq cur_regs+40(%%rip), %%rdi\n"
        "movq cur_regs+48(%%rip), %%rbp\n"
        "movq cur_regs+64(%%rip), %%r8\n"
        "movq cur_regs+72(%%rip), %%r9\n"
        "movq cur_regs+80(%%rip), %%r10\n"
        "movq cur_regs+96(%%rip), %%r12\n"
        "movq cur_regs+104(%%rip), %%r13\n"
        "movq cur_regs+112(%%rip), %%r14\n"
        "movq cur_regs+120(%%rip), %%r15\n"
        "movq cur_regs+0(%%rip), %%rax\n"
        "pushq $0x43\n"
        "pushq g_child_rsp(%%rip)\n"
        "pushq g_child_rflags(%%rip)\n"
        "pushq $0x3B\n"
        "pushq g_child_rip(%%rip)\n"
        "movq cur_regs+16(%%rip), %%rcx\n"
        "movq cur_regs+88(%%rip), %%r11\n"
        "iretq\n"
        : : : "memory");
}

static void proc_resume_slot(int slot) {
    if (slot <= 0 || slot >= PROC_MAX || !child_live[slot]) return;
    proc_slice_refresh();
    kmemcpy(parent_regs, cur_regs, sizeof(parent_regs));
    kmemcpy(saved_fds, fds, sizeof(fds));
    kstrcpy(saved_cwd, cwd);
    mmu_map_proc(procs[slot].code_phys, procs[slot].mem_phys);
    kmemcpy(fds, child_fds[slot], sizeof(fds));
    kstrcpy(cwd, child_cwd[slot]);
    *(uint64_t *)(M + 0x3020) = 0;
    kmemcpy(cur_regs, child_regs[slot], sizeof(cur_regs));
    g_child_rip = child_rip[slot];
    g_child_rsp = child_rsp[slot];
    g_child_rflags = child_rflags[slot];
    g_cur = slot;
    procs[slot].state = PST_RUN;
    procs[0].state = PST_WAIT;
    g_nest = 1;
    g_ring3 = 1;
    g_bg = g_idle ? 1 : 0;
    g_slice = 0;
    restore_child_now();
}

static int proc_slot_by_pid(uint32_t pid) {
    int i;
    for (i = 1; i < PROC_MAX; i++) if (procs[i].pid == pid && procs[i].state != PST_FREE) return i;
    return -1;
}

__attribute__((naked)) int idle_save(void) {
    __asm__ volatile(
        "movq %%rbx, idle_saved+0(%%rip)\n"
        "movq %%rbp, idle_saved+8(%%rip)\n"
        "movq %%r12, idle_saved+16(%%rip)\n"
        "movq %%r13, idle_saved+24(%%rip)\n"
        "movq %%r14, idle_saved+32(%%rip)\n"
        "movq %%r15, idle_saved+40(%%rip)\n"
        "movq %%rsp, idle_saved+48(%%rip)\n"
        "xorl %%eax, %%eax\n"
        "ret\n"
        : : : "memory");
}

__attribute__((naked)) void idle_back(void) {
    __asm__ volatile(
        "movq idle_saved+0(%%rip), %%rbx\n"
        "movq idle_saved+8(%%rip), %%rbp\n"
        "movq idle_saved+16(%%rip), %%r12\n"
        "movq idle_saved+24(%%rip), %%r13\n"
        "movq idle_saved+32(%%rip), %%r14\n"
        "movq idle_saved+40(%%rip), %%r15\n"
        "movq idle_saved+48(%%rip), %%rsp\n"
        "movl $1, %%eax\n"
        "ret\n"
        : : : "memory");
}

static void idle_run_bg(void) {
    int i;
    if (g_idle || g_nest || g_in_ksvc) return;
    for (i = 1; i < PROC_MAX; i++) {
        if (procs[i].core != 0) continue;
        if (procs[i].state == PST_WAIT && child_live[i]) {
            if (idle_save() == 0) {
                g_idle = 1;
                proc_resume_slot(i);
            }
            g_idle = 0;
            return;
        }
    }
}

void watch_kick(void) {
    g_watch_tick = cpu_ticks();
    g_watch_hit = 0;
}

void watch_tick(void) {
    if (g_input_wait || g_in_ksvc) {
        g_watch_tick = cpu_ticks();
        return;
    }
    if (g_watch_tick && cpu_ticks() - g_watch_tick > 60000 && !g_watch_hit) {
        g_watch_hit = 1;
        serial_write("WATCHDOG\r\n", 10);
    }
}

void crash_note(uint64_t vec, uint64_t err, uint64_t rip) {
    char line[96];
    int n = 0;
    const char *hex = "0123456789abcdef";
    const char *p = "crash ";
    (void)err;
    while (*p && n < 90) line[n++] = *p++;
    line[n++] = hex[(vec >> 4) & 15];
    line[n++] = hex[vec & 15];
    line[n++] = ' ';
    line[n++] = hex[(rip >> 12) & 15];
    line[n++] = hex[(rip >> 8) & 15];
    line[n++] = hex[(rip >> 4) & 15];
    line[n++] = hex[rip & 15];
    line[n++] = '\n';
    line[n] = 0;
    serial_write(line, (size_t)n);
    if (vfs_ready) {
        uint64_t node;
        if (g_in_vfs || g_crash_busy) return;
        g_crash_busy = 1;
        mmu_map_os();
        vfs_ask(83, 0, 0, 0, "/var", "/");
        node = vfs_ask(2, 0, 577, 0, "/var/crash", "/");
        if ((int64_t)node >= 0) {
            vfs_count = (uint64_t)n;
            kmemcpy(vfs_io, line, (size_t)n);
            vfs_ask(1, 0, node, 0, "/var/crash", "/");
        }
        g_crash_busy = 0;
        return;
    }
}
int proc_on_fault(uint64_t vec, uint64_t err, uint64_t cr2) {
    (void)vec; (void)err; (void)cr2;
    if (smp_on_ap()) return 1;
    if (!g_ring3 || !g_nest) return 0;
    serial_write("PROC fault\n", 11);
    g_exit_status = 139;
    g_child_rc = (uint64_t)-1;
    nest_restore();
    return 1;
}
__attribute__((naked)) void resume_parent_now(void) {
    __asm__ volatile(
        "movl $0, g_resume_parent(%%rip)\n"
        "movq g_child_rc(%%rip), %%rax\n"
        "movq %%rax, parent_regs+0(%%rip)\n"
        "movq parent_regs+8(%%rip), %%rbx\n"
        "movq parent_regs+24(%%rip), %%rdx\n"
        "movq parent_regs+32(%%rip), %%rsi\n"
        "movq parent_regs+40(%%rip), %%rdi\n"
        "movq parent_regs+48(%%rip), %%rbp\n"
        "movq parent_regs+64(%%rip), %%r8\n"
        "movq parent_regs+72(%%rip), %%r9\n"
        "movq parent_regs+80(%%rip), %%r10\n"
        "movq parent_regs+96(%%rip), %%r12\n"
        "movq parent_regs+104(%%rip), %%r13\n"
        "movq parent_regs+112(%%rip), %%r14\n"
        "movq parent_regs+120(%%rip), %%r15\n"
        "movq parent_regs+0(%%rip), %%rax\n"
        "movq parent_regs+56(%%rip), %%rsp\n"
        "movq parent_regs+88(%%rip), %%r11\n"
        "movq parent_regs+16(%%rip), %%rcx\n"
        "pushq %%r11\n"
        "popfq\n"
        "jmp *%%rcx\n"
        : : : "memory");
}
__attribute__((naked)) void enter_user(uint64_t rip, uint64_t rsp) {
    __asm__ volatile(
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
static void copy_args_user(int argc) {
    char *srcs[4];
    int i, n;
    srcs[0] = exec_a0; srcs[1] = exec_a1; srcs[2] = exec_a2; srcs[3] = exec_a3;
    for (i = 0; i < argc && i < 4; i++) {
        char *dst = (char *)(M + 0x3E000 + (uint64_t)i * 96ull);
        n = 0;
        while (srcs[i][n] && n < 95) { dst[n] = srcs[i][n]; n++; }
        dst[n] = 0;
    }
}
static uint64_t user_arg(int i) {
    return (uint64_t)(uintptr_t)(M + 0x3E000 + (uint64_t)i * 96ull);
}
int proc_ap_slot(int core);
int proc_ap_state(int core) {
    int slot = proc_ap_slot(core);
    if (slot <= 0) return 0;
    return (int)procs[slot].state;
}

void proc_ap_save_frame(int core, uint64_t *frame) {
    int slot = proc_ap_slot(core);
    if (slot <= 0 || !frame) return;
    child_regs[slot][0] = frame[14];
    child_regs[slot][1] = frame[13];
    child_regs[slot][2] = frame[12];
    child_regs[slot][3] = frame[11];
    child_regs[slot][4] = frame[10];
    child_regs[slot][5] = frame[9];
    child_regs[slot][6] = frame[8];
    child_regs[slot][7] = frame[20];
    child_regs[slot][8] = frame[7];
    child_regs[slot][9] = frame[6];
    child_regs[slot][10] = frame[5];
    child_regs[slot][11] = frame[4];
    child_regs[slot][12] = frame[3];
    child_regs[slot][13] = frame[2];
    child_regs[slot][14] = frame[1];
    child_regs[slot][15] = frame[0];
    child_rip[slot] = frame[17];
    child_rsp[slot] = frame[20];
    child_rflags[slot] = frame[19] | 0x200ull;
    g_ap_fresh[core] = 0;
}

void proc_ap_fault_done(int core) {
    int slot = proc_ap_slot(core);
    if (slot <= 0) return;
    procs[slot].state = PST_ZOMBIE;
    child_live[slot] = 0;
    g_exit_status = 139;
}

void proc_ap_syscall_enter(int core) {
    int slot = proc_ap_slot(core);
    ap_saved_cur = g_cur;
    ap_saved_ring = g_ring3;
    ap_saved_nest = g_nest;
    ap_saved_bg = g_bg;
    kmemcpy(ap_saved_fds, fds, sizeof(fds));
    kstrcpy(ap_saved_cwd, cwd);
    g_ap_exited = 0;
    if (slot <= 0) return;
    g_cur = slot;
    g_ring3 = 1;
    g_nest = 1;
    g_bg = 1;
    kmemcpy(fds, child_fds[slot], sizeof(fds));
    kstrcpy(cwd, child_cwd[slot]);
    mmu_map_proc(procs[slot].code_phys, procs[slot].mem_phys);
    kmemcpy(child_sys_regs, ap_sys_regs[core], sizeof(child_sys_regs));
}

void proc_ap_syscall_leave(int core) {
    int slot = proc_ap_slot(core);
    (void)core;
    if (slot > 0 && !g_ap_exited) {
        kmemcpy(child_fds[slot], fds, sizeof(fds));
        kstrcpy(child_cwd[slot], cwd);
    }
    kmemcpy(fds, ap_saved_fds, sizeof(fds));
    kstrcpy(cwd, ap_saved_cwd);
    g_cur = ap_saved_cur;
    g_ring3 = ap_saved_ring;
    g_nest = ap_saved_nest;
    g_bg = ap_saved_bg;
    if (slot > 0 && !g_ap_exited)
        mmu_map_proc(procs[slot].code_phys, procs[slot].mem_phys);
    else
        mmu_map_os();
}

int proc_ap_exited(void) { return g_ap_exited; }

void proc_ap_run(int core) {
    int slot = proc_ap_slot(core);
    if (slot <= 0) return;
    if (procs[slot].state == PST_STOP || procs[slot].state == PST_ZOMBIE) return;
    procs[slot].state = PST_RUN;
    mmu_map_proc(procs[slot].code_phys, procs[slot].mem_phys);
    *(uint64_t *)(M + 0x3020) = 0;
    if (g_ap_fresh[core]) {
        ap_enter_user(child_rip[slot], child_rsp[slot]);
        return;
    }
    kmemcpy(child_sys_regs, child_regs[slot], sizeof(child_sys_regs));
    g_child_rip = child_rip[slot];
    g_child_rsp = child_rsp[slot];
    g_child_rflags = child_rflags[slot];
    ap_resume_user();
}

static uint64_t sys_exec(uint64_t pathp, uint64_t argvp) {
    uint64_t *argv = (uint64_t *)(uintptr_t)argvp;
    uint32_t entry = 0;
    int argc = 1;
    char *load = exec_a0;
    copy_user_str(exec_a0, pathp, sizeof(exec_a0));
    exec_a1[0] = exec_a2[0] = exec_a3[0] = 0;
    if (argv) {
        if (argv[1]) {
            copy_user_str(exec_a1, argv[1], sizeof(exec_a1));
            argc = 2;
            if (argv[2]) {
                copy_user_str(exec_a2, argv[2], sizeof(exec_a2));
                argc = 3;
                if (argv[3]) {
                    copy_user_str(exec_a3, argv[3], sizeof(exec_a3));
                    argc = 4;
                }
            }
        }
    }
    if (has_wave0(exec_a0)) {
        load = "/wavec.wave";
        exec_a0[0] = 'w'; exec_a0[1] = 'a'; exec_a0[2] = 'v'; exec_a0[3] = 'e'; exec_a0[4] = 'c'; exec_a0[5] = 0;
        if (exec_a2[0] == '-' && exec_a2[1] == 'o') {
            kstrcpy(exec_a2, exec_a3);
            argc = 3;
        }
    } else if (ends_wave(exec_a0)) {
        load = exec_a0;
    } else if (ends_wave(exec_a1)) {
        load = exec_a1;
    }
    if (g_ring3 || g_nest) return (uint64_t)-1;
    if (ksvc_ready && ksvc_decide(2, (uint64_t)(uintptr_t)load, 0, 0) != 0) return (uint64_t)-1;
    {
        int slot;
        proc_slice_refresh();
        kmemcpy(parent_regs, cur_regs, sizeof(parent_regs));
        kmemcpy(saved_fds, fds, sizeof(fds));
        kstrcpy(saved_cwd, cwd);
        slot = proc_alloc();
        if (slot < 0) return (uint64_t)-1;
        kstrcpy(proc_path[slot], load);
        procs[0].state = PST_WAIT;
        g_cur = slot;
        child_live[slot] = 0;
        mmu_map_proc(procs[slot].code_phys, procs[slot].mem_phys);
        g_in_ksvc = ksvc_ready ? 1 : 0;
        if (load_wave_file(load, &entry) != 0) {
            g_in_ksvc = 0;
            mmu_map_os();
            procs[slot].state = PST_FREE;
            procs[0].state = PST_RUN;
            g_cur = 0;
            g_want_bg = 0;
            g_bg = 0;
            return (uint64_t)-1;
        }
        g_in_ksvc = 0;
        os_boot();
        /* Ring 3 cannot call kernel helpers. Syscalls stay the user boundary. */
        *(uint64_t *)(M + 0x3020) = 0;
        *slot64(GPU_OFF + GPU_SLOT_READY) = GPU_DISPATCH_SYSCALL;
        copy_args_user(argc);
        {
            int core = (int)procs[slot].core;
            uint64_t stack_at = 0x8E0000ull;
            uint64_t *stack;
            if (core > 0 && core < 8 && smp_core_free(core)) stack_at = mmu_user_stack_phys(core);
            else if (core > 0) {
                int c;
                uint64_t again;
                for (c = 0; c < 8; c++) wr32(0x30DC + (uint32_t)c * 4, smp_core_free(c) ? 0 : 1);
                again = psvc_ask(4, (uint64_t)rd32(0x30D4), *fate_slot(0x58), 0);
                if (again > 0 && again < 8 && smp_core_free((int)again)) {
                    procs[slot].core = (uint32_t)again;
                    core = (int)again;
                    stack_at = mmu_user_stack_phys(core);
                } else {
                    procs[slot].core = 0;
                    core = 0;
                }
            } else {
                procs[slot].core = 0;
                core = 0;
            }
            stack = (uint64_t *)(uintptr_t)stack_at;
            stack[0] = (uint64_t)argc;
            stack[1] = user_arg(0);
            stack[2] = argc > 1 ? user_arg(1) : 0;
            stack[3] = argc > 2 ? user_arg(2) : 0;
            stack[4] = argc > 3 ? user_arg(3) : 0;
            stack[5] = 0;
            stack[6] = 0;
            if (core > 0) {
                uint32_t pid = procs[slot].pid;
                int bg = g_want_bg;
                kmemcpy(child_fds[slot], fds, sizeof(fds));
                kstrcpy(child_cwd[slot], cwd);
                child_rip[slot] = CODE_BASE + entry;
                child_rsp[slot] = 0x8E0000;
                child_rflags[slot] = 0x202;
                child_live[slot] = 1;
                g_ap_fresh[core] = 1;
                kmemcpy(fds, saved_fds, sizeof(fds));
                kstrcpy(cwd, saved_cwd);
                mmu_map_os();
                procs[0].state = PST_RUN;
                g_cur = 0;
                g_nest = 0;
                g_ring3 = 0;
                g_want_bg = 0;
                g_bg = 0;
                publish_dispatch();
                smp_assign(core, slot);
                if (bg) {
                    kern_release_all();
                    return pid;
                }
                for (;;) {
                    if (procs[slot].state == PST_ZOMBIE) return pid;
                    if (procs[slot].state == PST_STOP) return pid;
                    kern_release_all();
                    __asm__ volatile("sti; hlt");
                    kern_lock();
                }
            }
            g_nest = 1;
            g_ring3 = 1;
            g_bg = g_want_bg;
            g_want_bg = 0;
            g_slice = 0;
            g_child_rc = 0;
            enter_user(CODE_BASE + entry, 0x8E0000);
        }
    }
    return (uint64_t)-1;
}

uint64_t syscall_dispatch(uint64_t nr, uint64_t a, uint64_t b, uint64_t c);

uint64_t syscall_gate(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t rc;
    kern_lock();
    rc = syscall_dispatch(nr, a, b, c);
    if (kern_depth() > 0) kern_unlock();
    return rc;
}

static uint64_t syscall_gpu(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return gpu_dispatch_job();
}

static uint64_t syscall_read(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t buf = user_from_ring() ? user_addr(b, c ? c : 1, 1) : b;
    if (user_from_ring() && !buf) return (uint64_t)-1;
    return sys_read(a, (uint8_t *)(uintptr_t)buf, c);
}

static uint64_t syscall_write(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t buf = user_from_ring() ? user_addr(b, c ? c : 1, 0) : b;
    if (user_from_ring() && !buf) return (uint64_t)-1;
    return sys_write(a, (const uint8_t *)(uintptr_t)buf, c);
}

static uint64_t syscall_open(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t path = user_from_ring() ? user_addr(a, 1, 0) : a;
    if (user_from_ring() && !path) return (uint64_t)-1;
    return sys_open((const char *)(uintptr_t)path, b);
}

static uint64_t syscall_close(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (a < FD_MAX) fd_drop((int)a);
    return 0;
}

static uint64_t syscall_stat(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (vfs_ready) {
        char pbuf[PATH_MAX];
        uint64_t stp = user_from_ring() ? user_addr(b, 144, 1) : b;
        uint8_t *st = (uint8_t *)(uintptr_t)stp;
        copy_user_str(pbuf, a, sizeof(pbuf));
        if (!st || !pbuf[0]) return (uint64_t)-1;
        if (vfs_ask(4, 0, 0, 0, pbuf, cwd) != 0) return (uint64_t)-1;
        kmemcpy(st, vfs_io, 144);
        return 0;
    }
    return (uint64_t)-1;
}

static uint64_t syscall_seek(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (a >= 3 && a < FD_MAX && fds[a].used && fds[a].kind == 0) {
        int64_t pos = (int64_t)(int32_t)b;
        uint32_t size = fds[a].size;
        if (c == 1) pos += (int64_t)fds[a].pos;
        else if (c == 2) pos += (int64_t)size;
        else if (c != 0) return (uint64_t)-1;
        if (pos < 0) return (uint64_t)-1;
        fds[a].pos = (uint32_t)pos;
        return (uint64_t)pos;
    }
    return (uint64_t)-1;
}

static uint64_t syscall_pid(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return procs[g_cur].pid ? procs[g_cur].pid : 1;
}

static uint64_t syscall_exec(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return sys_exec(a, b);
}

static uint64_t syscall_exit(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (g_nest) {
        g_exit_status = a;
        g_child_rc = procs[g_cur].pid;
        nest_restore();
        return a;
    }
    cpu_halt();
    return a;
}

static uint64_t syscall_wait(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t stp = b;
    uint32_t *st;
    int i;
    if (user_from_ring() && b) {
        stp = user_addr(b, 4, 1);
        if (!stp) return (uint64_t)-1;
    }
    st = (uint32_t *)(uintptr_t)stp;
    if (st) *st = (uint32_t)((g_exit_status & 255u) << 8);
    for (i = 1; i < PROC_MAX; i++) if (procs[i].state == PST_ZOMBIE) {
        uint32_t pid = procs[i].pid;
        procs[i].state = PST_FREE;
        return pid;
    }
    return (uint64_t)-1;
}

static uint64_t syscall_cwd(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t dstp = user_addr(a, b, 1);
    char *dst = (char *)(uintptr_t)dstp;
    if (!dst || b == 0) return (uint64_t)-1;
    if (vfs_ready) {
        vfs_ask(79, 0, 0, 0, cwd, cwd);
        {
            size_t n = kstrlen((char *)vfs_io);
            if (n + 1 > b) n = b - 1;
            kmemcpy(dst, vfs_io, n);
            dst[n] = 0;
        }
        return a;
    }
    size_t n = kstrlen(cwd);
    if (n + 1 > b) n = b - 1;
    kmemcpy(dst, cwd, n);
    dst[n] = 0;
    return a;
}

static uint64_t syscall_chdir(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (vfs_ready) {
        char pbuf[PATH_MAX];
        copy_user_str(pbuf, a, sizeof(pbuf));
        if (!pbuf[0]) return (uint64_t)-1;
        if (vfs_ask(80, 0, 0, 0, pbuf, cwd) != 0) return (uint64_t)-1;
        kstrcpy(cwd, vfs_cwd_out);
        return 0;
    }
    return (uint64_t)-1;
}

static uint64_t syscall_rename(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (vfs_ready) {
        char p0[PATH_MAX], p1[PATH_MAX];
        copy_user_str(p0, a, sizeof(p0));
        copy_user_str(p1, b, sizeof(p1));
        if (!p0[0] || !p1[0]) return (uint64_t)-1;
        return vfs_ask(82, 0, 0, 0, p0, p1);
    }
    return (uint64_t)-1;
}

static uint64_t syscall_mkdir(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (vfs_ready) {
        char pbuf[PATH_MAX];
        copy_user_str(pbuf, a, sizeof(pbuf));
        if (!pbuf[0]) return (uint64_t)-1;
        return vfs_ask(83, 0, 0, 0, pbuf, cwd);
    }
    return (uint64_t)-1;
}

static uint64_t syscall_remove(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (vfs_ready) {
        char pbuf[PATH_MAX];
        copy_user_str(pbuf, a, sizeof(pbuf));
        if (!pbuf[0]) return (uint64_t)-1;
        return vfs_ask(nr, 0, 0, 0, pbuf, cwd);
    }
    return (uint64_t)-1;
}

static uint64_t syscall_list(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (vfs_ready) {
        char query[PATH_MAX];
        uint64_t cap = c > 4096 ? 4096 : c;
        uint64_t bufp = user_from_ring() ? user_addr(b, cap ? cap : 1, 1) : b;
        uint8_t *buf = (uint8_t *)(uintptr_t)bufp;
        uint64_t got;
        uint64_t qp = a;
        if (!user_from_ring() && qp && qp < MEM_SIZE) qp += MEM_BASE;
        copy_user_str(query, qp, sizeof(query));
        if (!query[0] || !buf) return (uint64_t)-1;
        got = vfs_ask(217, 0, 0, cap, query, cwd);
        if ((int64_t)got < 0) return (uint64_t)-1;
        kmemcpy(buf, vfs_io, (size_t)got);
        return got;
    }
    return (uint64_t)-1;
}

static uint64_t syscall_sync(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (vfs_ready) return vfs_ask(90, 0, 0, 0, cwd, cwd);
    return (uint64_t)-1;
}

static uint64_t syscall_setuser(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (g_session && g_user != 0) return (uint64_t)-1;
    g_user = (uint32_t)a;
    procs[0].uid = g_user;
    return g_user;
}

static uint64_t syscall_preserve(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (vfs_ready) {
        char pbuf[PATH_MAX];
        copy_user_str(pbuf, a, sizeof(pbuf));
        if (!pbuf[0]) return (uint64_t)-1;
        return vfs_ask(92, 0, b, 0, pbuf, cwd);
    }
    return (uint64_t)-1;
}

static uint64_t syscall_disk(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (a == 0) return (uint64_t)(g_disk_backend ? g_disk_backend : (g_disk_ready ? 0 : -1));
    if (a == 1) {
        uint8_t *sec = (uint8_t *)(uintptr_t)0xF00000;
        if (blk_rw_ahci((uint32_t)b, 0, sec) != 0) return (uint64_t)-1;
        return *(uint32_t *)sec;
    }
    if (a == 2) {
        uint8_t *sec = (uint8_t *)(uintptr_t)0xF00000;
        if (blk_rw_nvme((uint32_t)b, 0, sec) != 0) return (uint64_t)-1;
        return *(uint32_t *)sec;
    }
    return (uint64_t)blk_scan();
}

static uint64_t syscall_hardware(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint32_t op = (uint32_t)a;
    if (op <= 16 && !g_in_ksvc && !g_in_nsvc) {
        int adapt = 0;
        if (g_ring3 && g_cur > 0 && g_cur < PROC_MAX && (g_user == 0 || g_user == 1)) {
            const char *p = proc_path[g_cur];
            if (p[0] == '/' && p[1] == 'a' && p[2] == 'd' && p[3] == 'a' && p[4] == 'p' && p[5] == 't' && p[6] == '/') adapt = 1;
        }
        if (!adapt && (g_ring3 || (procs[g_cur].caps & CAP_HW) == 0)) return (uint64_t)-1;
    }
    if (op == 20) {
        int i, dst = -1;
        uint32_t n;
        uint64_t srcp = wave_ptr(c);
        const uint8_t *src;
        if (user_from_ring() && !user_span_ok(srcp, 2, 0)) return (uint64_t)-1;
        src = (const uint8_t *)(uintptr_t)srcp;
        if (!src) return (uint64_t)-1;
        for (i = 0; i < PROC_MAX; i++) if (procs[i].pid == (uint32_t)b && procs[i].state != PST_FREE) dst = i;
        if (dst < 0) return (uint64_t)-1;
        n = src[0] | ((uint32_t)src[1] << 8);
        if (user_from_ring() && !user_span_ok(srcp, 2 + n, 0)) return (uint64_t)-1;
        if (n > 252) n = 252;
        ipc_from[dst] = (uint8_t)procs[g_cur].pid;
        ipc_n[dst] = (uint8_t)n;
        kmemcpy(ipc_data[dst], src + 2, n);
        return n;
    }
    if (op == 21) {
        uint64_t dstp = wave_ptr(b);
        uint8_t *dst;
        uint32_t n = ipc_n[g_cur];
        if (user_from_ring() && !user_span_ok(dstp, 2 + n, 1)) return (uint64_t)-1;
        dst = (uint8_t *)(uintptr_t)dstp;
        if (!dst || !n) return (uint64_t)-1;
        dst[0] = (uint8_t)n;
        dst[1] = ipc_from[g_cur];
        kmemcpy(dst + 2, ipc_data[g_cur], n);
        ipc_n[g_cur] = 0;
        return n;
    }
    if (op == 22) {
        uint32_t idx = (uint32_t)b;
        if (idx >= (uint32_t)g_proc_lim || procs[idx].state == PST_FREE) return 0;
        return (uint64_t)procs[idx].pid | ((uint64_t)procs[idx].state << 16) |
               ((uint64_t)procs[idx].uid << 24) | ((uint64_t)procs[idx].pool << 32) |
               ((uint64_t)procs[idx].core << 40);
    }
    if (op == 23) {
        int i;
        if (g_user != 0) return (uint64_t)-1;
        for (i = 1; i < PROC_MAX; i++) if (procs[i].pid == (uint32_t)b && (procs[i].state == PST_RUN || procs[i].state == PST_WAIT || procs[i].state == PST_STOP)) {
            if (g_cur == i) {
                g_exit_status = 143;
                g_child_rc = procs[i].pid;
                nest_restore();
                return 0;
            }
            procs[i].state = PST_ZOMBIE;
            child_live[i] = 0;
            return 0;
        }
        return (uint64_t)-1;
    }
    if (op == 24) return procs[g_cur].pool;
    if (op == 25) { if (g_ring3 || (g_session && g_user != 0)) return (uint64_t)-1; cpu_reboot(); }
    if (op == 26) { if (g_ring3 || (g_session && g_user != 0)) return (uint64_t)-1; cpu_halt(); }
    if (op == 27) return g_user;
    if (op == 28) {
        if (vfs_ready) {
            char pbuf[PATH_MAX];
            uint64_t path = wave_ptr(b);
            if (user_from_ring() && !user_span_ok(path, 1, 0)) return (uint64_t)-1;
            copy_user_str(pbuf, path, sizeof(pbuf));
            if (!pbuf[0]) return (uint64_t)-1;
            return vfs_ask(97, 0, 0, c, pbuf, cwd);
        }
        return (uint64_t)-1;
    }
    if (op == 29) return procs[g_cur].caps;
    if (op == 30) {
        int n = 0, i;
        for (i = 0; i < PROC_MAX; i++) if (procs[i].state == PST_RUN || procs[i].state == PST_WAIT) n++;
        return (uint64_t)n;
    }
    if (op == 31) { g_session = 1; return 1; }
    if (op == 44) {
        if (!vfs_ready) return (uint64_t)-1;
        return vfs_ask(88, 0, 0, 0, cwd, cwd);
    }
    if (op == 43) {
        int i;
        if (g_ring3 || g_cur || g_nest) return (uint64_t)-1;
        for (i = 1; i < PROC_MAX; i++) {
            if (procs[i].state == PST_RUN || procs[i].state == PST_WAIT) return (uint64_t)-1;
        }
        for (i = 3; i < FD_MAX; i++) if (fds[i].used) fd_drop(i);
        stdio_restore();
        g_session = 0;
        g_user = 0;
        procs[0].uid = 0;
        kstrcpy(cwd, "/");
        return 0;
    }
    if (op == 32) {
        uint64_t dstp = b;
        if (user_from_ring()) {
            dstp = user_addr(b, 16, 1);
            if (!dstp) return (uint64_t)-1;
        } else dstp = wave_ptr(b);
        return sys_pipe(dstp) == 0 ? 0 : (uint64_t)-1;
    }
    if (op == 33) return fd_dup_to((int)b, (int)c) < 0 ? (uint64_t)-1 : 0;
    if (op == 34) {
        if (g_ring3 || g_nest) return (uint64_t)-1;
        g_want_bg = 1;
        return sys_exec(wave_ptr(b), 0);
    }
    if (op == 35) {
        int slot = proc_slot_by_pid((uint32_t)b);
        uint32_t start;
        if (slot < 0) return (uint64_t)-1;
        start = cpu_ticks();
        for (;;) {
            if (procs[slot].state == PST_STOP) return (uint64_t)-2;
            if (procs[slot].core == 0 && procs[slot].state == PST_WAIT && child_live[slot]) proc_resume_slot(slot);
            if (procs[slot].state == PST_ZOMBIE) {
                uint32_t pid = procs[slot].pid;
                procs[slot].state = PST_FREE;
                child_live[slot] = 0;
                return pid;
            }
            if (cpu_ticks() - start > 8000) return (uint64_t)-1;
            idle_run_bg();
            if (!smp_on_ap()) kern_release_all();
            __asm__ volatile("sti; hlt");
            if (!smp_on_ap()) kern_lock();
        }
    }
    if (op == 98) {
        if (!vfs_ready) return (uint64_t)-1;
        return vfs_ask(98, 0, 0, 0, cwd, cwd);
    }
    if (op == 99) {
        char pbuf[PATH_MAX];
        if (!vfs_ready || g_user != 0) return (uint64_t)-1;
        uint64_t path = wave_ptr(b);
        if (user_from_ring() && !user_span_ok(path, 1, 0)) return (uint64_t)-1;
        copy_user_str(pbuf, path, sizeof(pbuf));
        if (!pbuf[0]) return (uint64_t)-1;
        return vfs_ask(99, c, 0, 0, pbuf, cwd);
    }
    if (op == 36) {
        stdio_restore();
        return 0;
    }
    if (op == 37) {
        if (!g_in_ksvc) return (uint64_t)-1;
        ksvc_result = b;
        ksvc_leave();
        return 0;
    }
    if (op == 39) {
        uint8_t *dst = (uint8_t *)(uintptr_t)wave_ptr(c);
        if (!g_in_vfs || !dst) return (uint64_t)-1;
        if (b < g_data_lba || b >= g_data_lba + g_data_secs) return (uint64_t)-1;
        return disk_read((uint32_t)b, 1, dst) == 0 ? 0 : (uint64_t)-1;
    }
    if (op == 40) {
        uint8_t *src = (uint8_t *)(uintptr_t)wave_ptr(c);
        if (!g_in_vfs || !src) return (uint64_t)-1;
        if (b < g_data_lba || b >= g_data_lba + g_data_secs) return (uint64_t)-1;
        return disk_write((uint32_t)b, 1, src) == 0 ? 0 : (uint64_t)-1;
    }
    if (op == 41) return g_data_lba;
    if (op == 47) return g_data_secs;
    if (op == 46) return g_gid;
    if (op == 45) {
        int slot = proc_slot_by_pid((uint32_t)b);
        uint32_t state;
        if (slot < 0) return (uint64_t)-1;
        if (g_user != 0 && procs[slot].uid != g_user) return (uint64_t)-1;
        state = procs[slot].state;
        if (psvc_ready) state = (uint32_t)psvc_ask(2, state, c, 0);
        else if (c == 9 || c == 15 || c == 2) state = PST_ZOMBIE;
        if (state == PST_ZOMBIE) {
            procs[slot].state = PST_ZOMBIE;
            child_live[slot] = 0;
        } else if (state == PST_RUN && c == 18) {
            procs[slot].state = PST_WAIT;
        } else procs[slot].state = state;
        return 0;
    }
    if (op >= 50 && op <= 63) {
        return nsvc_ask(op, b, c, 0);
    }
    if (op == 42) {
        if (!g_in_vfs) return (uint64_t)-1;
        vfs_result = b;
        vfs_leave();
        return 0;
    }
    if (op == 48) {
        if (!g_in_nsvc) return (uint64_t)-1;
        nsvc_result = b;
        nsvc_leave();
        return 0;
    }
    if (op == 49) {
        if (!g_in_psvc) return (uint64_t)-1;
        psvc_result = b;
        kern_unlock();
        psvc_leave();
        return 0;
    }
    if (op == 67) return (uint64_t)procs[g_cur].core;
    if (op == 76) {
        uint64_t got;
        if (!vfs_ready) return (uint64_t)-1;
        if (g_vfs_mnt) return 1;
        got = vfs_ask(101, 0, 0, 0, cwd, cwd);
        if ((int64_t)got < 2) return (uint64_t)-1;
        g_vfs_mnt = 1;
        g_vfs_auxn = (uint32_t)got;
        return 1;
    }
    if (op == 77) {
        if (!nsvc_ready) return (uint64_t)-1;
        return nsvc_ask(64, b, 0, 0);
    }
    if (op == 78) {
        if (!nsvc_ready) return (uint64_t)-1;
        if (b == 0) nsvc_name[0] = 0;
        return nsvc_ask(65, b, 0, 0);
    }
    if (op == 68) {
        smp_prepare();
        return 0;
    }
    if (op == 69) return smp_start((uint32_t)b) ? 1 : 0;
    if (op == 64) {
        g_gid = (uint32_t)b;
        return g_gid;
    }
    if (op == 79) {
        if (!smp_on_ap()) kern_release_all();
        __asm__ volatile("sti; hlt");
        if (!smp_on_ap()) kern_lock();
        return 0;
    }
    if (op == 38) {
        uint64_t dstp = wave_ptr(b);
        uint8_t *dst;
        uint32_t start, limit = (uint32_t)c;
        if (user_from_ring() && !user_span_ok(dstp, 1, 1)) return (uint64_t)-1;
        dst = (uint8_t *)(uintptr_t)dstp;
        if (!dst) return (uint64_t)-1;
        if (!limit) limit = 120000;
        start = cpu_ticks();
        g_input_wait = 1;
        for (;;) {
            int k;
            time_refresh();
            __asm__ volatile("sti");
            if (rd32(0x30C8) == 0 && (inb(0x3FD) & 1)) {
                int ch = inb(0x3F8);
                if (ch == '\r') ch = '\n';
                input_echo(ch);
                dst[0] = (uint8_t)ch;
                g_input_wait = 0;
                return 1;
            }
            k = cpu_kbd_get();
            if (k < 0 && rd32(0x30C8) == 0) k = usb_hid_get();
            if (k >= 0) {
                input_echo(k);
                dst[0] = (uint8_t)k;
                g_input_wait = 0;
                return 1;
            }
            if (cpu_ticks() - start >= limit) {
                g_input_wait = 0;
                return (uint64_t)-2;
            }
            idle_run_bg();
            if (!smp_on_ap()) kern_release_all();
            __asm__ volatile("sti; hlt");
            if (!smp_on_ap()) kern_lock();
        }
    }
    if (op == 0) return pci_read((uint8_t)(b >> 16), (uint8_t)(b >> 8), (uint8_t)b, (uint8_t)c);
    if (op == 1) {
        pci_write((uint8_t)(b >> 16), (uint8_t)(b >> 8), (uint8_t)b, (uint8_t)c, (uint32_t)(c >> 8));
        return 0;
    }
    if (op == 2) return mmio_r8(b);
    if (op == 3) { mmio_w8(b, (uint8_t)c); return 0; }
    if (op == 4) return mmio_r32(b);
    if (op == 5) { mmio_w32(b, (uint32_t)c); return 0; }
    if (op == 6) return mmio_r64(b);
    if (op == 7) { mmio_w64(b, c); return 0; }
    if (op == 8) return inb((uint16_t)b);
    if (op == 9) { outb((uint16_t)b, (uint8_t)c); return 0; }
    if (op == 10) return inw((uint16_t)b);
    if (op == 11) { outw((uint16_t)b, (uint16_t)c); return 0; }
    if (op == 12) return inl((uint16_t)b);
    if (op == 13) { outl((uint16_t)b, (uint32_t)c); return 0; }
    if (op == 15 || op == 16) {
        uint64_t off = c % MEM_SIZE;
        uint64_t n = c / MEM_SIZE;
        uint64_t bp = b;
        if (!n || !ksvc_linear_ok(off, n)) return (uint64_t)-1;
        if (user_from_ring()) {
            bp = user_addr(b, n, op == 16);
            if (!bp) return (uint64_t)-1;
        }
        if (op == 15) kmemcpy(M + off, (const void *)(uintptr_t)bp, n);
        else kmemcpy((void *)(uintptr_t)bp, M + off, n);
        return n;
    }
    return (uint64_t)-1;
}

typedef uint64_t (*SyscallHandler)(uint64_t nr, uint64_t a, uint64_t b, uint64_t c);

enum { KSVC_GPU_BINDING = 218 };
static const SyscallHandler syscall_bindings[] = {
    [KSVC_GPU_BINDING] = syscall_gpu,
    [0] = syscall_read,
    [1] = syscall_write,
    [2] = syscall_open,
    [3] = syscall_close,
    [4] = syscall_stat,
    [8] = syscall_seek,
    [39] = syscall_pid,
    [59] = syscall_exec,
    [60] = syscall_exit,
    [61] = syscall_wait,
    [79] = syscall_cwd,
    [80] = syscall_chdir,
    [82] = syscall_rename,
    [83] = syscall_mkdir,
    [84] = syscall_remove,
    [87] = syscall_remove,
    [217] = syscall_list,
    [90] = syscall_sync,
    [91] = syscall_setuser,
    [92] = syscall_preserve,
    [96] = syscall_disk,
    [97] = syscall_hardware,
};

uint64_t syscall_dispatch(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint64_t needs_auth = 0;
    time_refresh();
    watch_kick();
    SyscallHandler execute = (SyscallHandler)(uintptr_t)ksvc_wave_abi(
        KSVC_ROUTE, nr, a, (uint64_t)(uintptr_t)syscall_bindings,
        sizeof(syscall_bindings) / sizeof(syscall_bindings[0]),
        (uint64_t)user_from_ring(), (uint64_t)(uintptr_t)&needs_auth);
    if (!execute) return (uint64_t)-1;
    if (g_in_ksvc || !ksvc_ready || !needs_auth) return execute(nr, a, b, c);

    if (ksvc_decide(nr, a, b, c) != 0) return (uint64_t)-1;
    g_in_ksvc = 1;
    uint64_t rc = execute(nr, a, b, c);
    g_in_ksvc = 0;
    return rc;
}

uint8_t syscall_stack[16384] __attribute__((aligned(16)));
uint8_t proc_sys_stack[16384] __attribute__((aligned(16)));
uint8_t ksvc_sys_stack[16384] __attribute__((aligned(16)));
uint8_t ksvc_wave_stack[16384] __attribute__((aligned(16)));
uint8_t vfs_sys_stack[16384] __attribute__((aligned(16)));
uint8_t vfs_wave_stack[16384] __attribute__((aligned(16)));
uint8_t nsvc_wave_stack[16384] __attribute__((aligned(16)));
uint8_t psvc_wave_stack[16384] __attribute__((aligned(16)));
uint8_t nsvc_sys_stack[16384] __attribute__((aligned(16)));
uint8_t psvc_sys_stack[16384] __attribute__((aligned(16)));

__attribute__((naked)) void syscall_entry(void) {
    __asm__ volatile(
        "cmpl $0, g_ring3(%%rip)\n"
        "jne 6f\n"
        "movq %%rax, cur_regs+0(%%rip)\n"
        "movq %%rbx, cur_regs+8(%%rip)\n"
        "movq %%rcx, cur_regs+16(%%rip)\n"
        "movq %%rdx, cur_regs+24(%%rip)\n"
        "movq %%rsi, cur_regs+32(%%rip)\n"
        "movq %%rdi, cur_regs+40(%%rip)\n"
        "movq %%rbp, cur_regs+48(%%rip)\n"
        "movq %%rsp, cur_regs+56(%%rip)\n"
        "movq %%r8, cur_regs+64(%%rip)\n"
        "movq %%r9, cur_regs+72(%%rip)\n"
        "movq %%r10, cur_regs+80(%%rip)\n"
        "movq %%r11, cur_regs+88(%%rip)\n"
        "movq %%r12, cur_regs+96(%%rip)\n"
        "movq %%r13, cur_regs+104(%%rip)\n"
        "movq %%r14, cur_regs+112(%%rip)\n"
        "movq %%r15, cur_regs+120(%%rip)\n"
        "jmp 5f\n"
        "6:\n"
        "movq %%rax, child_sys_regs+0(%%rip)\n"
        "movq %%rbx, child_sys_regs+8(%%rip)\n"
        "movq %%rcx, child_sys_regs+16(%%rip)\n"
        "movq %%rdx, child_sys_regs+24(%%rip)\n"
        "movq %%rsi, child_sys_regs+32(%%rip)\n"
        "movq %%rdi, child_sys_regs+40(%%rip)\n"
        "movq %%rbp, child_sys_regs+48(%%rip)\n"
        "movq %%rsp, child_sys_regs+56(%%rip)\n"
        "movq %%r8, child_sys_regs+64(%%rip)\n"
        "movq %%r9, child_sys_regs+72(%%rip)\n"
        "movq %%r10, child_sys_regs+80(%%rip)\n"
        "movq %%r11, child_sys_regs+88(%%rip)\n"
        "movq %%r12, child_sys_regs+96(%%rip)\n"
        "movq %%r13, child_sys_regs+104(%%rip)\n"
        "movq %%r14, child_sys_regs+112(%%rip)\n"
        "movq %%r15, child_sys_regs+120(%%rip)\n"
        "5:\n"
        "cmpl $0, g_in_vfs(%%rip)\n"
        "jne 4f\n"
        "cmpl $0, g_in_ksvc(%%rip)\n"
        "jne 8f\n"
        "cmpl $0, g_in_nsvc(%%rip)\n"
        "jne 10f\n"
        "cmpl $0, g_in_psvc(%%rip)\n"
        "jne 11f\n"
        "cmpl $0, g_ring3(%%rip)\n"
        "jne 7f\n"
        "leaq syscall_stack+16384(%%rip), %%rsp\n"
        "jmp 9f\n"
        "7:\n"
        "leaq proc_sys_stack+16384(%%rip), %%rsp\n"
        "jmp 9f\n"
        "8:\n"
        "leaq ksvc_sys_stack+16384(%%rip), %%rsp\n"
        "jmp 9f\n"
        "4:\n"
        "leaq vfs_sys_stack+16384(%%rip), %%rsp\n"
        "jmp 9f\n"
        "10:\n"
        "leaq nsvc_sys_stack+16384(%%rip), %%rsp\n"
        "jmp 9f\n"
        "11:\n"
        "leaq psvc_sys_stack+16384(%%rip), %%rsp\n"
        "9:\n"
        "movq %%rdx, %%rcx\n"
        "movq %%rsi, %%rdx\n"
        "movq %%rdi, %%rsi\n"
        "movq %%rax, %%rdi\n"
        "call syscall_gate\n"
        "cmpl $0, g_resume_parent(%%rip)\n"
        "jne 2f\n"
        "cmpl $0, g_ring3(%%rip)\n"
        "jne 3f\n"
        "movq %%rax, cur_regs+0(%%rip)\n"
        "movq cur_regs+8(%%rip), %%rbx\n"
        "movq cur_regs+24(%%rip), %%rdx\n"
        "movq cur_regs+32(%%rip), %%rsi\n"
        "movq cur_regs+40(%%rip), %%rdi\n"
        "movq cur_regs+48(%%rip), %%rbp\n"
        "movq cur_regs+64(%%rip), %%r8\n"
        "movq cur_regs+72(%%rip), %%r9\n"
        "movq cur_regs+80(%%rip), %%r10\n"
        "movq cur_regs+96(%%rip), %%r12\n"
        "movq cur_regs+104(%%rip), %%r13\n"
        "movq cur_regs+112(%%rip), %%r14\n"
        "movq cur_regs+120(%%rip), %%r15\n"
        "movq cur_regs+0(%%rip), %%rax\n"
        "movq cur_regs+56(%%rip), %%rsp\n"
        "movq cur_regs+88(%%rip), %%r11\n"
        "movq cur_regs+16(%%rip), %%rcx\n"
        "pushq %%r11\n"
        "popfq\n"
        "jmp *%%rcx\n"
        "3:\n"
        "movq %%rax, child_sys_regs+0(%%rip)\n"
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
        "movw $0x43, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "movq child_sys_regs+0(%%rip), %%rax\n"
        "pushq $0x43\n"
        "pushq child_sys_regs+56(%%rip)\n"
        "pushq child_sys_regs+88(%%rip)\n"
        "pushq $0x3B\n"
        "pushq child_sys_regs+16(%%rip)\n"
        "movq child_sys_regs+16(%%rip), %%rcx\n"
        "movq child_sys_regs+88(%%rip), %%r11\n"
        "iretq\n"
        "2:\n"
        "movl $0, g_resume_parent(%%rip)\n"
        "movq g_child_rc(%%rip), %%rax\n"
        "movq %%rax, parent_regs+0(%%rip)\n"
        "movq parent_regs+8(%%rip), %%rbx\n"
        "movq parent_regs+24(%%rip), %%rdx\n"
        "movq parent_regs+32(%%rip), %%rsi\n"
        "movq parent_regs+40(%%rip), %%rdi\n"
        "movq parent_regs+48(%%rip), %%rbp\n"
        "movq parent_regs+64(%%rip), %%r8\n"
        "movq parent_regs+72(%%rip), %%r9\n"
        "movq parent_regs+80(%%rip), %%r10\n"
        "movq parent_regs+96(%%rip), %%r12\n"
        "movq parent_regs+104(%%rip), %%r13\n"
        "movq parent_regs+112(%%rip), %%r14\n"
        "movq parent_regs+120(%%rip), %%r15\n"
        "movq parent_regs+0(%%rip), %%rax\n"
        "movq parent_regs+56(%%rip), %%rsp\n"
        "movq parent_regs+88(%%rip), %%r11\n"
        "movq parent_regs+16(%%rip), %%rcx\n"
        "pushq %%r11\n"
        "popfq\n"
        "jmp *%%rcx\n"
        : : : "memory");
}

static void setup_syscall(void) {
    irq_wave_abi(2, (uintptr_t)syscall_entry, 0, 0, 0, 0, 0);
}

static void os_boot(void) {
    kmemset(M, 0, MEM_SIZE);
    wr32(0x2000, 0x2100);
    wr32(0x2004, 0);
    wr32(0x2008, 0);
    wr32(0x200C, 1);
    wr32(0x30C0, 1);
    wr32(0x30C4, 0);
    wr32(0x30C8, 0);
    time_refresh();
    wr32(0x3010, 3);
    wr32(0x3014, 0);
    wr32(0x3028, 64);
    wr32(0x302C, 64);
    *(uint64_t *)(M + 0x3020) = (uint64_t)(uintptr_t)wave_os_refresh;

    uint32_t fb = *(uint32_t *)(uintptr_t)0x0500;
    uint16_t w = *(uint16_t *)(uintptr_t)0x0508;
    uint16_t h = *(uint16_t *)(uintptr_t)0x050C;
    uint16_t pitch = *(uint16_t *)(uintptr_t)0x0510;
    uint8_t bpp = *(uint8_t *)(uintptr_t)0x0514;
    uint8_t ready = *(uint8_t *)(uintptr_t)0x0518;
    if (ready && fb && w && h) {
        wr32(0x1000, fb);
        wr32(0x1004, w);
        wr32(0x1008, h);
        wr32(0x100C, pitch ? pitch : (uint32_t)w * ((bpp + 7) / 8));
        wr32(0x1010, bpp == 32 ? 0 : 1);
        wr32(0x1014, 1);
        wr32(0x3018, 1 | 2 | 4 | 8);
        /* Paint a dark blue field so VBE is visibly alive. */
        uint32_t pitchb = rd32(0x100C);
        uint32_t bppb = bpp ? bpp : 32;
        if (bppb >= 32 && pitchb == (uint32_t)w * 4u) {
            gpu_wave_cpu(GPU_OP_PIXFILL, (uint32_t)w * (uint32_t)h, 0x00101828, 0,
                         0, 0, (void *)(uintptr_t)fb);
        } else {
            for (uint32_t y = 0; y < h; y++) {
                uint8_t *row = (uint8_t *)(uintptr_t)(fb + y * pitchb);
                for (uint32_t x = 0; x < w; x++) {
                    if (bppb >= 32) {
                        *(uint32_t *)(row + x * 4) = 0x00101828;
                    } else if (bppb >= 24) {
                        row[x * 3] = 0x28;
                        row[x * 3 + 1] = 0x18;
                        row[x * 3 + 2] = 0x10;
                    }
                }
            }
        }
    } else {
        wr32(0x3018, 2 | 4 | 8);
    }
}

static void tsc_calibrate(void) {
    uint64_t t0, t1;
    uint16_t start = 11932; /* ~10 ms at 1.193182 MHz */
    outb(0x43, 0x30);
    outb(0x40, (uint8_t)start);
    outb(0x40, (uint8_t)(start >> 8));
    t0 = rdtsc();
    for (;;) {
        outb(0x43, 0x00);
        uint16_t cur = inb(0x40);
        cur |= (uint16_t)inb(0x40) << 8;
        if (cur == 0 || cur > start) break;
    }
    t1 = rdtsc();
    if (t1 > t0) g_tsc_hz = (t1 - t0) * 100ull;
    if (g_tsc_hz < 1000000ull) g_tsc_hz = 2000000000ull;
}
void mmu_map(uint64_t phys, uint64_t len);
uint32_t mmio_r32(uint64_t addr) { mmu_map(addr, 4); return *(volatile uint32_t *)(uintptr_t)addr; }
void mmio_w32(uint64_t addr, uint32_t v) { mmu_map(addr, 4); *(volatile uint32_t *)(uintptr_t)addr = v; }
uint8_t mmio_r8(uint64_t addr) { mmu_map(addr, 1); return *(volatile uint8_t *)(uintptr_t)addr; }
void mmio_w8(uint64_t addr, uint8_t v) { mmu_map(addr, 1); *(volatile uint8_t *)(uintptr_t)addr = v; }
uint64_t mmio_r64(uint64_t addr) { mmu_map(addr, 8); return *(volatile uint64_t *)(uintptr_t)addr; }
void mmio_w64(uint64_t addr, uint64_t v) { mmu_map(addr, 8); *(volatile uint64_t *)(uintptr_t)addr = v; }
int blk_probe(void);
int blk_rw(uint32_t lba, int write, uint8_t *buf);
int nvidia_bind(void);
static void svc_boot(void) {
    blk_scan();
    wr32(0x3060, (uint32_t)(g_disk_backend ? g_disk_backend : (g_disk_ready ? 0 : 0xFFFFFFFFu)));
    wr32(0x3064, 0);
    wr32(0x3068, 0);
    wr32(0x306C, 0);
    wr32(0x3070, 0);
    wr32(0x3074, 0);
    serial_write("SVC wave\r\n", 10);
}
static void hw_probe(void) {
    int sata = 0, nvme = 0, usb = 0, net = 0;
    for (int bus = 0; bus < 4; bus++) {
        for (int slot = 0; slot < 32; slot++) {
            uint32_t id = pci_read((uint8_t)bus, (uint8_t)slot, 0, 0);
            uint32_t cls;
            if ((id & 0xFFFFu) == 0xFFFFu) continue;
            cls = pci_read((uint8_t)bus, (uint8_t)slot, 0, 0x08);
            if (((cls >> 24) & 0xFFu) == 0x01 && ((cls >> 16) & 0xFFu) == 0x06) sata = 1;
            if (((cls >> 24) & 0xFFu) == 0x01 && ((cls >> 16) & 0xFFu) == 0x08) nvme = 1;
            if (((cls >> 24) & 0xFFu) == 0x0C && ((cls >> 16) & 0xFFu) == 0x03) usb = 1;
            if (((cls >> 24) & 0xFFu) == 0x02) net = 1;
        }
    }
    wr32(0x3040, (uint32_t)sata);
    wr32(0x3044, (uint32_t)nvme);
    wr32(0x3048, (uint32_t)usb);
    wr32(0x304C, (uint32_t)net);
    serial_write("HW sata ", 8);
    serial_putc(sata ? '1' : '0');
    serial_write(" nvme ", 6);
    serial_putc(nvme ? '1' : '0');
    serial_write(" usb ", 5);
    serial_putc(usb ? '1' : '0');
    serial_write(" net ", 5);
    serial_putc(net ? '1' : '0');
    serial_write("\r\n", 2);
}

void cpu_init(void);
void mmu_init(void);
void kmain(void) {
    uint32_t wave_bytes;
    tsc_calibrate();
    boot_tsc = rdtsc();
    serial_write("Val kernel\r\n", 12);
    serial_write("TSC ", 4);
    serial_hex16((uint32_t)(g_tsc_hz >> 16));
    serial_write("\r\n", 2);
    mmu_init();
    cpu_init();
    /* Stage2 parks the Wave payload at 0x2000000. Copy after BSS clear. */
    wave_bytes = *(uint32_t *)(uintptr_t)0x8020;
    if (wave_bytes > 0 && wave_bytes < PAYLOAD_MAX) {
        kmemcpy((void *)(uintptr_t)CODE_BASE, (const void *)(uintptr_t)PAYLOAD_PARK, wave_bytes);
        g_code_bytes = wave_bytes;
    }
    setup_syscall();
    g_vfs_mnt = 0;
    g_vfs_auxn = 0;
    os_boot();
    gpu_probe();
    gl_init_vbe();
    gpu_publish_iface();
    serial_write("GPU ", 4);
    serial_hex16(g_gpu_vendor);
    serial_write(":", 1);
    serial_hex16(g_gpu_device);
    if (g_gpu_ready) serial_write(" cuda", 5);
    else serial_write(" compute", 8);
    if (g_gl_ready) serial_write(" gl", 3);
    else serial_write(" vbe", 4);
    serial_write("\r\n", 2);
    hw_probe();
    wr32(0x30D4, 1);
    disk_boot();
    proc_boot_table();
    svc_boot();
    kstrcpy(cwd, "/");
    if (svc_pack_load() != 0) serial_write("SVC pack missing\r\n", 18);
    if (!vfs_ready) serial_write("VFS missing\r\n", 13);
    else serial_write("VFS wave\r\n", 10);
    if (!ksvc_ready) serial_write("KSVC missing\r\n", 14);
    else serial_write("KSVC wave\r\n", 11);
    if (nsvc_ready) serial_write("NSVC wave\r\n", 11);
    if (psvc_ready) {
        psvc_ask(6, 0, 0, 0);
        serial_write("PSVC wave\r\n", 11);
    }

    publish_dispatch();

    static char arg0[] = "val.wave";
    uint64_t *stack = (uint64_t *)(uintptr_t)0x8F0000;
    stack[0] = 1;
    stack[1] = (uint64_t)(uintptr_t)arg0;
    stack[2] = 0;
    stack[3] = 0;

    serial_write("Val jump Wave\r\n", 15);
    uint64_t start = CODE_BASE + *(uint32_t *)(uintptr_t)0x3030;
    __asm__ volatile(
        "mov %0, %%rsp\n"
        "jmp *%1\n"
        :
        : "r"(stack), "r"(start)
        : "memory");
}
