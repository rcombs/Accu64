#include "icache_branch_fallthrough_layout.h"

enum {
    BFT_ID = 2459, BFT_MAGIC = 0x42465431, /* BFT1 */
    BFT_FULL = 1, BFT_OFFSETS = 4, BFT_PRIMES = 2, BFT_SLOTS = 2,
    BFT_NEXT_OFFSET = 36,
};

enum bft_path {
    BFT_BEQ_TAKEN, BFT_BEQ_UNTAKEN, BFT_BNE_TAKEN, BFT_BNE_UNTAKEN,
    BFT_J, BFT_JAL, BFT_JR, BFT_SAME, BFT_NEXT, BFT_PATHS,
};

enum { BFT_ALIAS_HOT, BFT_FOLLOWER_HOT };
enum { BFT_NOP, BFT_INCREMENT };
enum { BFT_BAD_FOLLOWER = 64 };

struct bft_sample {
    uint32_t stamp[6], tags[6], marker, slot, link, later[3], beam[2], edge[2], ri[2];
    uint32_t alias_before, alias_next, successor_next;
};

struct bft_live {
    struct bft_sample sample;
    uint32_t input, saved_tag[2], origin;
    uint64_t saved_regs[8];
};

struct bft_row {
    uint32_t visit, offset, path, slot, prime, phase, cycles, flags;
    struct bft_sample sample;
};

enum { BFT_ROWS = VISITS * BFT_OFFSETS * BFT_PATHS * BFT_SLOTS * BFT_PRIMES * PHASES };

struct bft_packet {
    uint32_t magic, version, stride, complete, flags, elapsed, full;
    uint32_t runner, open, close, source, follower, target, witness;
    struct video video[2];
    uint32_t origin;
    struct bft_row rows[BFT_ROWS];
};

#define BFT_LIVE (*(struct bft_live *)ACCU_SCRATCH(ivp_live))
#define BFT_PACKET (*(struct bft_packet *)ACCU_SCRATCH(probe_packet))

enum {
    ACCU_bft_source_OFFSET = BFT_SOURCE - ACCU_SCRATCH_BASE, ACCU_bft_source_BYTES = 64,
    ACCU_bft_target_OFFSET = BFT_TARGET - ACCU_SCRATCH_BASE, ACCU_bft_target_BYTES = 32,
    ACCU_bft_witness_OFFSET = BFT_WITNESS - ACCU_SCRATCH_BASE, ACCU_bft_witness_BYTES = 32,
};
ACCU_SCRATCH_CHECK(bft_source, ACCU_bft_source_BYTES, 32);
ACCU_SCRATCH_CHECK(bft_target, ACCU_bft_target_BYTES, 32);
ACCU_SCRATCH_CHECK(bft_witness, ACCU_bft_witness_BYTES, 32);
ACCU_SCRATCH_BEFORE(bft_source, bft_target);
ACCU_SCRATCH_BEFORE(bft_target, idl_prime_a);
ACCU_SCRATCH_BEFORE(bft_witness, ivp_code);
_Static_assert(offsetof(struct bft_live, input) == BFT_INPUT &&
               offsetof(struct bft_live, saved_tag) == BFT_SAVED_TAG &&
               offsetof(struct bft_live, origin) == BFT_ORIGIN &&
               offsetof(struct bft_live, saved_regs) == BFT_SAVED_REGS &&
               offsetof(struct bft_sample, tags) == BFT_TAGS &&
               offsetof(struct bft_sample, later) == BFT_LATER &&
               offsetof(struct bft_sample, ri) == BFT_RI &&
               offsetof(struct bft_sample, alias_before) == BFT_ALIAS_BEFORE &&
               offsetof(struct bft_sample, alias_next) == BFT_ALIAS_NEXT &&
               offsetof(struct bft_sample, successor_next) == BLA_SUCCESSOR_NEXT &&
               sizeof(struct bft_live) <= ACCU_cop1_zero_live_BYTES &&
               sizeof(struct bft_row) == 140 && offsetof(struct bft_packet, rows) == 148 &&
               sizeof(struct bft_packet) <= ACCU_probe_packet_BYTES,
               "BFT1 runner and packet layout");
