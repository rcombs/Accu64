#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/rdp_tmem_upload_order/tmem_upload.h"
/* This diagnostic reuses the original submit and COPY geometry. The seed and
 * upload under test retire in separate submissions before the timed COPY. */
#include <string.h>

enum {
    COLD_DOUBLE, SENTINEL_ONLY, OVERWRITE_TILE, OVERWRITE_BLOCK,
    SEEDED_DOUBLE, PADDED_DOUBLE, SYNCED_DOUBLE, PROBES
};
enum { SEEDED = 1, UPLOADED = 2, DRAWN = 4 };
enum { PRIMING_MAGIC = 0x54504d31, STAMP_COUNT = 3 };

static _Alignas(64) uint16_t sentinel[PIXELS * PIXELS];

struct observation {
    uint32_t bytes, flags;
    struct interval fetched, interrupt;
};

struct probe {
    uint32_t stage, guard_errors, source_before[STAMP_COUNT], source_after[STAMP_COUNT];
    struct observation sentinel, upload, draw;
    uint16_t texels[PIXELS * PIXELS];
};

struct rdp_tmem_upload_order_report {
    uint32_t magic, version, ready, failed, completed, physical[STAMP_COUNT];
    struct probe probes[PROBES];
};
#define report (*(struct rdp_tmem_upload_order_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

_Static_assert(sizeof(struct probe) == 616, "Priming arm layout");
_Static_assert(sizeof report == 4344, "Priming USB packet layout");

static uint16_t sentinel_texel(unsigned index)
{
    /* Give every texel a distinct opaque value. This detects both unchanged
     * words and a source/stride permutation that would preserve a flat fill. */
    return 0x2001 | (index << 1);
}

static void load_tile(const void *buffer)
{
    emit(0xfd100000 | (PIXELS - 1), PhysicalAddr(buffer));
    emit(0xf5100800, 7u << 24);  /* Load tile 7, four qwords per row, TMEM zero. */
    emit(0xe6000000, 0);
    emit(0xf4000000, (7u << 24) | xy(15, 15));
}

static void single_upload(bool block, const uint16_t *buffer)
{
    words = 0;
    emit(0xe7000000, 0);
    emit(0xef000000, 0);
    if (block) {
        texture_source(0, 0);
        load_block(true);
    } else {
        load_tile(buffer);
    }
    emit(0xe9000000, 0);
}

static void guarded_double(bool synchronize)
{
    prime();
    /* Insert a slot after the first LoadBlock, before changing tile 7 or the
     * texture source. The NOP and PipeSync lists differ in this word only. */
    const unsigned middle = 12;
    memmove(commands + middle + 2, commands + middle, (words - middle) * sizeof *commands);
    commands[middle] = synchronize ? 0xe7000000 : 0;
    commands[middle + 1] = 0;
    words += 2;
}

static bool measure_submission(struct observation *sample, bool timed)
{
    struct trial r = {0};
    const bool done = submit(&r, timed);
    *sample = (struct observation){r.length, r.flags, r.fetched, r.interrupt};
    return done;
}

/* Verify the source patterns independently of the upload order. A changed source
 * could otherwise look like a different upload winning the overlap. */
static void inspect_sources(uint32_t *mismatches)
{
    const volatile uint16_t *const seed = UncachedAddr(source[0]);
    const volatile uint16_t *const adjacent = UncachedAddr(source[1]);
    const volatile uint16_t *const tagged = UncachedAddr(sentinel);
    for (unsigned i = 0; i < PIXELS * PIXELS; ++i) {
        mismatches[0] += seed[i] != before;
        mismatches[1] += adjacent[i] != after;
        mismatches[2] += tagged[i] != sentinel_texel(i);
    }
}

