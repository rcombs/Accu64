/* BLA1 extends BFT1's fixed caller and prepared follower index. */
enum {
    BLA_ID = 2684, BLA_MAGIC = 0x424c4131, /* BLA1 */
    BLA_FAMILIES = 4, BLA_PATHS = 2 * BLA_FAMILIES,
    BLA_DIRECT = BLA_PATHS, BLA_NEXT_OFFSET = 36,
};
enum { BLA_NOP, BLA_INCREMENT, BLA_COUNT, BLA_MODES };
enum {
    BLA_BRANCH_CASES = BFT_OFFSETS * BLA_PATHS * BLA_MODES,
    BLA_CASES = BLA_BRANCH_CASES + 2,
    BLA_ROWS = BLA_CASES * BFT_PRIMES * PHASES,
    BLA_COMPACT_ROWS = (2 * BLA_PATHS + 2 * BLA_PATHS * BLA_MODES + 2) * BFT_PRIMES * 3,
};

struct bla_live {
    struct bft_live bft;
    uint32_t entry;
};
struct bla_row {
    uint32_t offset, path, mode, prime, phase, cycles, flags;
    struct bft_sample sample;
};
struct bla_packet {
    uint32_t magic, version, stride, count, expected, flags, elapsed, profile;
    uint32_t runner, open, close, source, follower, target, witness, origin;
    struct video video[2];
    struct bla_row rows[BLA_ROWS];
};
#define BLA_LIVE (*(struct bla_live *)ACCU_SCRATCH(ivp_live))
#define BLA_PACKET (*(struct bla_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct bla_live, entry) == BLA_ENTRY &&
               sizeof BLA_LIVE <= ACCU_cop1_zero_live_BYTES &&
               sizeof(struct bla_row) == 124 && offsetof(struct bla_packet, rows) == 152 &&
               sizeof BLA_PACKET <= ACCU_probe_packet_BYTES, "BLA1 live and packet layout");

extern const uint32_t bft_before_ri[], bft_after_ri[], bft_launch[], bft_spare[];
extern const uint32_t bla_entry_hook[], bla_entry_return[], bla_entry_end[], bla_launch[], bla_inside[];

static bool bla_taken(unsigned path)
{
    return path != BLA_DIRECT && !(path & 1);
}

static bool bla_likely(unsigned path)
{
    return path >= 4 && path != BLA_DIRECT;
}

static bool bla_follower(unsigned path, unsigned offset)
{
    return !bla_taken(path) || offset == 28;
}

static uint32_t bla_branch_word(unsigned from, unsigned to)
{
    return 0x10000000u | ((to - from - 1) & 0xffffu);
}

static bool bla_make_runner(uint32_t *image)
{
    const unsigned hook = bft_spare - bft_image;
    const unsigned words = bla_entry_end - bla_entry_hook;
    if (hook + words > BFT_CODE_BYTES / 4)
        return false;
    memcpy(image, bft_image, BFT_CODE_BYTES);
    memcpy(image + hook, bla_entry_hook, words * sizeof *image);
    image[bft_before_ri - bft_image] = bla_branch_word(bft_before_ri - bft_image, hook);
    image[bft_before_ri - bft_image + 1] = 0;
    const unsigned resume = hook + (bla_entry_return - bla_entry_hook);
    image[resume] = bla_branch_word(resume, bft_after_ri - bft_image);
    image[bft_launch - bft_image] = *bla_launch;
    return true;
}

static void bla_body(uint32_t *source, uint32_t *target, unsigned path, unsigned offset, unsigned mode)
{
    memset(source, 0, ACCU_bft_source_BYTES);
    memset(target, 0, ACCU_bft_target_BYTES);
    /* The same NOP/MFC0 slot precedes the return on both paths. Follower
       +4 is common to ordinary fallthrough, annulment at +28 and direct
       entry. The warm target uses the same return sequence. */
    source[BLA_NEXT_OFFSET / 4 + 1] = bft_body[BFT_NEXT_OFFSET / 4];
    source[BLA_NEXT_OFFSET / 4 + 2] = bft_body[BFT_NEXT_OFFSET / 4 + 1];
    target[1] = bft_target[0];
    target[2] = bft_target[1];
    if (mode == BLA_COUNT) {
        if (bla_taken(path))
            target[0] = *bla_inside;
        else
            source[BLA_NEXT_OFFSET / 4] = *bla_inside;
    }
    if (path == BLA_DIRECT)
        return;

    /* VR4300 UM BEQL/BNEL nullify the delay instruction when untaken.
       Keep register operands and branch displacement the same as BEQ/BNE. */
    const uint32_t opcode = 0x10000000u | (bla_likely(path) ? 0x40000000u : 0) | ((path & 2) << 25);
    const unsigned pc = BFT_SOURCE + offset;
    source[offset / 4] = opcode | (17u << 21) | (((BFT_TARGET - pc - 4) / 4) & 0xffff);
    source[offset / 4 + 1] = mode == BLA_INCREMENT ? 0x26730001u : 0; /* ADDIU s3,s3,1. */
}

