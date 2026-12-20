/* Page allocator and high MMIO maps. Boot still identity-maps 0-4 GiB. */

#include <stdint.h>
#include <stddef.h>

#define PML4 0x90000ull
#define PDPT 0x91000ull
#define PAGE_POOL 0x1C00000ull
#define PAGE_POOL_N 256

static uint32_t g_page_next;
static uint8_t g_pd_used[512];

static uint64_t *pte(uint64_t addr) { return (uint64_t *)(uintptr_t)addr; }

static uint64_t alloc_page(void) {
    uint64_t p;
    uint8_t *b;
    uint32_t i;
    if (g_page_next >= PAGE_POOL_N) return 0;
    p = PAGE_POOL + (uint64_t)g_page_next * 4096ull;
    g_page_next++;
    b = (uint8_t *)(uintptr_t)p;
    for (i = 0; i < 4096; i++) b[i] = 0;
    return p;
}

void mmu_init(void) {
    g_page_next = 0;
}

uint64_t mmu_pages_used(void) { return g_page_next; }

void mmu_map(uint64_t phys, uint64_t len) {
    uint64_t a, end;
    if (!len) return;
    end = phys + len + 0x1FFFFFull;
    a = phys & ~0x1FFFFFull;
    end &= ~0x1FFFFFull;
    for (; a < end; a += 0x200000ull) {
        uint64_t pml4e, pdpte, pdpt_page, pd_page;
        uint32_t i4 = (uint32_t)((a >> 39) & 511u);
        uint32_t i3 = (uint32_t)((a >> 30) & 511u);
        uint32_t i2 = (uint32_t)((a >> 21) & 511u);
        if (a < 0x100000000ull) continue;
        pml4e = pte(PML4)[i4];
        if ((pml4e & 1u) == 0) {
            pdpt_page = alloc_page();
            if (!pdpt_page) return;
            pte(PML4)[i4] = pdpt_page | 3u;
        } else {
            pdpt_page = pml4e & ~0xFFFull;
        }
        pdpte = pte(pdpt_page)[i3];
        if ((pdpte & 1u) == 0) {
            pd_page = alloc_page();
            if (!pd_page) return;
            pte(pdpt_page)[i3] = pd_page | 3u;
            g_pd_used[i3] = 1;
        } else if (pdpte & 0x80u) {
            continue;
        } else {
            pd_page = pdpte & ~0xFFFull;
        }
        pte(pd_page)[i2] = (a & ~0x1FFFFFull) | 0x83u;
        __asm__ volatile("invlpg (%0)" : : "r"(a) : "memory");
    }
}
