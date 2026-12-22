/* Freestanding Val kernel. Hosts a Wave payload after the BIOS boot. */

#include "../gpu.h"
#include "../gpu_drv.h"

#include <stdint.h>
#include <stddef.h>

#include "table_layout.h"

#define MEM_BASE     0x600000ull
#define CODE_BASE    0x401000ull
#define MEM_SIZE     (1u << 20)
#define OS_RESERVE   0x4000
#define PATH_MAX     192

#define GPU_OFF      WAVE_GPU_OFF
#define FATE_OFF     0xD8000ull
#define TILE_OFF     0xD9000ull
#define LANG_OFF     0xDA000ull

extern void cpu_syscall_setup(uint64_t entry);
extern void ksvc_enter(void);
extern void ksvc_leave(void);
extern void vfs_enter(void);
extern void vfs_leave(void);
extern void nsvc_enter(void);
extern void nsvc_leave(void);
extern void psvc_enter(void);
extern void psvc_leave(void);
extern void restore_child_now(void);
extern int idle_save(void);
extern void enter_user(uint64_t rip, uint64_t rsp);
extern void syscall_entry(void);

enum { KSVC_ROUTE, KSVC_USER_SPAN, KSVC_USER_ADDR, KSVC_LINEAR_SPAN };
extern uint64_t ksvc_wave_abi(uint64_t mode, uint64_t a, uint64_t b, uint64_t c,
                              uint64_t d, uint64_t e, uint64_t f);
extern uint64_t proc_wave_abi(uint64_t op, uint64_t state, uint64_t a, uint64_t b,
                              uint64_t c, uint64_t d, uint64_t e);
static void proc_wave_init(void);
static uint64_t proc_call(uint64_t op, uint64_t a, uint64_t b, uint64_t c,
                          uint64_t d, uint64_t e);
static uint32_t proc_get32(int slot, uint32_t off);
static void proc_set32(int slot, uint32_t off, uint32_t value);
static uint64_t proc_get64(int slot, uint32_t off);
static void proc_set64(int slot, uint32_t off, uint64_t value);
static int proc_limit(void);
static int proc_child_get(int slot);
static void proc_child_set(int slot, int value);
static int proc_adapter_path(int slot);
static int proc_ipc_send(int dst, uint32_t from, const void *src, uint32_t n);
static uint32_t proc_ipc_size(int slot);
static int proc_ipc_recv(int slot, void *dst, uint32_t n);
static int proc_find_pid(uint32_t pid);
static int proc_active_count(void);
extern uint64_t sys_wave_abi(uint64_t op, uint64_t state, uint64_t nr, uint64_t a,
                             uint64_t b, uint64_t c, uint64_t unused_g);
static void sys_wave_init(void);
static uint64_t sys_wave_state[2];
static int sys_wave_ready;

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

/* ---- bounded physical arena for Wave-owned dynamic tables ---- */
typedef struct TableArenaBlock {
    uint64_t magic;
    uint64_t size;
    uint64_t next_free;
    uint64_t reserved;
} TableArenaBlock;

#define TABLE_BLOCK_USED 0x54424c4f434b45ull
#define TABLE_BLOCK_FREE 0x54424c4f43465ull
#define TABLE_BLOCK_RETIRED 0x54424c4f434552ull
#define TABLE_BLOCK_HEADER 32ull

static uint64_t table_arena_cursor;
static uint64_t table_arena_free_head;
static uint64_t table_arena_retired_head;
static int table_arena_spin;

static void table_arena_acquire(void) {
    while (!__sync_bool_compare_and_swap(&table_arena_spin, 0, 1)) {
        __asm__ volatile("pause");
    }
}

static void table_arena_release(void) {
    __sync_lock_release(&table_arena_spin);
}

static int table_arena_block_valid(uint64_t address, const TableArenaBlock *block) {
    uint64_t size;
    if (address < TABLE_ARENA_BASE || address >= TABLE_ARENA_END) return 0;
    if (block->magic != TABLE_BLOCK_USED && block->magic != TABLE_BLOCK_FREE &&
        block->magic != TABLE_BLOCK_RETIRED) return 0;
    size = block->size;
    if (size < TABLE_BLOCK_HEADER || size > TABLE_ARENA_END - address) return 0;
    return 1;
}

static int table_arena_align_up(uint64_t value, uint64_t align, uint64_t *result) {
    uint64_t adjusted;
    if (value > ~(uint64_t)0 - (align - 1)) return 0;
    adjusted = value + align - 1;
    *result = adjusted / align * align;
    return 1;
}

static void table_arena_remove_free(uint64_t address) {
    uint64_t *link = &table_arena_free_head;
    while (*link) {
        TableArenaBlock *block = (TableArenaBlock *)(uintptr_t)*link;
        if (*link == address) {
            *link = block->next_free;
            return;
        }
        link = &block->next_free;
    }
}

/* Coalesce only physically adjacent free blocks.  No live block is ever
 * merged, and all size arithmetic remains inside the explicit arena. */
static void table_arena_coalesce_locked(void) {
    int changed = 1;
    while (changed) {
        uint64_t haddr;
        changed = 0;
        haddr = table_arena_free_head;
        while (haddr && !changed) {
            TableArenaBlock *h = (TableArenaBlock *)(uintptr_t)haddr;
            uint64_t other;
            if (!table_arena_block_valid(haddr, h) || h->magic != TABLE_BLOCK_FREE) {
                haddr = h->next_free;
                continue;
            }
            other = table_arena_free_head;
            while (other) {
                TableArenaBlock *n = (TableArenaBlock *)(uintptr_t)other;
                if (other != haddr && table_arena_block_valid(other, n) &&
                    n->magic == TABLE_BLOCK_FREE) {
                    if (haddr + h->size == other) {
                        h->size += n->size;
                        table_arena_remove_free(other);
                        changed = 1;
                        break;
                    }
                    if (other + n->size == haddr) {
                        n->size += h->size;
                        table_arena_remove_free(haddr);
                        changed = 1;
                        break;
                    }
                }
                other = n->next_free;
            }
            if (!changed) haddr = h->next_free;
        }
    }
}

uint64_t table_arena_alloc(uint64_t bytes, uint64_t align) {
    uint64_t address = 0;
    uint64_t cursor;
    uint64_t data;
    uint64_t end;
    TableArenaBlock *previous = 0;
    TableArenaBlock *block;

    if (!bytes) return 0;
    if (align < 8) align = 8;
    if (align & (align - 1)) return 0;

    table_arena_acquire();
    if (!table_arena_cursor) table_arena_cursor = TABLE_ARENA_BASE;

    /* Reuse only blocks whose data address already satisfies the new alignment.
       The header remains immediately before the data, so free remains O(1). */
    block = (TableArenaBlock *)(uintptr_t)table_arena_free_head;
    while (block) {
        uint64_t h = (uint64_t)(uintptr_t)block;
        if (table_arena_block_valid(h, block) && block->magic == TABLE_BLOCK_FREE &&
            block->size >= TABLE_BLOCK_HEADER) {
            data = h + TABLE_BLOCK_HEADER;
            if ((data & (align - 1)) == 0 && bytes <= block->size - TABLE_BLOCK_HEADER) {
                if (previous) previous->next_free = block->next_free;
                else table_arena_free_head = block->next_free;
                block->magic = TABLE_BLOCK_USED;
                block->next_free = 0;
                address = data;
                break;
            }
        }
        if (!table_arena_block_valid(h, block)) break;
        previous = block;
        block = (TableArenaBlock *)(uintptr_t)block->next_free;
    }

    if (!address) {
        cursor = table_arena_cursor;
        if (cursor > ~(uint64_t)0 - TABLE_BLOCK_HEADER ||
            !table_arena_align_up(cursor + TABLE_BLOCK_HEADER, align, &data)) {
            table_arena_release();
            return 0;
        }
        if (data < TABLE_BLOCK_HEADER || data > ~(uint64_t)0 - bytes) {
            table_arena_release();
            return 0;
        }
        end = data + bytes;
        cursor = data - TABLE_BLOCK_HEADER;
        if (cursor < TABLE_ARENA_BASE || end > TABLE_ARENA_END ||
            !table_arena_align_up(end, 8, &end) || end > TABLE_ARENA_END) {
            table_arena_release();
            return 0;
        }
        block = (TableArenaBlock *)(uintptr_t)cursor;
        block->magic = TABLE_BLOCK_USED;
        block->size = end - cursor;
        block->next_free = 0;
        block->reserved = 0;
        table_arena_cursor = end;
        address = data;
    }

    kmemset((void *)(uintptr_t)address, 0, (size_t)bytes);
    table_arena_release();
    return address;
}