_Static_assert(BFT_FOLLOWER == BFT_SOURCE + 32 && BFT_WITNESS == BFT_FOLLOWER + 0x4000 &&
               (BFT_CODE & INDEX_MASK) + BFT_CODE_BYTES <= (BFT_SOURCE & INDEX_MASK) &&
               BFT_CODE + BFT_CODE_BYTES <= IVP_LIVE,
               "Only the witness and the follower share an instruction cache index");

extern const uint32_t bft_image[], bft_open[], bft_close[], bft_body[], bft_target[], bft_witness[];

static bool bft_untaken(unsigned path)
{
    return path == BFT_BEQ_UNTAKEN || path == BFT_BNE_UNTAKEN;
}

static bool bft_alias_stamps_valid(const struct bft_sample *s)
{
    return s->later[0] - s->alias_before <= 1 && s->alias_next - s->later[1] <= 1;
}

/* VR4300 UM §4.2 executes the delay slot. The first possible
   follower access is that slot at +28. An untaken branch may
   execute more NOPs, while a taken redirect issues after its slot. */
static unsigned bft_follower_clock(unsigned offset, unsigned path)
{
    if (offset == 28 || bft_untaken(path))
        return 5 + (28 - offset) / 4;
    return path == BFT_NEXT ? 6 : 0;
}

static uint32_t bft_branch(unsigned path, unsigned offset)
{
    const uintptr_t pc = BFT_SOURCE + offset;
    switch (path) {
    case BFT_J:
    case BFT_JAL:
        return (path == BFT_J ? 0x08000000 : 0x0c000000) | ((BFT_TARGET >> 2) & 0x03ffffff);
    case BFT_JR:
        return 0x02400008; /* jr s2 */
    default: {
        const uintptr_t target = path == BFT_SAME ? BFT_SOURCE :
                                 path == BFT_NEXT ? BFT_SOURCE + BFT_NEXT_OFFSET : BFT_TARGET;
        const uint32_t displacement = (target - (pc + 4)) >> 2;
        const uint32_t opcode = path == BFT_BNE_TAKEN || path == BFT_BNE_UNTAKEN ? 0x14000000 : 0x10000000;
        const uint32_t rs = path == BFT_SAME || path == BFT_NEXT ? 0 : 17u << 21; /* s1 */
        return opcode | rs | (displacement & 0xffff);
    }
    }
}

/* Look for evidence of a fetch on the fallthrough path. Reaching the taken target
 * proves the branch worked but says little about what the CPU fetched on the way. */
static unsigned bft_inspect(struct bft_row *r, uint32_t origin)
{
    const struct bft_sample *s = &r->sample;
    const uint32_t mask = 0xffffffc0u;
    const uint32_t before = tag(r->prime == BFT_ALIAS_HOT ? BFT_WITNESS : BFT_FOLLOWER);
    const bool enters_follower = bft_follower_clock(r->offset, r->path) != 0;
    const uint32_t after = enters_follower ? tag(BFT_FOLLOWER) : before;
    const unsigned marker = r->path == BFT_SAME ? BFT_SAME_MARK :
                            r->path == BFT_NEXT || bft_untaken(r->path) ? BFT_NEXT_MARK : BFT_FAR_MARK;

    unsigned flags = 0;
    if ((s->tags[0] & mask) != tag(BFT_SOURCE) || (s->tags[1] & mask) != tag(BFT_TARGET) ||
        (s->tags[2] & mask) != before || (s->tags[5] & mask) != tag(BFT_WITNESS))
        flags |= BAD_TAG;
    if ((s->tags[3] & mask) != after || (s->tags[4] & mask) != after)
        flags |= BFT_BAD_FOLLOWER;
    if (s->marker != marker || s->slot != (r->slot == BFT_INCREMENT) || s->later[2] != BFT_ALIAS_MARK ||
        s->link != (r->path == BFT_JAL ? BFT_SOURCE + r->offset + 8 : BFT_LINK_SEED))
        flags |= BAD_RESULT;

    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    if (!accu_count_phase_cycles(s->stamp, &r->cycles) || !bft_alias_stamps_valid(s) ||
        2 * ((s->stamp[2] - origin) % 3) + half != r->phase)
        flags |= BAD_PHASE;
    if (s->beam[0] < IVP_FIRST_LINE || s->beam[0] > IVP_LAST_LINE || s->beam[0] != s->beam[1] ||
        s->edge[1] - s->edge[0] > 128 ||
        s->stamp[2] - s->edge[1] < IVP_AGE || s->stamp[2] - s->edge[0] > IVP_AGE + 192)
        flags |= BAD_BEAM;
    if (!(s->ri[0] & RI_ENABLE) || ((s->ri[0] ^ s->ri[1]) & ~RI_BANK))
        flags |= BAD_DEVICE;
    return flags;
}