static unsigned probe(unsigned arm, struct probe *r)
{
    inspect_sources(r->source_before);
    if (arm != COLD_DOUBLE) {
        single_upload(false, sentinel);
        if (!measure_submission(&r->sentinel, false))
            return BAD_PRIME;
        r->stage |= SEEDED;
    }

    switch (arm) {
    case COLD_DOUBLE:
    case SEEDED_DOUBLE:
        prime();
        break;
    case PADDED_DOUBLE:
    case SYNCED_DOUBLE:
        guarded_double(arm == SYNCED_DOUBLE);
        break;
    case OVERWRITE_TILE:
        single_upload(false, source[0]);
        break;
    case OVERWRITE_BLOCK:
        single_upload(true, source[0]);
        break;
    default:
        break;
    }

    if (arm != SENTINEL_ONLY) {
        if (!measure_submission(&r->upload, false))
            return BAD_PRIME;
        r->stage |= UPLOADED;
    }

    volatile uint16_t *const pixels = UncachedAddr(frame);
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
        pixels[i] = guard;
    timed_list(0);  /* Exact original COPY list; its LoadBlocks are NOPs. */
    if (!measure_submission(&r->draw, true))
        return BAD_SERVICE;
    r->stage |= DRAWN;
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i) {
        const unsigned x = i % WIDTH - 4, y = i / WIDTH - 2;
        const uint16_t actual = pixels[i];
        if (x < PIXELS && y < PIXELS)
            r->texels[y * PIXELS + x] = actual;
        else
            r->guard_errors += actual != guard;
    }
    inspect_sources(r->source_after);

    for (unsigned i = 0; i < STAMP_COUNT; ++i)
        if (r->source_before[i] || r->source_after[i])
            return BAD_PIXELS;
    if (r->guard_errors)
        return BAD_PIXELS;
    if (arm == COLD_DOUBLE)
        return 0; /* Unseeded TMEM is an observation. */
    unsigned prefix = arm == SENTINEL_ONLY ? 0 : PIXELS * PIXELS;
    if (arm == SEEDED_DOUBLE || arm == PADDED_DOUBLE) {
        prefix = 0;
        while (prefix < PIXELS * PIXELS && r->texels[prefix] == before)
            ++prefix;
        if (!prefix || prefix == PIXELS * PIXELS)
            return BAD_PIXELS;
    }
    for (unsigned i = 0; i < PIXELS * PIXELS; ++i)
        if (r->texels[i] != (i < prefix ? before : sentinel_texel(i)))
            return BAD_PIXELS;
    return 0;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = PRIMING_MAGIC;
    report.version = 1;
    report.physical[0] = PhysicalAddr(source[0]);
    report.physical[1] = PhysicalAddr(source[1]);
    report.physical[2] = PhysicalAddr(sentinel);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (get_tv_type() != TV_NTSC || (*sp & 0xd) != 1 || (*mi & (MI_SP | MI_DP)) ||
        (dpc[STATUS] & 0x742) || (*pi & 3) || (*si & 3) || ai[1] || (ai[3] & 0x80000000u)) {
        report.failed = BAD_ENTRY;
    } else {
        const uint32_t hstart = vi[9];
        vi[9] = 0;
        ai[2] = 0;
        dpc[STATUS] = 0x15;

        for (unsigned i = 0; i < PIXELS * PIXELS; ++i) {
            source[0][i] = before;
            source[1][i] = after;
            sentinel[i] = sentinel_texel(i);
        }
        data_cache_hit_writeback(source, sizeof source);
        data_cache_hit_writeback(sentinel, sizeof sentinel);
        sync_bus();
        for (unsigned arm = 0; arm < PROBES && !report.failed; ++arm) {
            report.failed = probe(arm, &report.probes[arm]);
            if (!report.failed)
                report.completed++;
        }
        vi[9] = hstart;
        sync_bus();
    }

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(ACCU_RDP_TMEM_UPLOAD_ORDER, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_rdp_tmem_upload_order_tests) = {
    {ACCU_RDP_TMEM_UPLOAD_ORDER, "rdp.tmem-upload-order", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