static void table_arena_free_locked(uint64_t address) {
    TableArenaBlock *block = (TableArenaBlock *)(uintptr_t)address;
    block->magic = TABLE_BLOCK_FREE;
    block->next_free = table_arena_free_head;
    table_arena_free_head = address;
}

void table_arena_free(uint64_t ptr) {
    uint64_t address;
    TableArenaBlock *block;
    if (!ptr || ptr < TABLE_ARENA_BASE + TABLE_BLOCK_HEADER) return;
    address = ptr - TABLE_BLOCK_HEADER;
    table_arena_acquire();
    block = (TableArenaBlock *)(uintptr_t)address;
    if (!table_arena_block_valid(address, block) || block->magic != TABLE_BLOCK_USED ||
        address + TABLE_BLOCK_HEADER != ptr) {
        table_arena_release();
        return;
    }
    table_arena_free_locked(address);
    table_arena_coalesce_locked();
    table_arena_release();
}

/* ---- process-table reader tracking and deferred reclamation ---- */
/* A reader increments the count before loading a published pointer.  A writer
 * publishes first and only retires the old block afterwards.  Consequently a
 * zero-count reaper can never free a block that a new reader can still obtain. */
typedef struct TableReaderCpu {
    uint64_t next;
    uint64_t cpu;
    uint64_t depth;
} TableReaderCpu;

uint64_t table_reader_count __attribute__((aligned(8)));
static TableReaderCpu table_reader_bootstrap = { 0, 0, 0 };
static TableReaderCpu *table_reader_cpus = &table_reader_bootstrap;
static int table_reader_spin;
static int table_growth_spin;

int smp_cpu(void);

static void table_reader_acquire(void) {
    while (!__sync_bool_compare_and_swap(&table_reader_spin, 0, 1)) {
        __asm__ volatile("pause");
    }
}
static void table_reader_release(void) {
    __sync_lock_release(&table_reader_spin);
}
static uint64_t table_reader_cpu_id(void) {
    int cpu = smp_cpu();
    return cpu > 0 ? (uint64_t)cpu : 0;
}

/* Called with table_reader_spin held.  Records are permanent: one small
 * runtime-sized record per CPU, never a fixed processor ceiling. */
static TableReaderCpu *table_reader_find(uint64_t cpu, int create) {
    TableReaderCpu *rec = table_reader_cpus;
    while (rec) {
        if (rec->cpu == cpu) return rec;
        rec = (TableReaderCpu *)(uintptr_t)rec->next;
    }
    if (!create) return 0;
    rec = (TableReaderCpu *)(uintptr_t)table_arena_alloc(sizeof(*rec), 8);
    if (!rec) return 0;
    rec->next = (uint64_t)(uintptr_t)table_reader_cpus;
    rec->cpu = cpu;
    rec->depth = 0;
    table_reader_cpus = rec;
    return rec;
}

uint64_t table_reader_enter(void) {
    uint64_t cpu = table_reader_cpu_id();
    TableReaderCpu *rec;
    table_reader_acquire();
    rec = table_reader_find(cpu, 1);
    if (!rec) {
        table_reader_release();
        return 0;
    }
    rec->depth++;
    __sync_add_and_fetch(&table_reader_count, 1);
    __sync_synchronize();
    table_reader_release();
    return 1;
}

void table_reader_exit(void) {
    uint64_t cpu = table_reader_cpu_id();
    TableReaderCpu *rec;
    table_reader_acquire();
    rec = table_reader_find(cpu, 0);
    if (rec && rec->depth) {
        rec->depth--;
        __sync_sub_and_fetch(&table_reader_count, 1);
    }
    __sync_synchronize();
    table_reader_release();
}

/* Called by C context-switch adapters immediately before a non-returning
 * assembly transfer.  All Wave reader levels on this CPU become quiescent;
 * assembly macros independently bracket their own short frame accesses. */
void table_reader_quiesce(void) {
    uint64_t cpu = table_reader_cpu_id();
    TableReaderCpu *rec;
    table_reader_acquire();
    rec = table_reader_find(cpu, 0);
    if (rec && rec->depth) {
        uint64_t depth = rec->depth;
        rec->depth = 0;
        __sync_sub_and_fetch(&table_reader_count, depth);
    }
    __sync_synchronize();
    table_reader_release();
}

void table_growth_lock(void) {
    while (!__sync_bool_compare_and_swap(&table_growth_spin, 0, 1)) {
        __asm__ volatile("pause");
    }
}
void table_growth_unlock(void) {
    __sync_lock_release(&table_growth_spin);
}

void table_arena_retire(uint64_t ptr) {
    uint64_t address;
    TableArenaBlock *block;
    if (!ptr || ptr < TABLE_ARENA_BASE + TABLE_BLOCK_HEADER) return;
    address = ptr - TABLE_BLOCK_HEADER;
    /* Make publication and all copied bytes visible before retirement. */
    __sync_synchronize();
    table_arena_acquire();
    block = (TableArenaBlock *)(uintptr_t)address;
    if (table_arena_block_valid(address, block) && block->magic == TABLE_BLOCK_USED &&
        address + TABLE_BLOCK_HEADER == ptr) {
        block->magic = TABLE_BLOCK_RETIRED;
        block->next_free = table_arena_retired_head;
        table_arena_retired_head = address;
    }
    table_arena_release();
}

void table_arena_reap(void) {
    uint64_t h;
    uint64_t remaining = 0;
    __sync_synchronize();
    table_arena_acquire();
    h = table_arena_retired_head;
    while (h) {
        TableArenaBlock *block = (TableArenaBlock *)(uintptr_t)h;
        uint64_t next;
        if (!table_arena_block_valid(h, block) || block->magic != TABLE_BLOCK_RETIRED) {
            remaining = h;
            break;
        }
        if (__sync_add_and_fetch(&table_reader_count, 0) != 0) {
            remaining = h;
            break;
        }
        next = block->next_free;
        table_arena_free_locked(h);
        h = next;
    }
    table_arena_retired_head = remaining;
    table_arena_coalesce_locked();
    table_arena_release();
    __sync_synchronize();
}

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
/* The native module owns the four-pool algorithm and the TILE slot block. */
static uint64_t *fate_slot(int off);
extern uint64_t tile_wave_abi(uint64_t op, uint64_t state, uint64_t a, uint64_t b,
                              uint64_t c, uint64_t d, uint64_t e);
