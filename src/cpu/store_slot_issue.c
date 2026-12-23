#include "store_slot_issue_layout.h"
#include "count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { SSI_ID = 2849, SSI_MAGIC = 0x53534931 };
enum { INLINE, UNTAKEN, SAME_TARGET, REDIRECT, ROUTES };
enum { DRY, SW, SD, PRODUCERS };
enum { NOP, LW, STORE_WORD, ALU, PRID, JR, LD, STORE_DOUBLE, FOLLOWERS };
enum { PHASES = 6, GAPS = 2, ROWS = ROUTES * PRODUCERS * FOLLOWERS * GAPS * PHASES };
enum { BAD_PHASE = 1, BAD_ROUTE = 2, BAD_VALUE = 4, BAD_TAG = 8 };

static const uint64_t first_seed = UINT64_C(0xb95d6a317ec40f28);
static const uint64_t second_seed = UINT64_C(0x95e72c813659e4ab);

struct ssi_sample {
    uint32_t time[6];
    uint64_t output, first;
    uint32_t i_tag[2];
    uint64_t second;
    uint32_t d_tag[2], gap_marker, jr_marker, path_marker;
};
struct ssi_row {
    struct ssi_sample sample;
    uint32_t route, producer, follower, gap, phase, clocks, flags, reserved;
};
struct ssi_packet {
    uint32_t magic, version, id, count, flags, origin, prid, code, opening, store, fallthrough, redirect;
    struct ssi_row row[ROWS];
};

extern const uint32_t ssi_image[], ssi_open[], ssi_branch[], ssi_store[];
extern const uint32_t ssi_fallthrough[], ssi_redirect[], ssi_jr_address[];
typedef void ssi_worker(struct ssi_sample *, uint32_t, void *, unsigned);
ACCU_SCRATCH_CHECK(semantic_code, SSI_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(semantic_code, semantic_data);
ACCU_SCRATCH_BEFORE(semantic_data, probe_packet);
_Static_assert(ACCU_semantic_code_OFFSET + SSI_DATA_DELTA >= ACCU_semantic_data_OFFSET &&
               ACCU_semantic_code_OFFSET + SSI_DATA_DELTA + 32 <=
                   ACCU_semantic_data_OFFSET + ACCU_semantic_data_BYTES &&
               SSI_DATA_DELTA % 16 == 0, "SSI1 operand lines");
_Static_assert(offsetof(struct ssi_sample, output) == 24 && offsetof(struct ssi_sample, i_tag) == 40 &&
               offsetof(struct ssi_sample, second) == 48 && offsetof(struct ssi_sample, path_marker) == 72 &&
               offsetof(struct ssi_packet, row) == 48 && sizeof(struct ssi_row) == 112 &&
               sizeof(struct ssi_packet) <= ACCU_probe_packet_BYTES, "SSI1 sampler and packet layout");

static uint32_t byte_offset(const uint32_t *label)
{
    return 4 * (label - ssi_image);
}

static void install(void *entry, unsigned route, unsigned producer, unsigned follower, unsigned gap)
{
    static const uint32_t branch[] = {0, 0x14000000, 0x10000001, 0x10000000};
    static const uint32_t store[] = {0, 0xac660000, 0xfc660000}; /* SW/SD a2,0(v1). */
    static const uint32_t next[] = {
        0, 0x8c620010, 0xac6d0010, 0x34020000 | SSI_ALU_RESULT,
        0x40027800, 0x03000008, 0xdc620010, 0xfc6d0010,
    }; /* LW/SW/LD/SD at 16(v1), ORI, MFC0 v0,PRId, or JR t8. */

    uint32_t image[SSI_CODE_BYTES / 4];
    memcpy(image, ssi_image, sizeof image);
    image[ssi_branch - ssi_image] = branch[route];
    if (route == UNTAKEN || route == REDIRECT)
        image[ssi_branch - ssi_image] |= (uint16_t)(ssi_redirect - ssi_branch - 1);
    image[ssi_store - ssi_image] = store[producer];

    const uint32_t *const tail = route == REDIRECT ? ssi_redirect : ssi_fallthrough;
    uint32_t *const slots = image + (tail - ssi_image);
    if (gap)
        slots[0] = 0x34050000u | SSI_GAP_MARKER; /* ORI a1,zero,marker. */
    slots[gap] = next[follower];
    if (follower == JR)
        slots[gap + 1] = 0x34070000u | SSI_JR_MARKER; /* ORI a3,zero,marker. */
    image[ssi_jr_address - ssi_image] = 0x24d80000u | (byte_offset(tail) + 16);
    accu_install_code(entry, image, sizeof image);
}

static uint64_t stored(uint64_t seed, uint64_t value, bool word, bool wide)
{
    if (word)
        return (value << 32) | (uint32_t)seed;
    return wide ? value : seed;
}

static bool tag_is(uint32_t raw, uintptr_t address, unsigned state)
{
    return (raw & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | state);
}

static void check(const struct ssi_packet *p, struct ssi_row *r)
{
    const struct ssi_sample *s = &r->sample;
    const unsigned half = s->time[1] - s->time[0] - 1;
    if (!accu_count_phase_cycles(s->time, &r->clocks) ||
        2 * ((s->time[2] - p->origin) % 3) + half != r->phase)
        r->flags |= BAD_PHASE;
    if (s->gap_marker != (r->gap ? SSI_GAP_MARKER : 0) ||
        s->jr_marker != (r->follower == JR ? SSI_JR_MARKER : 0) ||
        s->path_marker != (r->route == REDIRECT ? SSI_REDIRECT_MARKER : SSI_FALLTHROUGH_MARKER))
        r->flags |= BAD_ROUTE;

    uint64_t output = SSI_INITIAL_RESULT;
    switch (r->follower) {
        case LW: output = (int64_t)(int32_t)(second_seed >> 32); break;
        case LD: output = second_seed; break;
        case ALU: output = SSI_ALU_RESULT; break;
        case PRID: output = (int64_t)(int32_t)p->prid; break;
    }
    const uint64_t first = stored(first_seed, SSI_FIRST_VALUE, r->producer == SW, r->producer == SD);
    const uint64_t second = stored(second_seed, SSI_SECOND_VALUE,
                                   r->follower == STORE_WORD, r->follower == STORE_DOUBLE);
    if (s->output != output || s->first != first || s->second != second)
        r->flags |= BAD_VALUE;
    const uintptr_t data = p->code + SSI_DATA_DELTA;
    /* Index Load Tag reports the same valid D-cache state for clean and
       dirty lines (VR4300 §5.4.8). The payload is the store witness. */
    if (!tag_is(s->i_tag[0], p->fallthrough, 0x80) || !tag_is(s->i_tag[1], p->redirect, 0x80) ||
        !tag_is(s->d_tag[0], data, 0xc0) || !tag_is(s->d_tag[1], data + 16, 0xc0))
        r->flags |= BAD_TAG;
}

static void score(struct accu_result *result, const struct ssi_packet *p)
{
    const unsigned producer_stride = FOLLOWERS * GAPS * PHASES;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct ssi_row *r = &p->row[i];
        const bool cache_access = r->follower == LW || r->follower == LD ||
                                  r->follower == STORE_WORD || r->follower == STORE_DOUBLE;
        /* The store writes in WB. An adjacent cache access needs DC
           in that cycle and should interlock once (VR4300 §4.6.7).
           JR skips two words without a gap or one word with a gap. */
        const int baseline = r->follower == JR ? 11 + r->gap : 13;
        const int extra = r->producer != DRY && !r->gap && cache_access;
        accu_timing_check(result, r->clocks, baseline + extra, baseline + extra);
        const struct ssi_row *dry = r - r->producer * producer_stride;
        accu_timing_check(result, (int)r->clocks - (int)dry->clocks, extra, extra);
    }
}

