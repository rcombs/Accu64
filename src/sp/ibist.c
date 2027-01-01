#include "word_checks.h"
#include "probe_devices.h"
#include "scratch_code.h"

/* N64brew RSP Interface rev 5955, SP_IBIST and SP DMA. Snapper64's
 * RSPTestMode prompted these probes. CHECK deliberately sets all four
 * failure lanes. A subsequent write can silently launch another CHECK. */
enum {
    CHECK = 1,
    GO = 2,
    CLEAR = 4,
    DONE = 4,
    FAILED = 120,
    SETTLE = 200000,
    ACCU_ib_code_OFFSET = 0,
    ACCU_ib_code_BYTES = 256,
    ACCU_ib_dma_OFFSET = 0x2000,
    ACCU_ib_dma_BYTES = 128,
    ACCU_ib_save_OFFSET = 0x4000,
    ACCU_ib_save_BYTES = 8192
};
ACCU_SCRATCH_CHECK(ib_code, 256, 32);
ACCU_SCRATCH_CHECK(ib_dma, 128, 64);
ACCU_SCRATCH_CHECK(ib_save, 8192, 32);
ACCU_SCRATCH_BEFORE(ib_code, ib_dma);
ACCU_SCRATCH_BEFORE(ib_dma, ib_save);
ACCU_SCRATCH_BEFORE(ib_save, probe_packet);
static volatile uint32_t *const port = (void *)0xa4080004u, *const sp = (void *)0xa4040000u,
                                *const ram = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
extern const uint32_t ibist_image[];
static void wait_since(uint32_t start, unsigned ticks)
{
    while ((uint32_t)(TICKS_READ() - start) < ticks) {
    }
}
static void reset_test(void)
{
    /* Let even a hidden CHECK finish before forcing successful GO.
     * Clearing alone can restart the failed test. */
    wait_since(TICKS_READ(), SETTLE);
    *port = CLEAR | GO;
    wait_since(TICKS_READ(), SETTLE);
    *port = CLEAR;
}
static void restored(void) {}
static void restore(void)
{
    reset_test();
    accu_probe_restore_sp_video();
}
static struct word_report *begin(struct accu_result *r, unsigned id)
{
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_claim_sp_video(r))
        return NULL;
    struct word_report *p = word_begin(id);
    uint32_t *saved = ACCU_SCRATCH_ARRAY(ib_save, uint32_t);
    for (unsigned i = 0; i < 2048; i++)
        saved[i] = ram[i];
    accu_on_cleanup(restore);
    reset_test();
    word_expect(p, 0xffff, 0, *port, 0);
    return p;
}
static void finish(struct accu_result *r, struct word_report *p)
{
    restore();
    accu_on_cleanup(restored);
    word_expect(p, 0xffff, 1, *port, 0);
    for (unsigned i = 0; i < 2048; i++)
        word_expect(p, 0xfffe, i, ram[i], ACCU_SCRATCH_ARRAY(ib_save, uint32_t)[i]);
    word_finish(r, p);
}
static unsigned result_bits(unsigned cmd)
{
    return (cmd & 3) | (cmd & CHECK ? DONE | FAILED : cmd & GO ? DONE : 0);
}
static void registers(struct accu_result *r)
{
    struct word_report *p = begin(r, 2900);
    if (!p)
        return;
    for (unsigned i = 0; i < 8; i++) {
        /* Every three-bit command from idle, then write zero or CLEAR
         * after completion. Compare immediate and delayed status. */
        if (i)
            reset_test();
        *port = i;
        word_expect(p, i, 0, *port, i & 3);
        wait_since(TICKS_READ(), SETTLE);
        unsigned end = result_bits(i);
        word_expect(p, i, 1, *port, end);
        *port = i & 4;
        unsigned cleared = i & 4 ? 0 : end & ~3u;
        word_expect(p, i, 2, *port, cleared);
        wait_since(TICKS_READ(), 30000);
        word_expect(p, i, 3, *port, end & FAILED ? DONE | FAILED : cleared);
    }
    finish(r, p);
}

struct interval {
    uint32_t first, initial, accepted, second, changed, readback, busy, done, status;
};
typedef void (*measure_fn)(void *, unsigned, unsigned, struct interval *);
static void timing(struct accu_result *r)
{
    struct word_report *p = begin(r, 2901);
    if (!p)
        return;
    static const unsigned cases[][2] = {{1, 0}, {2, 0}, {2, 2}, {2, 1}, {1, 1}, {1, 2}};
    struct interval t[6];
    void *entry = ACCU_SCRATCH(ib_code);
    accu_install_code(entry, ibist_image, 256);
    for (unsigned i = 0; i < 6; i++) {
        if (i)
            reset_test();
        unsigned a = cases[i][0], b = cases[i][1];
        ((measure_fn)entry)(entry, CLEAR | a, b ? CLEAR | b : 0, &t[i]);
        word_expect(p, i, 0, t[i].initial, a);
        word_expect(p, i, 1, t[i].readback, b ? b : a);
        /* A live CHECK switched to GO restarts the short failing
         * sequence even though GO reads back. Both directions end in
         * a CHECK result. */
        word_expect(p, i, 2, t[i].status,
                    a == CHECK && b == GO ? GO | DONE | FAILED : result_bits(b ? b : a));
        const uint32_t *v = (const uint32_t *)&t[i];
        for (unsigned j = 0; j < 9; j++)
            word_mask(p, i, 10 + j, v[j], 0, 0);
    }
    finish(r, p);
    /* A repeated selector retains the original epoch. The command
     * lands between SW issue and LW return, completion between the
     * last busy and first done probes. 3 Count per 4 RCP clocks. */
    for (unsigned i = 0; i < 6; i++) {
        unsigned a = cases[i][0], b = cases[i][1];
        bool change = b && a != b;
        int expected = a == GO && b != CHECK ? 184320 : 24576;
        int low = t[i].busy - (change ? t[i].changed : t[i].accepted);
        int high = t[i].done - (change ? t[i].second : t[i].first);
        accu_timing_check(r, high, expected, expected + high - low);
    }
}