static int tile_select_pool(uint64_t need) {
    return (int)tile_wave_abi(1, (uint64_t)(uintptr_t)(M + TILE_OFF), need, 0, 0, 0, 0);
}
uint64_t wave_tile_dispatch(void) {
    return tile_wave_abi(0, (uint64_t)(uintptr_t)(M + TILE_OFF), 0, 0, 0, 0, 0);
}

/* ---- Fate ---- */
static uint64_t *fate_slot(int off) { return slot64(FATE_OFF + (uint64_t)off); }
extern uint64_t fate_wave_abi(uint64_t op, uint64_t state, uint64_t a, uint64_t b,
                              uint64_t c, uint64_t d, uint64_t e);
uint64_t wave_fate_dispatch(void) {
    return fate_wave_abi(0, (uint64_t)(uintptr_t)(M + FATE_OFF), 0, 0, 0, 0, 0);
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
/* Fd and Pipe record layouts are owned by fd_core.wave; C keeps only the
 * stable publication slots, never the records themselves. */
static uint64_t fd_slots[2];

extern uint64_t fd_wave_abi(uint64_t op, uint64_t state, uint64_t a, uint64_t b,
                            uint64_t c, uint64_t d, uint64_t e);
static uint64_t fd_wave_state[16];
static int fd_wave_ready;
static void fd_wave_init(void) {
    uint64_t rc;
    if (fd_wave_ready) return;
    fd_wave_state[10] = (uint64_t)(uintptr_t)fd_slots;
    rc = fd_wave_abi(7, (uint64_t)(uintptr_t)fd_wave_state,
                     (uint64_t)(uintptr_t)time_refresh,
                     (uint64_t)(uintptr_t)table_arena_alloc,
                     TABLE_ARENA_BASE, TABLE_ARENA_END,
                     (uint64_t)(uintptr_t)table_arena_free);
    if (rc != 0) return;
    fd_wave_ready = 1;
}
static uint64_t fd_wave_call(uint64_t op, uint64_t a, uint64_t b, uint64_t c,
                             uint64_t d, uint64_t e) {
    /* kmain registers the state once before cpu_init/SMP; never lazy-init here. */
    if (!fd_wave_ready) return (uint64_t)-1;
    return fd_wave_abi(op, (uint64_t)(uintptr_t)fd_wave_state, a, b, c, d, e);
}
static uint64_t fd_inspect(uint64_t fd, uint64_t field) {
    return fd_wave_call(11, fd, field, 0, 0, 0);
}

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
    return (int)fd_wave_call(0, (uint64_t)node, (uint64_t)dir, 0, 0, 0);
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
uint64_t smp_apic_id(void);
int smp_enable_x2apic(void);
int smp_core_free(int core);
void smp_assign(int core, int slot);
void kern_release_all(void);
int kern_depth(void);
int kern_held_by_ap(void);
uint64_t mmu_user_stack_phys(int cpu);
uint64_t smp_sys_regs_ptr(int core);
void ap_enter_user(uint64_t rip, uint64_t rsp);
void ap_resume_user(uint64_t *regs, uint64_t rip, uint64_t rsp, uint64_t rflags);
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
    (void)fd_wave_call(1, (uint64_t)fd, 0, 0, 0, 0);
}

static int fd_dup_to(int old, int neu) {
    return (int)fd_wave_call(2, (uint64_t)old, (uint64_t)neu, 0, 0, 0);
}

static uint64_t pipe_read(int p, uint8_t *buf, uint64_t n) {
    return fd_wave_call(3, (uint64_t)p, (uint64_t)(uintptr_t)buf, n, 0, 0);
}

static uint64_t pipe_write(int p, const uint8_t *buf, uint64_t n) {
    return fd_wave_call(4, (uint64_t)p, (uint64_t)(uintptr_t)buf, n, 0, 0);
}

static int sys_pipe(uint64_t dstp) {
    uint64_t *dst = (uint64_t *)(uintptr_t)wave_ptr(dstp);
    if (!dst) return -1;
    return (int)fd_wave_call(5, (uint64_t)(uintptr_t)dst, 0, 0, 0, 0);
}

