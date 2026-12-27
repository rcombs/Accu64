#include "sp_read_residue_layout.h"
#include "cpu/count_phase.h"
#include "scratch_code.h"

/* SPR2 compares the same SP read and closing PC with three load-use
 * placements and two ways of deriving the second address. */
enum {
    SPRR_MAGIC = 0x53505232,
};
enum {
    SPRR_DMEM, SPRR_IMEM, SPRR_STATUS, SPRR_BUSY, SPRR_FULL, SPRR_TARGETS,
};
enum {
    SPRR_IMMEDIATE, SPRR_DELAYED, SPRR_INDEPENDENT, SPRR_PAIR_CHAINED, SPRR_PAIR_INDEPENDENT, SPRR_SHAPES,
    SPRR_VISITS = 2, SPRR_CELLS = PHASES * SPRR_TARGETS * SPRR_SHAPES * 2,
    SPRR_BAD_REFRESH = 32, SPRR_BANK = 0x10000, SPRR_ENABLE = 0x20000,
};

enum {
    SPRR_LW, SPRR_SHAM_FIRST, SPRR_USE_FIRST, SPRR_USE_FIXED, SPRR_AND_FIRST, SPRR_AND_FIXED,
    SPRR_ADDRESS_OP, SPRR_LW_SECOND, SPRR_SHAM_SECOND, SPRR_USE_SECOND,
};

static const uint32_t sprr_addresses[SPRR_TARGETS] = {
    [SPRR_DMEM] = 0xa4000000 + TABLE, [SPRR_IMEM] = 0xa4001000 + TABLE,
    [SPRR_STATUS] = 0xa4040010, [SPRR_BUSY] = 0xa4040018, [SPRR_FULL] = 0xa4040014,
};

struct sprr_sample {
    uint32_t stamp[6], edge[2], ri[2], first, second, consumed, done;
};
struct sprr_plan {
    uint32_t address, origin, phase, first, second;
    struct sprr_sample *out;
};
struct sprr_row {
    uint32_t visit, phase, target, shape, sham, flags;
    struct sprr_sample sample;
};
struct sprr_packet {
    uint32_t magic, version, profile, expected, complete, flags, origin, prime_end, code, lw, close;
    struct device_state before, after;
    struct sprr_row rows[SPRR_VISITS * SPRR_CELLS];
};

extern const uint32_t sprr_image[SPRR_IMAGE_BYTES / sizeof(uint32_t)], sprr_body[], sprr_close[], sprr_ops[];

#define SPRR_CODE ACCU_SCRATCH(ifetch_edge_code)
#define SPRR_PACKET (*(struct sprr_packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(ifetch_edge_code, SPRR_IMAGE_BYTES, 32);
_Static_assert(offsetof(struct sprr_plan, first) == SPRR_EXPECT_FIRST &&
               offsetof(struct sprr_plan, out) == SPRR_SAMPLE &&
               offsetof(struct sprr_sample, edge) == SPRR_EDGE &&
               offsetof(struct sprr_sample, second) == SPRR_SECOND &&
               offsetof(struct sprr_sample, done) == SPRR_DONE, "SPR2 plan and sample");
_Static_assert(offsetof(struct sprr_packet, rows) == 172 && sizeof(struct sprr_row) == 80 &&
               sizeof SPRR_PACKET <= ACCU_probe_packet_BYTES, "SPR2 raw packet");

static unsigned sprr_offset(const uint32_t *label)
{
    return (uintptr_t)label - (uintptr_t)sprr_image;
}

static void sprr_install(unsigned shape, bool sham)
{
    uint32_t code[SPRR_IMAGE_BYTES / sizeof(uint32_t)];
    memcpy(code, sprr_image, sizeof code);
    uint32_t *const body = code + sprr_offset(sprr_body) / sizeof *code;
    body[1] = sprr_ops[sham ? SPRR_SHAM_FIRST : SPRR_LW];
    switch (shape) {
    case SPRR_IMMEDIATE:
        body[2] = sprr_ops[SPRR_USE_FIRST];
        break;
    case SPRR_DELAYED:
        body[3] = sprr_ops[SPRR_USE_FIRST];
        break;
    case SPRR_INDEPENDENT:
        body[2] = sprr_ops[SPRR_USE_FIXED];
        break;
    default:
        /* Keep the same first LW and NOP spacing. An idle register
           has bit 2 clear. Even a wrong value can only select the
           previous, readable SP register or the preceding DMEM word. */
        body[3] = sprr_ops[shape == SPRR_PAIR_CHAINED ? SPRR_AND_FIRST : SPRR_AND_FIXED];
        body[4] = sprr_ops[SPRR_ADDRESS_OP];
        body[5] = sprr_ops[sham ? SPRR_SHAM_SECOND : SPRR_LW_SECOND];
        body[7] = sprr_ops[SPRR_USE_SECOND];
        break;
    }
    accu_install_code(SPRR_CODE, code, sizeof code);
}