static bool transfer(bool out, unsigned bytes)
{
    sp[0] = 0x1080;
    sp[1] = PhysicalAddr(ACCU_SCRATCH(ib_dma));
    sp[out ? 3 : 2] = bytes - 1;
    uint32_t start = TICKS_READ();
    while (sp[6])
        if (TICKS_READ() - start > 100000)
            return false;
    return true;
}
static bool pattern(unsigned cmd, uint32_t value)
{
    if ((value >> 16) != (value & 65535))
        return false;
    unsigned x = value & 65535;
    if (!(x & (x + 1)))
        return true;
    if (cmd == CHECK)
        return false;
    unsigned y = x ^ 65535;
    return !(x & (x - 1)) || !(y & (y - 1)) || !(y & (y + 1));
}
static void memory(struct accu_result *r)
{
    struct word_report *p = begin(r, 2902);
    if (!p)
        return;
    volatile uint32_t *dma = UncachedAddr(ACCU_SCRATCH(ib_dma));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(ib_dma), 128);
    for (unsigned i = 0; i < 4; i++) {
        unsigned cmd = 1 + (i & 1);
        if (i)
            reset_test();
        for (unsigned j = 0; j < 1024; j++)
            imem[j] = 0x55550000 | j;
        for (unsigned j = 0; j < 16; j++)
            dma[j] = 0x12340000 | j;
        __asm__ volatile("sync" ::: "memory");
        *port = CLEAR | cmd;
        uint32_t start = TICKS_READ();
        /* Inside the initial zero pass, compare two distant CPU reads
         * and a DMA export, with and without competing writes. */
        if (i & 2)
            imem[987] = 0xdeadbeef;
        uint32_t x = imem[987], y = imem[1];
        bool ok = (!(i & 2) || transfer(false, 32)) && transfer(true, 32);
        uint32_t elapsed = TICKS_READ() - start;
        word_expect(p, i, 0, x, 0);
        word_expect(p, i, 1, y, 0);
        word_expect(p, i, 2, ok, 1);
        word_mask(p, i, 3, elapsed, 0, 0);
        if (!ok)
            break;
        for (unsigned j = 0; j < 16; j++)
            word_expect(p, i, 4 + j, dma[j], j < 8 ? 0 : 0x12340000 | j);
        /* Sampling is asynchronous. Grade membership for every read,
         * never the number of distinct values seen. */
        wait_since(start, 8500);
        /* Keep pattern samples in registers or the test stack. No
         * exact phase inferred from the interleaved stores. */
        uint32_t samples[64];
        for (unsigned j = 0; j < 64; j++) {
            unsigned addr = (j * 193) & 1023;
            if (i & 2)
                imem[addr] = 0xdeadbeef;
            samples[j] = imem[addr];
        }
        /* CHECK asserts the failure lanes before DONE. DMA during the
         * pattern phase must see the replicated bus values as well. */
        word_expect(p, i, 20, *port, cmd | (cmd == CHECK ? FAILED : 0));
        if (i & 2)
            for (unsigned j = 0; j < 8; j++)
                dma[j] = 0x12340000 | j;
        ok = (!(i & 2) || transfer(false, 32)) && transfer(true, 128);
        word_expect(p, i, 22, ok, 1);
        if (!ok)
            break;
        /* Sixteen consecutive beats span multiple pattern steps.
         * Both halves of each beat share one bus observation. */
        bool changed = false;
        for (unsigned j = 0; j < 32; j++) {
            uint32_t v = dma[j];
            changed |= v != dma[0];
            if (j & 1)
                word_expect(p, i, 224 + j, v, dma[j - 1]);
            word_mask(p, i, 160 + j, v, 0, 0);
            word_expect(p, i, 192 + j, pattern(cmd, v), 1);
        }
        for (unsigned j = 0; j < 64; j++) {
            word_mask(p, i, 32 + j, samples[j], 0, 0);
            word_expect(p, i, 96 + j, pattern(cmd, samples[j]), 1);
        }
        word_expect(p, i, 23, changed, 1);
        wait_since(start, SETTLE);
        word_expect(p, i, 21, *port, result_bits(cmd));
        for (unsigned j = 0; j < 1024; j++)
            word_expect(p, i, 256 + j, imem[j], UINT32_MAX);
        for (unsigned j = 0; j < 1024; j++)
            word_expect(p, i, 1280 + j, ram[j], ACCU_SCRATCH_ARRAY(ib_save, uint32_t)[j]);
    }
    finish(r, p);
}
ACCU_TEST_TABLE(accu_ibist_tests) = {
    {2900, "sp.ibist.commands", registers, .flags = ACCU_TEST_QUIET, .emit = word_emit},
    {2901, "sp.ibist.restart (Count)", timing, .flags = ACCU_TEST_QUIET, .emit = word_emit},
    {2902, "sp.ibist.memory", memory, .flags = ACCU_TEST_QUIET, .emit = word_emit},
    {0}};