static void stdio_restore(void) {
    (void)fd_wave_call(6, 0, 0, 0, 0, 0);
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
static uint64_t bootstrap_cur_regs[16];
static uint64_t bootstrap_child_sys_regs[16];
static uint64_t bootstrap_parent_regs[16];
uint64_t *cur_regs = bootstrap_cur_regs;
uint64_t *child_sys_regs = bootstrap_child_sys_regs;
uint64_t *parent_regs = bootstrap_parent_regs;
static char exec_a0[PATH_MAX], exec_a1[PATH_MAX], exec_a2[PATH_MAX], exec_a3[PATH_MAX];
/* Stable slots for every dynamically owned process/snapshot array. */
static uint64_t proc_slots[91];

static void copy_user_str(char *dst, uint64_t ptr, size_t cap) {
    if (!sys_wave_ready) sys_wave_init();
    (void)sys_wave_abi(2, (uint64_t)(uintptr_t)sys_wave_state,
                        (uint64_t)(uintptr_t)dst, ptr, (uint64_t)cap, 0, 0);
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
    (void)fate_wave_abi(1, (uint64_t)(uintptr_t)(M + FATE_OFF),
                        (uint64_t)(uintptr_t)time_refresh, 0, 0, 0, 0);
    *slot64(FATE_OFF + 0x08) = (uint64_t)(uintptr_t)wave_fate_dispatch;
    *slot64(FATE_OFF + 0x10) = 1;
    *slot64(TILE_OFF + 0x08) = (uint64_t)(uintptr_t)wave_tile_dispatch;
    *slot64(TILE_OFF + 0x10) = 1;
    *slot64(LANG_OFF + 0x08) = (uint64_t)(uintptr_t)wave_lang_dispatch;
    *slot64(LANG_OFF + 0x10) = 1;
}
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

/* proc_core publishes these slots after each atomic table-block replacement. */
#define PROC_WAVE_STATE_QWORDS 270
static uint64_t proc_wave_state[PROC_WAVE_STATE_QWORDS];
static uint64_t proc_wave_table[107];
static int proc_wave_ready;
static char proc_wave_name[PATH_MAX] = "/wavec.wave";
#define SYS_WAVE_TABLE_QWORDS 41
static uint64_t sys_wave_table[SYS_WAVE_TABLE_QWORDS];
static uint64_t sys_wave_request[6];
static char sys_wave_path0[PATH_MAX];
static char sys_wave_path1[PATH_MAX];
static int g_proc_lim = 2;
static int g_cur;
static uint32_t g_next_pid = 2;
static int g_session;
int g_ring3;

static uint64_t proc_call(uint64_t op, uint64_t a, uint64_t b, uint64_t c,
                          uint64_t d, uint64_t e) {
    if (!proc_wave_ready) proc_wave_init();
    return proc_wave_abi(op, (uint64_t)(uintptr_t)proc_wave_state,
                         a, b, c, d, e);
}
static uint32_t proc_get32(int slot, uint32_t off) {
    return (uint32_t)proc_call(23, (uint64_t)slot, off, 0, 0, 0);
}
static void proc_set32(int slot, uint32_t off, uint32_t value) {
    (void)proc_call(24, (uint64_t)slot, off, value, 0, 0);
}
static uint64_t proc_get64(int slot, uint32_t off) {
    return proc_call(25, (uint64_t)slot, off, 0, 0, 0);
}
static void proc_set64(int slot, uint32_t off, uint64_t value) {
    (void)proc_call(26, (uint64_t)slot, off, value, 0, 0);
}
static int proc_limit(void) {
    /* g_proc_lim is the scalar mirror published by proc_core on every grow. */
    return g_proc_lim;
}
static int proc_child_get(int slot) {
    return (int)proc_call(28, (uint64_t)slot, 0, 0, 0, 0);
}
static void proc_child_set(int slot, int value) {
    (void)proc_call(29, (uint64_t)slot, (uint64_t)value, 0, 0, 0);
}
static int proc_adapter_path(int slot) {
    return (int)proc_call(30, (uint64_t)slot, 0, 0, 0, 0);
}
static int proc_ipc_send(int dst, uint32_t from, const void *src, uint32_t n) {
    return (int)proc_call(31, (uint64_t)dst, from, (uint64_t)(uintptr_t)src, n, 0);
}
static uint32_t proc_ipc_size(int slot) {
    return (uint32_t)proc_call(32, (uint64_t)slot, 0, 0, 0, 0);
}
static int proc_ipc_recv(int slot, void *dst, uint32_t n) {
    return (int)proc_call(33, (uint64_t)slot, (uint64_t)(uintptr_t)dst, n, 0, 0);
}
static int proc_find_pid(uint32_t pid) {
    return (int)proc_call(34, pid, 0, 0, 0, 0);
}
static int proc_active_count(void) {
    return (int)proc_call(35, 0, 0, 0, 0, 0);
}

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
        mmu_map_proc(proc_get64(ksvc_saved_cur, 24), proc_get64(ksvc_saved_cur, 32));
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



static uint64_t ksvc_decide(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint8_t *km;
    if (!ksvc_ready || g_in_ksvc) return (uint64_t)-1;
    ksvc_saved_ring = g_ring3;
    ksvc_saved_cur = g_cur;
    ksvc_saved_nest = g_nest;
    kmemcpy(ksvc_caller_regs, g_ring3 ? child_sys_regs : cur_regs, 128);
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
        if (fd_inspect(a, 0) != 0) {
            ksvc_fd_used = 1;
            ksvc_fd_kind = fd_inspect(a, 1);
            if (ksvc_fd_kind == 0) {
                ksvc_fd_owner = fd_inspect(a, 2);
                ksvc_fd_perm = fd_inspect(a, 3);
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
    kmemcpy(ksvc_saved_ring ? child_sys_regs : cur_regs, ksvc_caller_regs, 128);
    return ksvc_result;
}

static void vfs_map_caller(void) {
    /* g_in_ksvc stays set while the caller syscall runs after policy.
       Only a live ksvc image should be remapped here. */
    if (g_ksvc_run)
        mmu_map_proc(KSVC_CODE, KSVC_MEM);
    else if (vfs_saved_cur > 0)
        mmu_map_proc(proc_get64(vfs_saved_cur, 24), proc_get64(vfs_saved_cur, 32));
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



static uint64_t vfs_ask(uint64_t nr, uint64_t a, uint64_t b, uint64_t c, const char *p0, const char *p1) {
    uint8_t *vm;
    if (!vfs_ready || g_in_vfs) return (uint64_t)-1;
    vfs_saved_ring = g_ring3;
    vfs_saved_cur = g_cur;
    kmemcpy(vfs_caller_regs, g_ring3 ? child_sys_regs : cur_regs, 128);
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
    kmemcpy(vfs_saved_ring ? child_sys_regs : cur_regs, vfs_caller_regs, 128);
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


static uint64_t nsvc_ask(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint8_t *sm;
    uint64_t n;
    (void)c;
    if (!nsvc_ready || g_in_nsvc || g_in_vfs || g_in_ksvc) return (uint64_t)-1;
    nsvc_saved_ring = g_ring3;
    nsvc_saved_cur = g_cur;
    kmemcpy(nsvc_caller_regs, g_ring3 ? child_sys_regs : cur_regs, 128);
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
    if (nsvc_saved_cur > 0) mmu_map_proc(proc_get64(nsvc_saved_cur, 24), proc_get64(nsvc_saved_cur, 32));
    else mmu_map_os();
    if ((nr == 58 || nr == 63) && (int64_t)nsvc_result > 0) {
        n = nsvc_result;
        if (n > 512) n = 512;
        kmemcpy((void *)(uintptr_t)wave_ptr(262144), nsvc_bounce, (size_t)n);
    }
    if (!nsvc_saved_ring) publish_dispatch();
    kmemcpy(nsvc_saved_ring ? child_sys_regs : cur_regs, nsvc_caller_regs, 128);
    return nsvc_result;
}

static uint64_t psvc_ask(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    uint8_t *sm;
    (void)c;
    if (!psvc_ready || g_in_psvc || g_in_nsvc || g_in_vfs || g_in_ksvc) return (uint64_t)-1;
    psvc_saved_ring = g_ring3;
    psvc_saved_cur = g_cur;
    kmemcpy(psvc_caller_regs, g_ring3 ? child_sys_regs : cur_regs, 128);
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
    if (psvc_saved_cur > 0) mmu_map_proc(proc_get64(psvc_saved_cur, 24), proc_get64(psvc_saved_cur, 32));
    else mmu_map_os();
    if (!psvc_saved_ring) publish_dispatch();
    kmemcpy(psvc_saved_ring ? child_sys_regs : cur_regs, psvc_caller_regs, 128);
    return psvc_result;
}

static int g_want_bg;
static int g_bg;
static uint32_t g_slice;
static uint32_t g_slice_lim = 40;
uint64_t g_child_rip;
uint64_t g_child_rsp;
uint64_t g_child_rflags;
/* g_ap_fresh moved to smp_core state */
static int g_ap_exited;
static int ap_saved_cur, ap_saved_ring, ap_saved_nest, ap_saved_bg;
int smp_fresh(int core);
void smp_fresh_set(int core, int value);

void mmu_map_os(void);
void mmu_map_proc(uint64_t code_phys, uint64_t mem_phys);
void cpu_halt(void);
void cpu_reboot(void);
void resume_parent_now(void);

/* Non-returning context switches must drop Wave reader sections before the
 * assembly transfer.  The assembly frame macros independently protect their
 * short accesses after this quiescent point. */
static void proc_idle_back_adapter(void) {
    table_reader_quiesce();
    idle_back();
}
static void proc_resume_parent_adapter(void) {
    table_reader_quiesce();
    resume_parent_now();
}
static void proc_restore_child_adapter(void) {
    table_reader_quiesce();
    restore_child_now();
}
static void proc_enter_user_adapter(uint64_t rip, uint64_t rsp) {
    table_reader_quiesce();
    enter_user(rip, rsp);
}
static void proc_ap_enter_user_adapter(uint64_t rip, uint64_t rsp) {
    table_reader_quiesce();
    ap_enter_user(rip, rsp);
}
static void proc_ap_resume_user_adapter(uint64_t *regs, uint64_t rip,
                                        uint64_t rsp, uint64_t rflags) {
    table_reader_quiesce();
    ap_resume_user(regs, rip, rsp, rflags);
}

static void proc_boot_table(void) {
    if (!proc_wave_ready) proc_wave_init();
    fd_wave_init();
    (void)proc_wave_abi(0, (uint64_t)(uintptr_t)proc_wave_state, 0, 0, 0, 0, 0);
}
static void nest_restore(void) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(7, (uint64_t)(uintptr_t)proc_wave_state, 0, 0, 0, 0, 0);
}


void proc_on_tick(uint64_t *frame) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(1, (uint64_t)(uintptr_t)proc_wave_state,
                        (uint64_t)(uintptr_t)frame, 0, 0, 0, 0);
}


static void proc_resume_slot(int slot) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(8, (uint64_t)(uintptr_t)proc_wave_state,
                        (uint64_t)slot, 0, 0, 0, 0);
}

static int proc_slot_by_pid(uint32_t pid) {
    if (!proc_wave_ready) proc_wave_init();
    return (int)proc_wave_abi(9, (uint64_t)(uintptr_t)proc_wave_state,
                              (uint64_t)pid, 0, 0, 0, 0);
}



static void idle_run_bg(void) {
    int slot;
    if (g_idle || g_nest || g_in_ksvc) return;
    if (!proc_wave_ready) proc_wave_init();
    if (idle_save() == 0) {
        slot = (int)proc_wave_abi(6, (uint64_t)(uintptr_t)proc_wave_state,
                                  0, 0, 0, 0, 0);
        if (slot > 0) {
            g_idle = 1;
            proc_resume_slot(slot);
        }
    }
    g_idle = 0;
}

void watch_kick(void) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(5, (uint64_t)(uintptr_t)proc_wave_state, 0, 0, 0, 0, 0);
}

void watch_tick(void) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(4, (uint64_t)(uintptr_t)proc_wave_state, 0, 0, 0, 0, 0);
}