static void sprr_measure(struct sprr_row *r, uint32_t origin, uint32_t status)
{
    const bool pair = r->shape >= SPRR_PAIR_CHAINED;
    const bool memory = r->target < SPRR_STATUS;
    const uint32_t first = memory ? 4 : r->target == SPRR_STATUS ? status : 0;
    const uint32_t second = !pair ? 0 : memory ? GUARD : first;
    const struct sprr_plan plan = {
        sprr_addresses[r->target], origin, r->phase, first, second, &r->sample,
    };
    sprr_install(r->shape, r->sham);
    ((void (*)(const struct sprr_plan *, void *))SPRR_CODE)(&plan, SPRR_CODE);

    const struct sprr_sample *const s = &r->sample;
    uint32_t clocks;
    if (!s->done || !accu_count_phase_cycles(s->stamp, &clocks) ||
        2 * ((s->stamp[2] - origin) % 3) + s->stamp[1] - s->stamp[0] - 1 != r->phase) {
        r->flags |= BAD_PHASE;
        return;
    }
    if (s->edge[1] - s->edge[0] > 96 || s->stamp[2] - s->edge[1] < SPRR_BANK_AGE ||
        s->stamp[2] - s->edge[0] > SPRR_BANK_AGE + 128 ||
        (s->ri[0] & (SPRR_BANK | SPRR_ENABLE)) != (SPRR_BANK | SPRR_ENABLE) ||
        s->ri[0] != s->ri[1])
        r->flags |= SPRR_BAD_REFRESH;
    if (s->first != first || s->second != second || s->consumed != ((pair ? second : first) ^ SPRR_XOR))
        r->flags |= BAD_DATA;
}

static unsigned sprr_expected_clocks(const struct sprr_row *r)
{
    /* The equal-slot sham covers nine issue clocks. The original console
       adds 27 clocks for an SP memory read and 21 for an SP register
       read. DPC-relative residue 2 costs one additional clock in both
       cases. The VR4300 load-use interlock adds one clock when adjacent. */
    const unsigned slots = 9;
    if (r->sham)
        return slots;
    const unsigned phase = r->phase % 3;
    const unsigned base = r->target < SPRR_STATUS ? 27 : 21;
    const unsigned first = base + (phase == 2);
    if (r->shape < SPRR_PAIR_CHAINED)
        return slots + first + (r->shape == SPRR_IMMEDIATE);

    /* Four fixed issue slots separate the two LWs. The first bus delay
       advances that spacing, including the extra clock when it was slow. */
    const unsigned second_phase = (phase + 4 + first) % 3;
    return slots + first + base + (second_phase == 2);
}

void accu_sp_read_residue(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct sprr_packet *const p = &SPRR_PACKET;
    memset(p, 0, offsetof(struct sprr_packet, rows));
    p->magic = SPRR_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = SPRR_VISITS * SPRR_CELLS;
    p->code = (uintptr_t)SPRR_CODE;
    p->lw = p->code + sprr_offset(sprr_body) + 4;
    p->close = p->code + sprr_offset(sprr_close);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !prime(&p->prime_end) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
    } else {
        seed();
        p->before = snapshot();
        if (!quiet(p->before, p->prime_end) || !(p->before.refresh & SPRR_ENABLE)) {
            p->flags = BAD_DEVICE;
        } else {
            for (unsigned visit = 0; visit < SPRR_VISITS; ++visit)
                for (unsigned i = 0; i < SPRR_CELLS; ++i) {
                    const unsigned slot = ((visit != 0) != (profile == SPRR_REVERSE)) ? SPRR_CELLS - 1 - i : i;
                    struct sprr_row *const r = &p->rows[p->complete++];
                    *r = (struct sprr_row){.visit = visit, .phase = slot / (2 * SPRR_SHAPES * SPRR_TARGETS),
                        .target = slot / (2 * SPRR_SHAPES) % SPRR_TARGETS,
                        .shape = slot / 2 % SPRR_SHAPES, .sham = slot % 2};
                    sprr_measure(r, p->origin, p->before.sp);
                    p->flags |= r->flags;
                }
            p->after = snapshot();
            if (!quiet(p->after, p->prime_end) || p->before.pc != p->after.pc ||
                ((p->before.refresh ^ p->after.refresh) & ~SPRR_BANK))
                p->flags |= BAD_DEVICE;
            if (!intact())
                p->flags |= BAD_DATA;
        }
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        struct sprr_row *const r = &p->rows[i];
        uint32_t clocks;
        if (!r->flags && accu_count_phase_cycles(r->sample.stamp, &clocks) &&
            clocks != sprr_expected_clocks(r)) {
            r->flags |= BAD_TIMING;
            p->flags |= BAD_TIMING;
        }
    }
    const size_t bytes = offsetof(struct sprr_packet, rows) + p->complete * sizeof(struct sprr_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_SP_CPU_ISSUER, p, bytes);
    accu_exact(result, p->flags, 0);
}