static bool bft_run_body(struct bft_packet *p, unsigned visit, unsigned offset, unsigned path, unsigned slot)
{
    uint32_t image[ACCU_bft_source_BYTES / sizeof(uint32_t)];
    memcpy(image, bft_body, sizeof image);
    image[offset / 4] = bft_branch(path, offset);
    image[offset / 4 + 1] = slot == BFT_INCREMENT ? 0x26730001 : 0; /* addiu s3,s3,1 or nop */
    accu_install_code((void *)BFT_SOURCE, image, sizeof image);

    const unsigned count = p->full ? PHASES : 2;
    const unsigned follower_clock = bft_follower_clock(offset, path);
    for (unsigned i = 0; i < count * BFT_PRIMES; ++i) {
        const unsigned cell = visit ? count * BFT_PRIMES - 1 - i : i;
        struct bft_row *r = &p->rows[p->complete];
        const unsigned prime = cell % BFT_PRIMES;
        unsigned phase = cell / BFT_PRIMES;
        if (!p->full) {
            /* Select one fast and one slow fill without adding visits. */
            phase = follower_clock ? (3 - follower_clock % 3) % 3 + phase : phase * 3;
        }
        *r = (struct bft_row){.visit = visit, .offset = offset, .path = path, .slot = slot,
                             .prime = prime, .phase = phase};
        BFT_LIVE.input = path == BFT_BEQ_UNTAKEN || path == BFT_BNE_TAKEN;
        const uintptr_t resident = prime == BFT_ALIAS_HOT ? BFT_WITNESS : BFT_FOLLOWER;
        typedef unsigned (*runner)(uintptr_t, uintptr_t, struct bft_live *, unsigned);
        if (((runner)BFT_CODE)(BFT_SOURCE + offset, resident, &BFT_LIVE, phase)) {
            p->flags |= BAD_BEAM;
            return false;
        }
        r->sample = BFT_LIVE.sample;
        r->flags = bft_inspect(r, p->origin);
        p->flags |= r->flags;
        ++p->complete;
    }

    if (!image_intact(BFT_SOURCE, image, sizeof image))
        p->flags |= BAD_CODE;
    return true;
}

static void bft_score_alias(struct accu_result *result, const struct bft_sample *sample,
                            unsigned closing_phase, bool cold)
{
    /* The warmed tag reads separate the branch close and alias opening
       by 32 CPU clocks. The alias request is three clocks into the
       five-clock resident call. The neighboring Count reads resolve
       both halves without placing instructions in the call itself. */
    enum { ALIAS_OPEN_CLOCKS = 32, ALIAS_REQUEST_CLOCK = 3, ALIAS_WARM_CLOCKS = 5 };
    const unsigned alias_half = 1 - (sample->later[0] - sample->alias_before);
    const unsigned end_half = sample->alias_next - sample->later[1];
    const unsigned setup = 2 * (sample->later[0] - sample->stamp[3]) + alias_half - (closing_phase & 1);
    const unsigned elapsed = 2 * (sample->later[1] - sample->later[0]) + end_half - alias_half;
    const unsigned request_phase = (closing_phase + setup + ALIAS_REQUEST_CLOCK) % 3;
    const unsigned expected = ALIAS_WARM_CLOCKS + (cold ? 50 + (request_phase != 0) : 0);
    accu_timing_check(result, setup, ALIAS_OPEN_CLOCKS, ALIAS_OPEN_CLOCKS);
    accu_timing_check(result, elapsed, expected, expected);
}