static unsigned bla_inspect(struct bla_row *r, uint32_t origin)
{
    const struct bft_sample *s = &r->sample;
    const uint32_t mask = 0xffffffc0u;
    const uint32_t before = tag(r->prime == BFT_ALIAS_HOT ? BFT_WITNESS : BFT_FOLLOWER);
    const uint32_t after = bla_follower(r->path, r->offset) ? tag(BFT_FOLLOWER) : before;
    const unsigned marker = bla_taken(r->path) ? BFT_FAR_MARK : BFT_NEXT_MARK;
    const bool executes_slot = r->mode == BLA_INCREMENT && (bla_taken(r->path) || !bla_likely(r->path));
    unsigned flags = 0;
    if ((s->tags[0] & mask) != tag(BFT_SOURCE) || (s->tags[1] & mask) != tag(BFT_TARGET) ||
        (s->tags[2] & mask) != before || (s->tags[5] & mask) != tag(BFT_WITNESS))
        flags |= BAD_TAG;
    if ((s->tags[3] & mask) != after || (s->tags[4] & mask) != after)
        flags |= BFT_BAD_FOLLOWER;
    if (s->marker != marker || s->slot != executes_slot || s->later[2] != BFT_ALIAS_MARK ||
        (r->mode == BLA_COUNT ? s->link - s->stamp[2] > s->stamp[3] - s->stamp[2] : s->link != BFT_LINK_SEED))
        flags |= BAD_RESULT;

    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    if (!accu_count_phase_cycles(s->stamp, &r->cycles) || 2 * ((s->stamp[2] - origin) % 3) + half != r->phase)
        flags |= BAD_PHASE;
    if (s->beam[0] < IVP_FIRST_LINE || s->beam[0] > IVP_LAST_LINE || s->beam[0] != s->beam[1] ||
        s->edge[1] - s->edge[0] > 128 ||
        s->stamp[2] - s->edge[1] < IVP_AGE || s->stamp[2] - s->edge[0] > IVP_AGE + 192)
        flags |= BAD_BEAM;
    if (!(s->ri[0] & RI_ENABLE) || ((s->ri[0] ^ s->ri[1]) & ~RI_BANK))
        flags |= BAD_DEVICE;
    return flags;
}

static unsigned bla_follower_clock(unsigned path, unsigned offset)
{
    if (path == BLA_DIRECT)
        return 4;
    /* Only the untaken likely branch at +28 moves the measured refill
       residue. Its continuation is follower +4 and its +0 slot is annulled. */
    if (offset == 28 && bla_likely(path) && !bla_taken(path))
        return 6;
    return 5 + (28 - offset) / 4;
}

static bool bla_case(struct bla_packet *p, unsigned path, unsigned offset, unsigned mode)
{
    uint32_t source[ACCU_bft_source_BYTES / 4], target[ACCU_bft_target_BYTES / 4];
    bla_body(source, target, path, offset, mode);
    accu_install_code((void *)BFT_SOURCE, source, sizeof source);
    accu_install_code((void *)BFT_TARGET, target, sizeof target);

    const unsigned phases = p->profile ? PHASES : 3;
    const unsigned cells = phases * BFT_PRIMES;
    BLA_LIVE.entry = BFT_SOURCE + offset;
    BLA_LIVE.bft.input = bla_taken(path) == !!(path & 2);
    for (unsigned i = 0; i < cells; ++i) {
        const unsigned cell = p->profile == 2 ? cells - 1 - i : i;
        const unsigned prime = cell % BFT_PRIMES, phase = cell / BFT_PRIMES;
        struct bla_row *const r = &p->rows[p->count];
        *r = (struct bla_row){.offset = offset, .path = path, .mode = mode, .prime = prime, .phase = phase};
        const uintptr_t resident = prime == BFT_ALIAS_HOT ? BFT_WITNESS : BFT_FOLLOWER;
        typedef unsigned runner(uintptr_t, uintptr_t, struct bla_live *, unsigned);
        if (((runner *)BFT_CODE)(BFT_SOURCE, resident, &BLA_LIVE, phase)) {
            p->flags |= BAD_BEAM;
            return false;
        }
        r->sample = BLA_LIVE.bft.sample;
        r->flags = bla_inspect(r, p->origin);
        if (i % BFT_PRIMES) {
            const struct bft_sample *const a = &(r - 1)->sample, *const b = &r->sample;
            if (a->stamp[2] - a->edge[1] > b->stamp[2] - b->edge[0] ||
                b->stamp[2] - b->edge[1] > a->stamp[2] - a->edge[0])
                r->flags |= BAD_BEAM;
        }
        p->flags |= r->flags;
        ++p->count;
    }

    if (!image_intact(BFT_SOURCE, source, sizeof source) || !image_intact(BFT_TARGET, target, sizeof target))
        p->flags |= BAD_CODE;
    return true;
}

