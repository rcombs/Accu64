#include "cpu/semantic.h"
#include "rdram_fixtures.h"

enum { FIRST = 2000, ROWS = 4, BYTES = 4096 };
static struct semantic_log logs[ROWS];
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static uint32_t saved_dram, saved_cart;
static bool claimed;

static bool idle(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(pi[4] & 3))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(30));
    return false;
}

static void cleanup(void)
{
    if (claimed && idle()) {
        pi[4] = 2;
        pi[0] = saved_dram;
        pi[1] = saved_cart;
        __asm__ volatile("sync" ::: "memory");
        semantic_cleanup_check(0xff40, pi[0], saved_dram);
        semantic_cleanup_check(0xff41, pi[1], saved_cart);
        claimed = false;
    }
}

static uint8_t source_byte(unsigned index)
{
    unsigned i = index / 2;

    unsigned word = (i * 0x9e37u) ^ (i >> 3) ^ 0x4567;
    return word >> ((index & 1) ? 0 : 8);
}

/* Request lengths on both sides of PI transfer boundaries. The four rows place
 * the destination on an aligned address, at an offset, or near the end of a 2 KiB
 * page. Vary the cartridge address independently by one halfword. */
static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!idle() || (pi[4] & 12) || (*mi & 16)) {
        accu_skip(r, 1);
        return;
    }
    saved_dram = pi[0];
    saved_cart = pi[1];
    claimed = true;
    accu_on_cleanup(cleanup);
    /* Reuse the ROM's portable, deterministic DMA asset. No cartridge save
       region or external game image is read or modified. */
    uint32_t source = 0;
    if (dfs_init(DFS_DEFAULT_LOCATION) == DFS_ESUCCESS && dfs_rom_size("/payload.bin") == 16384)
        source = dfs_rom_addr("/payload.bin") & 0x1fffffffu;
    if (!idle() || !source) {
        semantic_check(l, 0, 0, source, 1);
        semantic_finish(r, l);
        return;
    }
    pi[4] = 2;

    uint32_t base = (source + 511) & ~511u;
    uint8_t *const buffer = accu_scratch + 0x8000;
    volatile uint8_t *const ram = UncachedAddr(buffer);
    static const unsigned sizes[] = {1,   2,   3,   4,   5,   6,   7,   8,   16,  50,  51,
                                     52,  53,  66,  119, 120, 121, 122, 123, 124, 125, 126,
                                     127, 128, 129, 130, 131, 132, 133, 224, 284};
    unsigned arm = 0;
    for (unsigned m = 0; m < (row ? 3 : 1); ++m)
        for (unsigned cart_offset = 0; cart_offset < 2; ++cart_offset)
            for (unsigned z = 0; z < sizeof sizes / sizeof *sizes; ++z, ++arm) {
                unsigned misalign = row ? 2 + 2 * m : 0;
                unsigned anchor = row == 2 ? 2048 - 64 : row == 3 ? 2048 - 8 : 16;
                unsigned dest = anchor + misalign, requested = sizes[z];
                unsigned distance = 2048 - dest;

                /* The first block normally ends at the next 128-byte boundary
                 * relative to the anchor. A page end cuts it short. Moving the
                 * destination into the block also reduces the space left before
                 * that boundary. */
                unsigned first = row == 2 ? 64 - misalign : row == 3 ? distance : 128 - misalign;
                unsigned threshold = row == 3 ? first : first - 2;
                unsigned actual_rom = requested >= threshold ? (requested + 1) & ~1u : requested;
                int written =
                    actual_rom < first ? (int)actual_rom - (int)misalign : (int)actual_rom;
                if (written < 0)
                    written = 0;
                unsigned second = first + 128 - misalign;
                bool short_first = row == 3;
                if (short_first && (unsigned)written > second)
                    written += misalign;

                /* The two address registers advance in different units. Round
                 * cartridge consumption to halfwords and the end of the RAM write
                 * to an eight-byte boundary. Neither cursor gives the set of
                 * modified bytes. */
                unsigned cart_bytes = (actual_rom + 1) & ~1u;
                unsigned dram_bytes = ((written + misalign + 7) & ~7u) - misalign;
                data_cache_hit_writeback_invalidate(buffer, BYTES);
                for (unsigned i = 0; i < BYTES; ++i)
                    ram[i] = 0xaa;
                uint32_t cart = base + cart_offset * 2;
                pi[0] = PhysicalAddr(buffer) + dest;
                pi[1] = cart;
                __asm__ volatile("sync" ::: "memory");
                pi[3] = requested - 1;
                bool done = idle();
                semantic_check(l, arm, 1, done, 1);
                if (!done) {
                    semantic_finish(r, l);
                    return;
                }

                /* Check completion, both cursors and interrupt publication
                 * independently of the byte comparison. The final acknowledgement
                 * must also remove the PI bit from MI. */
                semantic_check(l, arm, 2, pi[0], PhysicalAddr(buffer) + dest + dram_bytes);
                semantic_check(l, arm, 3, pi[1], cart + cart_bytes);
                semantic_check(l, arm, 4, pi[4] & 15, 8);
                semantic_check(l, arm, 5, *mi & 16, 16);
                for (unsigned i = 0; i < BYTES; ++i) {
                    int x = (int)i - (int)dest;
                    unsigned expected = 0xaa;
                    if (x >= 0 && x < written) {

                        /* The 0xaa fill must survive in gaps at the block
                         * boundaries. For the short first block, compensate for
                         * the second gap when mapping later destination bytes
                         * back to ROM. */
                        unsigned first_hole = first > misalign ? first - misalign : 0;
                        bool hole = (unsigned)x >= first_hole && (unsigned)x < first;
                        if (short_first && (unsigned)x >= second && (unsigned)x < second + misalign)
                            hole = true;
                        unsigned pos = x;
                        if (short_first && pos >= second)
                            pos -= misalign;
                        if (!hole)
                            expected = source_byte(cart - source + pos);
                    }
                    semantic_check(l, arm, 16 + i, ram[i], expected);
                }
                pi[4] = 2;
                __asm__ volatile("sync" ::: "memory");
                semantic_check(l, arm, 6, *mi & 16, 0);
            }
    cleanup();

    semantic_finish(r, l);
}

static void small(struct accu_result *r) { test(r, 0); }
static void misaligned(struct accu_result *r) { test(r, 1); }
static void page(struct accu_result *r) { test(r, 2); }
static void endpage(struct accu_result *r) { test(r, 3); }
void accu_pi_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                           accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(id, name, fn) {id, name, fn, .emit = accu_pi_semantic_emit, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ((id) != 2000 ? ACCU_TEST_SLOW : 0)}
ACCU_TEST_TABLE(accu_pi_semantic_tests) = {
    ROW(2000, "pi.dma.short-length-rounding", small),
    ROW(2001, "pi.dma.misaligned-footprint", misaligned),
    ROW(2002, "pi.dma.page-split-footprint", page),
    ROW(2003, "pi.dma.short-first-page", endpage),
    {0},
};