static void bft_score(struct accu_result *result, const struct bft_packet *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct bft_row *r = &p->rows[i];
        const unsigned follower_clock = bft_follower_clock(r->offset, r->path);
        const bool cold_witness = follower_clock || r->prime == BFT_FOLLOWER_HOT;
        const unsigned warm = 8 + (bft_untaken(r->path) ? (28 - r->offset) / 4 : 0);
        unsigned expected = warm;
        if (follower_clock && r->prime == BFT_ALIAS_HOT)
            expected += 50 + ((r->phase + follower_clock) % 3 != 0);

        accu_timing_check(result, r->cycles, expected, expected);
        bft_score_alias(result, &r->sample, r->phase + r->cycles, cold_witness);
    }
}

static void bft_capture(struct accu_result *result)
{
    (void)result;
    struct bft_packet *p = &BFT_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(BFT_ID, p, offsetof(struct bft_packet, rows) + p->complete * sizeof(struct bft_row));
}

static void bft_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    struct bft_packet *p = &BFT_PACKET;
    memset(p, 0, offsetof(struct bft_packet, rows));
    p->magic = BFT_MAGIC;
    p->version = 3;
    p->stride = sizeof(struct bft_row);
    p->elapsed = start;
    p->full = accu_test_argument() == BFT_FULL;
    p->runner = BFT_CODE;
    p->open = BFT_CODE + ((uintptr_t)bft_open - (uintptr_t)bft_image);
    p->close = BFT_CODE + ((uintptr_t)bft_close - (uintptr_t)bft_image);
    p->source = BFT_SOURCE;
    p->follower = BFT_FOLLOWER;
    p->target = BFT_TARGET;
    p->witness = BFT_WITNESS;

    accu_after_cleanup(bft_capture);
    if (!accu_guard_rcp_origin(&p->origin)) {
        p->flags = BAD_PHASE;
        accu_exact(result, p->flags, 0);
        return;
    }
    BFT_LIVE.origin = p->origin;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    const uint32_t origin = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    if (!prepare_video(origin, WINDOW_V)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    snapshot(&p->video[0]);
    if (!video_ok(&p->video[0], origin)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    accu_install_code((void *)BFT_CODE, bft_image, BFT_CODE_BYTES);
    accu_install_code((void *)BFT_TARGET, bft_target, ACCU_bft_target_BYTES);
    accu_install_code((void *)BFT_WITNESS, bft_witness, ACCU_bft_witness_BYTES);

    enum { BODIES = BFT_OFFSETS * BFT_PATHS * BFT_SLOTS };
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < BODIES; ++i) {
            const unsigned body = visit ? BODIES - 1 - i : i;
            const unsigned slot = body % BFT_SLOTS;
            const unsigned path = body / BFT_SLOTS % BFT_PATHS;
            const unsigned offset = 16 + 4 * (body / (BFT_PATHS * BFT_SLOTS));
            if (!p->full && slot == BFT_INCREMENT && (offset == 16 || offset == 28))
                continue;
            if (!bft_run_body(p, visit, offset, path, slot))
                goto finish;
        }
    }
    snapshot(&p->video[1]);

    if (!video_ok(&p->video[1], origin))
        p->flags |= BAD_DEVICE;
    if (!image_intact(BFT_CODE, bft_image, BFT_CODE_BYTES) ||
        !image_intact(BFT_TARGET, bft_target, ACCU_bft_target_BYTES) ||
        !image_intact(BFT_WITNESS, bft_witness, ACCU_bft_witness_BYTES))
        p->flags |= BAD_CODE;
finish:
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        bft_score(result, p);
}

static const struct accu_parameter_range bft_ranges[] = {
    {BFT_FULL, BFT_FULL, 1, "Sweep both delay slots at all offsets and six issue phases"},
};
static const struct accu_parameters bft_parameters = {
    .ranges = bft_ranges, .range_count = sizeof bft_ranges / sizeof *bft_ranges,
};
const struct accu_test_meta accu_meta_2459 = {.parameters = &bft_parameters};