static void crash_flush(const char *line, size_t n) {
    uint64_t node;
    if (!vfs_ready || g_in_vfs || g_crash_busy) return;
    g_crash_busy = 1;
    mmu_map_os();
    vfs_ask(83, 0, 0, 0, "/var", "/");
    node = vfs_ask(2, 0, 577, 0, "/var/crash", "/");
    if ((int64_t)node >= 0) {
        vfs_count = (uint64_t)n;
        kmemcpy(vfs_io, line, n);
        vfs_ask(1, 0, node, 0, "/var/crash", "/");
    }
    g_crash_busy = 0;
}

void crash_note(uint64_t vec, uint64_t err, uint64_t rip) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(3, (uint64_t)(uintptr_t)proc_wave_state,
                        vec, err, rip, 0, 0);
}
int proc_on_fault(uint64_t vec, uint64_t err, uint64_t cr2) {
    if (!proc_wave_ready) proc_wave_init();
    return (int)proc_wave_abi(2, (uint64_t)(uintptr_t)proc_wave_state,
                              vec, err, cr2, 0, 0);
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
    if (!proc_wave_ready) proc_wave_init();
    return (int)proc_wave_abi(11, (uint64_t)(uintptr_t)proc_wave_state,
                              (uint64_t)core, 0, 0, 0, 0);
}

void proc_ap_save_frame(int core, uint64_t *frame) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(12, (uint64_t)(uintptr_t)proc_wave_state,
                        (uint64_t)core, (uint64_t)(uintptr_t)frame, 0, 0, 0);
}

void proc_ap_fault_done(int core) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(13, (uint64_t)(uintptr_t)proc_wave_state,
                        (uint64_t)core, 0, 0, 0, 0);
}

void proc_ap_syscall_enter(int core) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(14, (uint64_t)(uintptr_t)proc_wave_state,
                        (uint64_t)core, 0, 0, 0, 0);
}

void proc_ap_syscall_leave(int core) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(15, (uint64_t)(uintptr_t)proc_wave_state,
                        (uint64_t)core, 0, 0, 0, 0);
}

int proc_ap_exited(void) {
    if (!proc_wave_ready) proc_wave_init();
    return (int)proc_wave_abi(16, (uint64_t)(uintptr_t)proc_wave_state, 0, 0, 0, 0, 0);
}

void proc_ap_run(int core) {
    if (!proc_wave_ready) proc_wave_init();
    (void)proc_wave_abi(17, (uint64_t)(uintptr_t)proc_wave_state,
                        (uint64_t)core, 0, 0, 0, 0);
}

