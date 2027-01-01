#include "rdp_word_fixture.h"
#include "scratch_code.h"

/* Snapper64 RAM9thBitCPU/RAM9thBitRDP and RDK mi.h. EBUS exposes
 * one hidden bit per byte in address order, starting at bit 3. */
enum { ACCU_ebus_code_OFFSET = 0, ACCU_ebus_code_BYTES = 64 };
ACCU_SCRATCH_CHECK(ebus_code, 64, 32);
ACCU_SCRATCH_BEFORE(ebus_code, rdpf_source);
extern const uint32_t hidden_read_image[];
typedef uint32_t (*read_fn)(void *, volatile uint32_t *, uint32_t);
static uint32_t hidden(volatile uint32_t *addr)
{
    void *entry = ACCU_SCRATCH(ebus_code);
    return ((read_fn)entry)(entry, addr, *mi_mode & 127);
}
static bool prepare(struct accu_result *r)
{
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (*mi_mode & (MI_MODE_EBUS | MI_MODE_REPEAT | MI_MODE_UPPER)) {
        accu_skip(r, 1);
        return false;
    }
    accu_install_code(ACCU_SCRATCH(ebus_code), hidden_read_image, 64);
    return true;
}
static void cpu(struct accu_result *r)
{
    if (!prepare(r))
        return;
    struct word_report *p = word_begin(2905);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame), 512);
    for (unsigned a = 0; a < 16; a++) {
        volatile uint32_t *w = rdpf_frame() + a;
        volatile uint16_t *h = (void *)w;
        volatile uint8_t *b = (void *)w;
        unsigned hi = a >> 3, lo = (a >> 1) & 1;
        /* SH duplicates bit zero into both lanes. Repair the low bytes
         * independently with SB. Both high hidden bits must survive. */
        h[0] = 0x5600 | hi;
        h[1] = 0xbc00 | lo;
        word_expect(p, a, 32, hidden(w), hi * 12 + lo * 3);
        b[1] = 0x74 | ((a >> 2) & 1);
        b[3] = 0x9a | (a & 1);
        word_expect(p, a, 33, hidden(w), a);
        word_expect(p, a, 34, *w, 0x5674bc9a | ((a & 4) << 14) | (a & 1));
        word_expect(p, a, 35, *mi_mode & MI_MODE_EBUS, 0);
    }
    word_finish(r, p);
}
static void raster(struct accu_result *r)
{
    if (!prepare(r))
        return;
    struct word_report *p = word_begin(2906);
    if (!rdpf_begin(r, &p->log))
        return;
    /* N64 Programming Manual 15.2, 15.5. Quarter-pixel right and
     * bottom edges produce counts 1..8. The seven-sample slant
     * misses only (3,3). WRAP adds seven with image reads off. */
    static const unsigned edge[][2] = {{2, 1}, {2, 2}, {2, 3}, {2, 4},
                                       {3, 3}, {3, 4}, {6, 4}, {4, 4}};
    for (unsigned a = 0; a < 16; a++) {
        unsigned n = rw_begin(a, RW_BASE | 0x108, 3, 3);
        unsigned x = 4 + (a >> 3), c = a & 7, end = 8 + edge[c][1];
        rdpf_command(&n, 0xff10000f, PhysicalAddr(ACCU_SCRATCH(rdpf_frame) + 64));
        rdpf_command(&n, 0xfa000000, UINT32_MAX);
        rdpf_command(&n, 0xed000008 | (x << 14), ((x + 1) << 14) | 12);
        rdpf_command(&n, 0x08800000 | end, (end << 16) | 8);
        rdpf_command(&n, 0, 0);
        rdpf_command(&n, x << 16, 0);
        rdpf_command(&n, (x << 16) + (edge[c][0] << 14), c == 6 ? 0xffff0000 : 0);
        volatile uint32_t *w = rdpf_frame() + 16 + 18;
        *w = 0;
        if (!rw_draw(p, a, n))
            break;
        unsigned shift = x & 1 ? 0 : 16;
        word_expect(p, a, 32, *w, (0xfffeu | (c >> 2)) << shift);
        word_expect(p, a, 33, hidden(w), (c & 3) << (shift / 8));
        word_expect(p, a, 34, *mi_mode & MI_MODE_EBUS, 0);
    }
    rdpf_cleanup();
    word_finish(r, p);
}
ACCU_TEST_TABLE(accu_hidden_tests) = {
    {2905, "rdram.ebus.partial-stores", cpu, .flags = ACCU_TEST_QUIET, .emit = word_emit},
    {2906, "rdp.ebus.coverage", raster, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {0}};
