#include "rdp_word_fixture.h"

/* Snapper64 RDPTestModeRW and RDPTestModeSpan. The four words of a
 * span entry provide two full lanes, one byte and a hole. Test every
 * page alias with independent data before trusting raster readback. */
static volatile uint32_t *const dps = (void *)0xa4200000u;
enum { ACCU_span_save_OFFSET = 0x8000, ACCU_span_save_BYTES = 528 };
ACCU_SCRATCH_CHECK(span_save, 528, 16);
ACCU_SCRATCH_BEFORE(rdpf_live, span_save);
ACCU_SCRATCH_BEFORE(span_save, rdpf_frame);
#define saved ACCU_SCRATCH_ARRAY(span_save, uint32_t)
static uint32_t read_span(unsigned i)
{
    dps[2] = i;
    return dps[3];
}
static void write_span(unsigned i, uint32_t value)
{
    dps[2] = i;
    dps[3] = value;
}
static void restore_span(void)
{
    if (saved[130]) {
        dps[1] = 1;
        for (unsigned i = 0; i < 128; i++)
            write_span(i, saved[i]);
        dps[2] = saved[128];
        dps[1] = saved[129];
        saved[130] = 0;
    }
    rdpf_cleanup();
}
static struct word_report *begin(struct accu_result *r, unsigned id)
{
    struct word_report *p = word_begin(id);
    if (!rdpf_begin(r, &p->log))
        return NULL;
    saved[128] = dps[2];
    saved[129] = dps[1];
    dps[1] = 1;
    for (unsigned i = 0; i < 128; i++)
        saved[i] = read_span(i);
    saved[130] = 1;
    accu_on_cleanup(restore_span);
    return p;
}
static uint32_t lane(unsigned i, uint32_t x)
{
    return (i & 3) < 2 ? x : (i & 3) == 2 ? x & 255 : 0;
}
static void access_test(struct accu_result *r)
{
    struct word_report *p = begin(r, 2903);
    if (!p)
        return;
    for (unsigned a = 0; a < 3; a++) {
        /* Tagged words in the last page must win over all seven aliases. */
        for (unsigned i = 0; i < 1024; i++) {
            uint32_t x = 0x13579bdfu + i * 0x9e3779b9u + (i >> 7);
            write_span(i, a == 0 ? UINT32_MAX : a == 1 ? x : ~x);
        }
        for (unsigned i = 0; i < 1024; i++) {
            unsigned last = 896 + (i & 127);
            uint32_t x = 0x13579bdfu + last * 0x9e3779b9u + 7;
            word_expect(p, a, 32 + i, read_span(i), lane(i, a == 0 ? UINT32_MAX : a == 1 ? x : ~x));
        }
    }
    restore_span();
    word_finish(r, p);
}
static void raster(struct accu_result *r)
{
    struct word_report *p = begin(r, 2904);
    if (!p)
        return;
    /* Entry zero can retain a previous pipeline word. Drive the
     * same color through a full five-line primer before seeding. */
    for (unsigned v = 0; v <= 8; v++) {
        unsigned a = v ? v - 1 : 7;
        /* Change the last visible scanline and move a sloping right
         * edge through the clip. Seed the entire port before each draw. */
        dps[1] = 1;
        for (unsigned i = 0; i < 128; i++)
            write_span(i, 0x55555555);
        dps[1] = 0;
        unsigned n = rw_begin(v ? a : 0xfffd, RW_BASE | SOM_COVERAGE_DEST_ZAP, 3, 3);
        rdpf_command(&n, 0xfa000000, 0xba652dff);
        unsigned bottom = 2 + (a & 3);
        rdpf_command(&n, 0x08800000 | bottom * 4, bottom * 4 << 16);
        rdpf_command(&n, 0, 0);
        rdpf_command(&n, 2 << 16, 0);
        rdpf_command(&n, (a < 4 ? 12 : 18) << 16, 0xffff0000);
        if (!rw_draw(p, v ? a : 0xfffd, n))
            break;
        dps[1] = 1;
        for (unsigned i = 0; i < 128; i++) {
            unsigned entries = a == 0 ? 14 : 16;
            unsigned value = i / 4 >= entries ? 0x55555555 : (i & 3) == 2 ? 0xcc : 0xba652de0;
            uint32_t observed = read_span(i);
            if (v)
                word_expect(p, a, 32 + i, observed, lane(i, value));
        }
        dps[1] = 0;
        for (unsigned i = 0; i < 96; i++) {
            unsigned x = i % 16, y = i / 16;
            bool hit = y < bottom && x >= 2 && x + y < (a < 4 ? 12 : 18);
            word_expect(p, v ? a : 0xfffd, 160 + i, rdpf_frame()[16 + i],
                        hit ? 0xba652de0 : 0x102030e0);
        }
    }
    restore_span();
    word_finish(r, p);
}
ACCU_TEST_TABLE(accu_span_port_tests) = {
    {2903, "rdp.span.port", access_test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {2904, "rdp.span.raster", raster, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .emit = word_emit},
    {0}};