static uint64_t sys_exec(uint64_t pathp, uint64_t argvp, uint64_t bg) {
    if (!proc_wave_ready) proc_wave_init();
    return proc_wave_abi(10, (uint64_t)(uintptr_t)proc_wave_state,
                         pathp, argvp, bg, 0, 0);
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

static uint64_t syscall_vfs_wave(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (!sys_wave_ready) sys_wave_init();
    return sys_wave_abi(1, (uint64_t)(uintptr_t)sys_wave_state, nr, a, b, c, 0);
}

static uint64_t syscall_read(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(0, a, b, c);
}

static uint64_t syscall_write(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(1, a, b, c);
}

static uint64_t syscall_open(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(2, a, b, 0);
}

static uint64_t syscall_close(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(3, a, 0, 0);
}

static uint64_t syscall_stat(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
}

static uint64_t syscall_seek(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(8, a, b, c);
}

static uint64_t syscall_pid(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (!proc_wave_ready) proc_wave_init();
    return proc_wave_abi(18, (uint64_t)(uintptr_t)proc_wave_state, 0, 0, 0, 0, 0);
}

static uint64_t syscall_exec(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return sys_exec(a, b, 0);
}

static uint64_t syscall_exit(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (!proc_wave_ready) proc_wave_init();
    return proc_wave_abi(19, (uint64_t)(uintptr_t)proc_wave_state, 0, a, 0, 0, 0);
}

static uint64_t syscall_wait(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (!proc_wave_ready) proc_wave_init();
    return proc_wave_abi(21, (uint64_t)(uintptr_t)proc_wave_state, 0, 0, b, 0, 0);
}

static uint64_t syscall_cwd(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
}

static uint64_t syscall_chdir(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
}

static uint64_t syscall_rename(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
}

static uint64_t syscall_mkdir(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
}

static uint64_t syscall_remove(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
}

static uint64_t syscall_list(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
}

static uint64_t syscall_sync(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
}

static uint64_t syscall_setuser(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (g_session && g_user != 0) return (uint64_t)-1;
    g_user = (uint32_t)a;
    proc_set32(0, 8, g_user);
    return g_user;
}

static uint64_t syscall_preserve(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    return syscall_vfs_wave(nr, a, b, c);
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
        if (g_ring3 && g_cur > 0 && g_cur < proc_limit() && (g_user == 0 || g_user == 1)) {
            if (proc_adapter_path(g_cur)) adapt = 1;
        }
        if (!adapt && (g_ring3 || (proc_get32(g_cur, 12) & CAP_HW) == 0)) return (uint64_t)-1;
    }
    if (op == 20) {
        int dst;
        uint32_t n;
        uint64_t srcp = wave_ptr(c);
        const uint8_t *src;
        if (user_from_ring() && !user_span_ok(srcp, 2, 0)) return (uint64_t)-1;
        src = (const uint8_t *)(uintptr_t)srcp;
        if (!src) return (uint64_t)-1;
        dst = proc_find_pid((uint32_t)b);
        if (dst < 0) return (uint64_t)-1;
        n = src[0] | ((uint32_t)src[1] << 8);
        if (user_from_ring() && !user_span_ok(srcp, 2 + n, 0)) return (uint64_t)-1;
        if (n > 252) n = 252;
        if (proc_ipc_send(dst, (uint32_t)proc_get32(g_cur, 0), src + 2, n) != 0)
            return (uint64_t)-1;
        return n;
    }
    if (op == 21) {
        uint64_t dstp = wave_ptr(b);
        uint8_t *dst;
        uint32_t n = proc_ipc_size(g_cur);
        if (user_from_ring() && !user_span_ok(dstp, 2 + n, 1)) return (uint64_t)-1;
        dst = (uint8_t *)(uintptr_t)dstp;
        if (!dst || !n) return (uint64_t)-1;
        if (proc_ipc_recv(g_cur, dst, n) != 0) return (uint64_t)-1;
        return n;
    }
    if (op == 22) {
        uint32_t idx = (uint32_t)b;
        if (idx >= (uint32_t)proc_limit() || proc_get32(idx, 16) == PST_FREE) return 0;
        return (uint64_t)proc_get32(idx, 0) | ((uint64_t)proc_get32(idx, 16) << 16) |
               ((uint64_t)proc_get32(idx, 8) << 24) | ((uint64_t)proc_get32(idx, 20) << 32) |
               ((uint64_t)proc_get32(idx, 48) << 40);
    }
    if (op == 23) {
        int i;
        if (g_user != 0) return (uint64_t)-1;
        for (i = 1; i < proc_limit(); i++) if (proc_get32(i, 0) == (uint32_t)b && (proc_get32(i, 16) == PST_RUN || proc_get32(i, 16) == PST_WAIT || proc_get32(i, 16) == PST_STOP)) {
            if (g_cur == i) {
                g_exit_status = 143;
                g_child_rc = proc_get32(i, 0);
                nest_restore();
                return 0;
            }
            proc_set32(i, 16, PST_ZOMBIE);
            proc_child_set(i, 0);
            return 0;
        }
        return (uint64_t)-1;
    }
    if (op == 24) return proc_get32(g_cur, 20);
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
    if (op == 29) return proc_get32(g_cur, 12);
    if (op == 30) return (uint64_t)proc_active_count();
    if (op == 31) { g_session = 1; return 1; }
    if (op == 44) {
        if (!vfs_ready) return (uint64_t)-1;
        return vfs_ask(88, 0, 0, 0, cwd, cwd);
    }
    if (op == 43) {
        int i;
        if (g_ring3 || g_cur || g_nest) return (uint64_t)-1;
        for (i = 1; i < proc_limit(); i++) {
            if (proc_get32(i, 16) == PST_RUN || proc_get32(i, 16) == PST_WAIT) return (uint64_t)-1;
        }
        (void)fd_wave_call(14, 3, 0, 0, 0, 0);
        stdio_restore();
        g_session = 0;
        g_user = 0;
        proc_set32(0, 8, 0);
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
        return sys_exec(wave_ptr(b), 0, 1);
    }
    if (op == 35) {
        int slot = proc_slot_by_pid((uint32_t)b);
        uint32_t start;
        if (slot < 0) return (uint64_t)-1;
        start = cpu_ticks();
        for (;;) {
            if (proc_get32(slot, 16) == PST_STOP) return (uint64_t)-2;
            if (proc_get32(slot, 48) == 0 && proc_get32(slot, 16) == PST_WAIT && proc_child_get(slot)) proc_resume_slot(slot);
            if (proc_get32(slot, 16) == PST_ZOMBIE) {
                uint32_t pid = proc_get32(slot, 0);
                proc_set32(slot, 16, PST_FREE);
                proc_child_set(slot, 0);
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
        if (g_user != 0 && proc_get32(slot, 8) != g_user) return (uint64_t)-1;
        state = proc_get32(slot, 16);
        if (psvc_ready) state = (uint32_t)psvc_ask(2, state, c, 0);
        else if (c == 9 || c == 15 || c == 2) state = PST_ZOMBIE;
        if (state == PST_ZOMBIE) {
            proc_set32(slot, 16, PST_ZOMBIE);
            proc_child_set(slot, 0);
        } else if (state == PST_RUN && c == 18) {
            proc_set32(slot, 16, PST_WAIT);
        } else proc_set32(slot, 16, state);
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
    if (op == 67) return (uint64_t)proc_get32(g_cur, 48);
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
    if (op == 70) return smp_core_free((int)b) ? 1 : 0;
    if (op == 71) return smp_apic_id();
    if (op == 72) return smp_enable_x2apic() ? 1 : 0;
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

/* Wave sys_core calls this three-argument adapter through bare.call. */
static uint64_t sys_route_handler(uint64_t nr, uint64_t a, uint64_t *auth) {
    return ksvc_wave_abi(
        KSVC_ROUTE, nr, a, (uint64_t)(uintptr_t)syscall_bindings,
        sizeof(syscall_bindings) / sizeof(syscall_bindings[0]),
        (uint64_t)user_from_ring(), (uint64_t)(uintptr_t)auth);
}

uint64_t syscall_dispatch(uint64_t nr, uint64_t a, uint64_t b, uint64_t c) {
    if (!sys_wave_ready) sys_wave_init();
    return sys_wave_abi(4, (uint64_t)(uintptr_t)sys_wave_state,
                        nr, a, b, c, 0);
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


static void setup_syscall(void) {
    cpu_syscall_setup((uintptr_t)syscall_entry);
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

#define BOOT_P(x) ((uint64_t)(uintptr_t)(x))

static uint64_t boot_api[49];
static uint64_t boot_layout[16];
static const char *boot_messages[26];
static uint8_t boot_svc_dir[512];
static char boot_arg0[] = "val.wave";

extern uint64_t boot_wave_abi(uint64_t op, uint64_t api, uint64_t a, uint64_t b,
                              uint64_t c, uint64_t d, uint64_t e);
extern void boot_jump(uint64_t stack, uint64_t start);

static int64_t boot_ata_io(uint64_t mode, uint64_t lba, uint64_t write, uint64_t addr) {
    return ata_wave_abi(mode, lba, write, addr, 0, 0, 0);
}

static void boot_api_init(void) {
    boot_messages[0] = "Val kernel\r\n";
    boot_messages[1] = "TSC ";
    boot_messages[2] = "GPU ";
    boot_messages[3] = " cuda";
    boot_messages[4] = " compute";
    boot_messages[5] = " gl";
    boot_messages[6] = "\r\n";
    boot_messages[7] = "HW sata ";
    boot_messages[8] = " nvme ";
    boot_messages[9] = " usb ";
    boot_messages[10] = " net ";
    boot_messages[11] = " vbe";
    boot_messages[12] = "SVC wave\r\n";
    boot_messages[13] = "SVC pack missing\r\n";
    boot_messages[14] = "VFS missing\r\n";
    boot_messages[15] = "VFS wave\r\n";
    boot_messages[16] = "KSVC missing\r\n";
    boot_messages[17] = "KSVC wave\r\n";
    boot_messages[18] = "NSVC wave\r\n";
    boot_messages[19] = "PSVC wave\r\n";
    boot_messages[20] = boot_arg0;
    boot_messages[21] = "Val jump Wave\r\n";
    boot_messages[22] = "Disk none\r\n";
    boot_messages[23] = "Disk ata\r\n";
    boot_messages[24] = "Disk ahci\r\n";
    boot_messages[25] = "Disk nvme\r\n";

    boot_layout[0] = BOOT_P(VFS_CODE);
    boot_layout[1] = BOOT_P(VFS_MEM);
    boot_layout[2] = BOOT_P(&vfs_entry);
    boot_layout[3] = BOOT_P(&vfs_ready);
    boot_layout[4] = BOOT_P(KSVC_CODE);
    boot_layout[5] = BOOT_P(KSVC_MEM);
    boot_layout[6] = BOOT_P(&ksvc_entry);
    boot_layout[7] = BOOT_P(&ksvc_ready);
    boot_layout[8] = BOOT_P(NSVC_CODE);
    boot_layout[9] = BOOT_P(NSVC_MEM);
    boot_layout[10] = BOOT_P(&nsvc_entry);
    boot_layout[11] = BOOT_P(&nsvc_ready);
    boot_layout[12] = BOOT_P(PSVC_CODE);
    boot_layout[13] = BOOT_P(PSVC_MEM);
    boot_layout[14] = BOOT_P(&psvc_entry);
    boot_layout[15] = BOOT_P(&psvc_ready);

    boot_api[0] = BOOT_P(serial_write);
    boot_api[1] = BOOT_P(serial_putc);
    boot_api[2] = BOOT_P(serial_hex16);
    boot_api[3] = BOOT_P(mmu_init);
    boot_api[4] = BOOT_P(cpu_init);
    boot_api[5] = BOOT_P(time_refresh);
    boot_api[6] = BOOT_P(wave_os_refresh);
    boot_api[7] = BOOT_P(gpu_probe);
    boot_api[8] = BOOT_P(gl_init_vbe);
    boot_api[9] = BOOT_P(gpu_publish_iface);
    boot_api[10] = BOOT_P(gl_fill_span);
    boot_api[11] = BOOT_P(setup_syscall);
    boot_api[12] = BOOT_P(fd_wave_init);
    boot_api[13] = BOOT_P(proc_boot_table);
    boot_api[14] = BOOT_P(blk_scan);
    boot_api[15] = 0;
    boot_api[16] = BOOT_P(psvc_ask);
    boot_api[17] = BOOT_P(pci_read);
    boot_api[18] = BOOT_P(publish_dispatch);
    boot_api[19] = BOOT_P(&g_tsc_hz);
    boot_api[20] = BOOT_P(&boot_tsc);
    boot_api[21] = BOOT_P(&g_code_bytes);
    boot_api[22] = BOOT_P(&vfs_ready);
    boot_api[23] = BOOT_P(&ksvc_ready);
    boot_api[24] = BOOT_P(&g_gpu_vendor);
    boot_api[25] = BOOT_P(&g_gpu_device);
    boot_api[26] = BOOT_P(&g_gpu_ready);
    boot_api[27] = BOOT_P(&g_gl_ready);
    boot_api[28] = BOOT_P(&g_disk_backend);
    boot_api[29] = BOOT_P(&g_disk_ready);
    boot_api[30] = BOOT_P(cwd);
    boot_api[31] = BOOT_P(&nsvc_ready);
    boot_api[32] = BOOT_P(CODE_BASE);
    boot_api[33] = 0x8020ull;
    boot_api[34] = BOOT_P(PAYLOAD_PARK);
    boot_api[35] = BOOT_P(PAYLOAD_MAX);
    boot_api[36] = BOOT_P(MEM_SIZE);
    boot_api[37] = 0x8F0000ull;
    boot_api[38] = BOOT_P(boot_messages);
    boot_api[39] = BOOT_P(&psvc_ready);
    boot_api[40] = BOOT_P(boot_jump);
    boot_api[41] = BOOT_P(boot_ata_io);
    boot_api[42] = BOOT_P(blk_rw);
    boot_api[43] = BOOT_P(&g_data_lba);
    boot_api[44] = BOOT_P(&g_data_secs);
    boot_api[45] = BOOT_P(FS_BOUNCE);
    boot_api[46] = BOOT_P(blk_probe);
    boot_api[47] = BOOT_P(boot_svc_dir);
    boot_api[48] = BOOT_P(boot_layout);
}

static uint64_t sys_load_wave_adapter(const char *path, uint32_t *entry_out) {
    if (!sys_wave_ready) sys_wave_init();
    return sys_wave_abi(3, (uint64_t)(uintptr_t)sys_wave_state,
                        (uint64_t)(uintptr_t)path,
                        (uint64_t)(uintptr_t)entry_out, 0, 0, 0);
}

static void proc_wave_init(void) {
    uint64_t rc;
    if (proc_wave_ready) return;

    /* Dynamic entries point to stable slots, not to the current array base. */
    proc_wave_table[0] = BOOT_P(&proc_slots[0]);
    proc_wave_table[1] = BOOT_P(&proc_slots[1]);
    proc_wave_table[2] = BOOT_P(&proc_slots[2]);
    proc_wave_table[3] = BOOT_P(&proc_slots[3]);
    proc_wave_table[4] = BOOT_P(&proc_slots[4]);
    proc_wave_table[5] = BOOT_P(&proc_slots[5]);
    proc_wave_table[6] = BOOT_P(&proc_slots[6]);
    proc_wave_table[7] = BOOT_P(&proc_slots[7]);
    proc_wave_table[8] = BOOT_P(&proc_slots[8]);
    proc_wave_table[9] = BOOT_P(&proc_slots[9]);
    proc_wave_table[10] = BOOT_P(&fd_slots[0]);
    proc_wave_table[11] = BOOT_P(&proc_slots[11]);
    proc_wave_table[12] = BOOT_P(&proc_slots[12]);
    proc_wave_table[13] = BOOT_P(cwd);
    proc_wave_table[14] = BOOT_P(&proc_slots[14]);
    proc_wave_table[15] = BOOT_P(&proc_slots[15]);
    proc_wave_table[16] = BOOT_P(&g_cur);
    proc_wave_table[17] = BOOT_P(&g_ring3);
    proc_wave_table[18] = BOOT_P(&g_nest);
    proc_wave_table[19] = BOOT_P(&g_bg);
    proc_wave_table[20] = BOOT_P(&g_next_pid);
    proc_wave_table[21] = BOOT_P(&g_proc_lim);
    proc_wave_table[22] = BOOT_P(&g_slice);
    proc_wave_table[23] = BOOT_P(&g_slice_lim);
    proc_wave_table[24] = BOOT_P(&g_user);
    proc_wave_table[25] = BOOT_P(&g_idle);
    proc_wave_table[26] = BOOT_P(&g_resume_parent);
    proc_wave_table[27] = BOOT_P(&g_child_rc);
    proc_wave_table[28] = BOOT_P(&g_exit_status);
    proc_wave_table[29] = BOOT_P(&g_ap_exited);
    proc_wave_table[30] = BOOT_P(&g_child_rip);
    proc_wave_table[31] = BOOT_P(&g_child_rsp);
    proc_wave_table[32] = BOOT_P(&g_child_rflags);
    proc_wave_table[33] = BOOT_P(&parent_regs);
    proc_wave_table[34] = BOOT_P(&cur_regs);
    proc_wave_table[35] = BOOT_P(&child_sys_regs);
    proc_wave_table[36] = BOOT_P(exec_a0);
    proc_wave_table[37] = BOOT_P(exec_a1);
    proc_wave_table[38] = BOOT_P(exec_a2);
    proc_wave_table[39] = BOOT_P(exec_a3);
    proc_wave_table[40] = BOOT_P(&g_want_bg);
    proc_wave_table[41] = BOOT_P(&g_in_ksvc);
    proc_wave_table[42] = BOOT_P(mmu_map_os);
    proc_wave_table[43] = BOOT_P(mmu_map_proc);
    proc_wave_table[44] = BOOT_P(publish_dispatch);
    proc_wave_table[45] = BOOT_P(psvc_ask);
    proc_wave_table[46] = BOOT_P(tile_select_pool);
    proc_wave_table[47] = BOOT_P(proc_idle_back_adapter);
    proc_wave_table[48] = BOOT_P(proc_resume_parent_adapter);
    proc_wave_table[49] = BOOT_P(proc_restore_child_adapter);
    proc_wave_table[50] = BOOT_P(idle_save);
    proc_wave_table[51] = BOOT_P(proc_enter_user_adapter);
    proc_wave_table[52] = BOOT_P(copy_user_str);
    proc_wave_table[53] = BOOT_P(ksvc_decide);
    proc_wave_table[54] = BOOT_P(sys_load_wave_adapter);
    proc_wave_table[55] = BOOT_P(os_boot);
    proc_wave_table[56] = BOOT_P(smp_on_ap);
    proc_wave_table[57] = BOOT_P(smp_assign);
    proc_wave_table[58] = BOOT_P(smp_fresh_set);
    proc_wave_table[59] = BOOT_P(smp_fresh);
    proc_wave_table[60] = BOOT_P(smp_sys_regs_ptr);
    proc_wave_table[61] = BOOT_P(kern_lock);
    proc_wave_table[62] = BOOT_P(kern_release_all);
    proc_wave_table[63] = BOOT_P(proc_ap_enter_user_adapter);
    proc_wave_table[64] = BOOT_P(proc_ap_resume_user_adapter);
    proc_wave_table[65] = BOOT_P(&g_watch_tick);
    proc_wave_table[66] = BOOT_P(&g_watch_hit);
    proc_wave_table[67] = BOOT_P(cpu_ticks);
    proc_wave_table[68] = BOOT_P(&vfs_ready);
    proc_wave_table[69] = BOOT_P(&g_in_vfs);
    proc_wave_table[70] = BOOT_P(&g_crash_busy);
    proc_wave_table[71] = BOOT_P(crash_flush);
    proc_wave_table[72] = BOOT_P(&g_input_wait);
    proc_wave_table[73] = BOOT_P(&psvc_ready);
    proc_wave_table[74] = BOOT_P(smp_core_free);
    proc_wave_table[75] = BOOT_P(mmu_user_stack_phys);
    proc_wave_table[76] = BOOT_P(proc_ap_slot);
    proc_wave_table[77] = BOOT_P(&ap_saved_cur);
    proc_wave_table[78] = BOOT_P(&ap_saved_ring);
    proc_wave_table[79] = BOOT_P(&ap_saved_nest);
    proc_wave_table[80] = BOOT_P(&ap_saved_bg);
    proc_wave_table[81] = BOOT_P(proc_wave_name);
    proc_wave_table[82] = BOOT_P(&ksvc_ready);
    proc_wave_table[83] = BOOT_P(kern_held_by_ap);
    proc_wave_table[84] = BOOT_P(serial_write);
    proc_wave_table[85] = BOOT_P(user_from_ring);
    proc_wave_table[86] = BOOT_P(user_addr);
    proc_wave_table[87] = BOOT_P(cpu_halt);
    proc_wave_table[88] = BOOT_P(&proc_slots[88]);
    proc_wave_table[89] = BOOT_P(&proc_slots[89]);
    proc_wave_table[90] = BOOT_P(table_arena_alloc);
    proc_wave_table[91] = BOOT_P(table_arena_free);
    proc_wave_table[92] = BOOT_P(fd_wave_abi);
    proc_wave_table[93] = BOOT_P(fd_wave_state);
    proc_wave_table[94] = TABLE_ARENA_BASE;
    proc_wave_table[95] = TABLE_ARENA_END;
    proc_wave_table[96] = PROCESS_AREA_BASE;
    proc_wave_table[97] = PROCESS_REGION_STRIDE;
    proc_wave_table[98] = PROCESS_MEM_OFFSET;
    proc_wave_table[99] = PROCESS_MEM_BYTES;
    proc_wave_table[100] = BOOT_P(table_reader_enter);
    proc_wave_table[101] = BOOT_P(table_reader_exit);
    proc_wave_table[102] = BOOT_P(table_reader_quiesce);
    proc_wave_table[103] = BOOT_P(table_arena_reap);
    proc_wave_table[104] = BOOT_P(table_growth_lock);
    proc_wave_table[105] = BOOT_P(table_growth_unlock);
    proc_wave_table[106] = BOOT_P(table_arena_retire);

    /* b/c are record geometry; d is only the initial process allocation.
       There is no packed capacity ceiling in the ABI. */
    rc = proc_wave_abi(20, (uint64_t)(uintptr_t)proc_wave_state,
                       (uint64_t)(uintptr_t)proc_wave_table,
                       (uint64_t)sizeof(Proc), (uint64_t)PATH_MAX, 32, 0);
    if (rc != 0) return;
    proc_wave_ready = 1;
}

static uint64_t sys_vfs_request(uint64_t *req) {
    return vfs_ask(req[0], req[1], req[2], req[3],
                   (const char *)(uintptr_t)req[4],
                   (const char *)(uintptr_t)req[5]);
}

static void sys_wave_init(void) {
    if (sys_wave_ready) return;

    sys_wave_table[0] = BOOT_P(time_refresh);
    sys_wave_table[1] = BOOT_P(watch_kick);
    sys_wave_table[2] = BOOT_P(sys_route_handler);
    sys_wave_table[3] = BOOT_P(ksvc_decide);
    sys_wave_table[4] = BOOT_P(&g_in_ksvc);
    sys_wave_table[5] = BOOT_P(&ksvc_ready);
    sys_wave_table[6] = BOOT_P(user_from_ring);
    sys_wave_table[7] = BOOT_P(user_addr);
    sys_wave_table[8] = BOOT_P(copy_user_str);
    sys_wave_table[9] = BOOT_P(kmemcpy);
    sys_wave_table[10] = BOOT_P(kstrcpy);
    sys_wave_table[11] = 0;
    sys_wave_table[12] = 0;
    sys_wave_table[13] = BOOT_P(fd_alloc);
    sys_wave_table[14] = BOOT_P(pipe_read);
    sys_wave_table[15] = BOOT_P(pipe_write);
    sys_wave_table[16] = BOOT_P(read_byte);
    sys_wave_table[17] = BOOT_P(serial_write);
    sys_wave_table[18] = BOOT_P(sys_vfs_request);
    sys_wave_table[19] = BOOT_P(sys_wave_request);
    sys_wave_table[20] = BOOT_P(&vfs_ready);
    sys_wave_table[21] = BOOT_P(&vfs_count);
    sys_wave_table[22] = BOOT_P(vfs_io);
    sys_wave_table[23] = BOOT_P(&vfs_type_out);
    sys_wave_table[24] = BOOT_P(&vfs_size_out);
    sys_wave_table[25] = BOOT_P(vfs_path_out);
    sys_wave_table[26] = BOOT_P(cwd);
    sys_wave_table[27] = BOOT_P(&vfs_owner_out);
    sys_wave_table[28] = BOOT_P(&vfs_perm_out);
    sys_wave_table[29] = BOOT_P(fd_drop);
    sys_wave_table[30] = BOOT_P(sys_wave_path0);
    sys_wave_table[31] = BOOT_P(vfs_cwd_out);
    sys_wave_table[32] = BOOT_P(sys_wave_path1);
    sys_wave_table[33] = BOOT_P(user_span_ok);
    sys_wave_table[34] = BOOT_P(&g_code_bytes);
    sys_wave_table[35] = BOOT_P(CODE_BASE);
    sys_wave_table[36] = BOOT_P(kern_lock);
    sys_wave_table[37] = BOOT_P(kern_depth);
    sys_wave_table[38] = BOOT_P(kern_unlock);
    sys_wave_table[39] = BOOT_P(fd_wave_abi);
    sys_wave_table[40] = BOOT_P(fd_wave_state);

    sys_wave_state[0] = BOOT_P(sys_wave_table);
    sys_wave_state[1] = 0;
    sys_wave_ready = 1;
}

void boot_main(void) {
    boot_api_init();
    proc_wave_init();
    sys_wave_init();
    g_vfs_mnt = 0;
    g_vfs_auxn = 0;
    (void)boot_wave_abi(0, BOOT_P(boot_api), 0, 0, 0, 0, 0);
}
