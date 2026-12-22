#ifndef VALOS_TABLE_LAYOUT_H
#define VALOS_TABLE_LAYOUT_H

#include <stdint.h>

/* Physical memory map for the native table transition.
 *
 * [0x1c00000,0x2000000) is the legacy MMU range and remains reserved.
 * [0x2000000,0x2400000) is the Wave payload.
 * [0x2400000,0x2800000) is the independent dynamic table arena.
 * [0x2800000,0x2c00000) is the SMP resource arena.
 * [0x2c00000,0x2f00000) is the runtime MMU page arena.
 * Service regions start at 0x3000000; process regions start at 0x4000000.
 * All ranges are half-open and must not be used by another owner.
 */
#define TABLE_ARENA_BASE       0x2400000ull
#define TABLE_ARENA_END        0x2800000ull
#define SMP_ARENA_BASE         0x2800000ull
#define SMP_ARENA_END          0x2c00000ull
#define MMU_POOL_BASE          0x2c00000ull
#define MMU_POOL_END           0x2f00000ull

#define PROCESS_AREA_BASE      0x4000000ull
#define PROCESS_REGION_STRIDE  0x400000ull
#define PROCESS_MEM_OFFSET     0x200000ull
#define PROCESS_MEM_BYTES      0x100000ull

/* Machine adapter for Wave-owned dynamic tables.  The allocator is bounded,
 * aligned, zeroing, and reusable; it does not know anything about table
 * records or process policy. */
uint64_t table_arena_alloc(uint64_t bytes, uint64_t align);
void table_arena_free(uint64_t ptr);

/* Process-table lifetime protocol.  Readers are counted before they load a
 * published block pointer; retired blocks are reclaimed only at a zero-reader
 * quiescent point.  The count is also updated directly by assembly frame
 * macros, so it must remain a globally visible machine word. */
extern uint64_t table_reader_count;
uint64_t table_reader_enter(void);
void table_reader_exit(void);
void table_reader_quiesce(void);
void table_arena_retire(uint64_t ptr);
void table_arena_reap(void);
void table_growth_lock(void);
void table_growth_unlock(void);

#endif