static void bla_score(const struct bla_packet *p)
{
    for (unsigned i = 0; i < p->count; i += BFT_PRIMES) {
        const struct bla_row *const cold = &p->rows[i + (p->profile == 2)];
        const struct bla_row *const hot = &p->rows[i + (p->profile != 2)];
        const bool follower = bla_follower(hot->path, hot->offset);
        const int warm = hot->path == BLA_DIRECT ? 7 :
                         9 + (!bla_taken(hot->path) ? (28 - hot->offset) / 4 : 0);
        /* VR4300 UM §11.3.3 gives the refill sequence. BFT1 measures
           the phase-dependent cost, relative to the matched warm arm. */
        const unsigned request_phase = (cold->phase + bla_follower_clock(cold->path, cold->offset)) % 3;
        const int refill = follower ? 50 + (request_phase != 0) : 0;
        accu_timing_in_range(hot->cycles, warm, warm);
        accu_timing_in_range((int)cold->cycles - (int)hot->cycles, refill, refill);
        for (unsigned j = 0; j < BFT_PRIMES; ++j) {
            const struct bla_row *const r = &p->rows[i + j];
            const bool displaced = follower || r->prime == BFT_FOLLOWER_HOT;
            const uint32_t later = r->sample.later[1] - r->sample.later[0];
            accu_timing_in_range(2 * later, displaced ? 54 : 4, displaced ? 56 : 6);
        }
        if (hot->mode == BLA_COUNT) {
            const int cold_split = 2 * (int)(cold->sample.link - cold->sample.stamp[2]);
            const int hot_split = 2 * (int)(hot->sample.link - hot->sample.stamp[2]);
            const int hot_half = (int)(hot->sample.stamp[1] - hot->sample.stamp[0]) - 1;
            accu_timing_in_range((int)hot->cycles - hot_split + hot_half, 3, 4);
            accu_timing_in_range(cold_split - hot_split, refill - 1, refill + 1);
        }
    }
}

static void bla_capture(struct accu_result *result)
{
    (void)result;
    struct bla_packet *const p = &BLA_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(BLA_ID, p, offsetof(struct bla_packet, rows) + p->count * sizeof(struct bla_row));
}

static void bla_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct bla_packet *const p = &BLA_PACKET;
    memset(p, 0, offsetof(struct bla_packet, rows));
    p->magic = BLA_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct bla_row);
    p->elapsed = TICKS_READ();
    p->profile = accu_test_argument();
    p->expected = p->profile ? BLA_ROWS : BLA_COMPACT_ROWS;
    p->runner = BFT_CODE;
    p->open = BFT_CODE + 4 * (bft_open - bft_image);
    p->close = BFT_CODE + 4 * (bft_close - bft_image);
    p->source = BFT_SOURCE;
    p->follower = BFT_FOLLOWER;
    p->target = BFT_TARGET;
    p->witness = BFT_WITNESS;
    accu_after_cleanup(bla_capture);
    if (!accu_guard_rcp_origin(&p->origin)) {
        accu_exact(result, p->flags = BAD_PHASE, 0);
        return;
    }
    BLA_LIVE.bft.origin = p->origin;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    const uint32_t origin = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    uint32_t runner[BFT_CODE_BYTES / 4];
    if (!prepare_video(origin, WINDOW_V) || !bla_make_runner(runner)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    snapshot(&p->video[0]);
    if (!video_ok(&p->video[0], origin)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    accu_install_code((void *)BFT_CODE, runner, sizeof runner);
    accu_install_code((void *)BFT_WITNESS, bft_witness, ACCU_bft_witness_BYTES);
    for (unsigned i = 0; i < BLA_CASES; ++i) {
        const unsigned cell = p->profile == 2 ? BLA_CASES - 1 - i : i;
        const bool direct = cell >= BLA_BRANCH_CASES;
        const unsigned path = direct ? BLA_DIRECT : cell / BLA_MODES % BLA_PATHS;
        const unsigned offset = direct ? BLA_NEXT_OFFSET : 16 + 4 * (cell / (BLA_MODES * BLA_PATHS));
        const unsigned mode = direct ? (cell == BLA_BRANCH_CASES ? BLA_NOP : BLA_COUNT) : cell % BLA_MODES;
        if (!p->profile && offset < 24 && mode != BLA_NOP)
            continue;
        if (!bla_case(p, path, offset, mode))
            goto finish;
    }
    snapshot(&p->video[1]);
    if (!video_ok(&p->video[1], origin))
        p->flags |= BAD_DEVICE;
    if (!image_intact(BFT_CODE, runner, sizeof runner) || !image_intact(BFT_WITNESS, bft_witness, ACCU_bft_witness_BYTES))
        p->flags |= BAD_CODE;
finish:
    if (p->count != p->expected)
        p->flags |= BAD_PHASE;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        bla_score(p);
}

static const struct accu_parameter_range bla_ranges[] = {{1, 2, 1, "Six phases, forward or reverse"}};
static const struct accu_parameters bla_parameters = {.ranges = bla_ranges, .range_count = 1};
const struct accu_test_meta accu_bla_meta = {.parameters = &bla_parameters};

#undef BLA_LIVE
#undef BLA_PACKET