/* A single store/follower visit eliminates loop overhead. When a taken
   branch redirects, its warmed follower block has the same alignment and
   schedule as the fallthrough. Both use the same physical D-cache lines. */
static void store_slot_issue(struct accu_result *result)
{
    struct ssi_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const entry = ACCU_SCRATCH(semantic_code);
    uint64_t *const data = (void *)((uint8_t *)entry + SSI_DATA_DELTA);
    uint32_t origin, prid, tag_lo, tag_hi;
    if (!accu_guard_rcp_origin(&origin)) {
        accu_exact(result, BAD_PHASE, 0);
        return;
    }
    __asm__ volatile("mfc0 %0,$15; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(prid), "=r"(tag_lo), "=r"(tag_hi));
    *p = (struct ssi_packet){
        .magic = SSI_MAGIC, .version = 1, .id = SSI_ID, .origin = origin, .prid = prid,
        .code = (uintptr_t)entry, .opening = (uintptr_t)entry + byte_offset(ssi_open),
        .store = (uintptr_t)entry + byte_offset(ssi_store),
        .fallthrough = (uintptr_t)entry + byte_offset(ssi_fallthrough),
        .redirect = (uintptr_t)entry + byte_offset(ssi_redirect),
    };

    const uint32_t status = C0_STATUS();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status & ~1u) : "memory");
    for (unsigned route = 0; route < ROUTES; ++route)
        for (unsigned producer = 0; producer < PRODUCERS; ++producer)
            for (unsigned follower = 0; follower < FOLLOWERS; ++follower)
                for (unsigned gap = 0; gap < GAPS; ++gap) {
                    install(entry, route, producer, follower, gap);
                    for (unsigned phase = 0; phase < PHASES; ++phase) {
                        struct ssi_row *r = &p->row[p->count++];
                        *r = (struct ssi_row){.route = route, .producer = producer, .follower = follower,
                                             .gap = gap, .phase = phase};
                        /* Recreate both clean lines. The sampler reloads them
                           only after its code and tag work are finished. */
                        data[0] = first_seed;
                        data[2] = second_seed;
                        data_cache_hit_writeback_invalidate(data, 32);
                        ((ssi_worker *)entry)(&r->sample, origin, entry, phase);
                    }
                }
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; mtc0 %2,$12; nop; nop; nop"
                     :: "r"(tag_lo), "r"(tag_hi), "r"(status) : "memory");

    for (unsigned i = 0; i < p->count; ++i) {
        check(p, &p->row[i]);
        p->flags |= p->row[i].flags;
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(result, p);
    accu_probe_capture(SSI_ID, p, offsetof(struct ssi_packet, row) + p->count * sizeof(struct ssi_row));
}

ACCU_TEST_TABLE(accu_store_slot_issue_tests) = {
    {SSI_ID, "cpu.cache.store-delay-slot-follower", store_slot_issue,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY},
    {0},
};
