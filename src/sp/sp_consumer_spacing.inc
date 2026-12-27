/* Keep the SW and follower PCs, use operands and drain fixed while
   swapping an independent SLL with the dependent XOR. */
enum { SPU_FORWARD = 10, SPU_REVERSE = 11, SPU_MAGIC = 0x53505531 /* SPU1 */ };
enum { SPU_SINGLE, SPU_TARGET, SPU_LEAD, SPU_SHAPES };
enum {
    SPU_FOLLOWERS = 3, SPU_OFFERS = 2, SPU_DISTANCES = 2,
    SPU_ARMS = SPU_FOLLOWERS * SPU_OFFERS * SPU_DISTANCES,
    SPU_CASES = SPU_SHAPES * STT_BANKS * STT_BANKS * SPU_ARMS,
    SPU_ROWS = SPU_CASES * PHASES,
    SPU_COMPACT_PHASES = 2,
    SPU_COMPACT_ROWS = SPU_SHAPES * STT_BANKS * 2 * SPU_OFFERS * SPU_DISTANCES * SPU_COMPACT_PHASES,
};
struct spu_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    struct stt_row rows[SPU_ROWS];
};

_Static_assert(offsetof(struct spu_packet, rows) == 88 && SPU_COMPACT_ROWS < SPU_ROWS &&
               sizeof(struct spu_packet) + sizeof(struct snl_packet) + sizeof(struct spd_packet) <=
                   ACCU_probe_packet_BYTES, "SPU1 standalone and appended capture layouts");

#define SPU_IMAGE(name) name[], name##_offer[], name##_follow[], name##_use[]
extern const uint32_t SPU_IMAGE(spu_single), SPU_IMAGE(spu_target), SPU_IMAGE(spu_lead);
#undef SPU_IMAGE
struct spu_body { const uint32_t *image, *offer, *follow, *use; };
#define SPU_BODY(name) {name, name##_offer, name##_follow, name##_use}
static const struct spu_body spu_bodies[SPU_SHAPES] = {
    SPU_BODY(spu_single), SPU_BODY(spu_target), SPU_BODY(spu_lead),
};
#undef SPU_BODY

static struct stt_case spu_describe(unsigned which)
{
    const unsigned operand = which / (SPU_OFFERS * SPU_DISTANCES) % SPU_FOLLOWERS;
    return (struct stt_case){
        .issuer = which / (STT_BANKS * SPU_ARMS) % STT_BANKS,
        .bank = which / SPU_ARMS % STT_BANKS,
        .follower = operand == 2 ? STT_OTHER : operand,
        .stores = 1,
        .offer = which & 1,
    };
}

static unsigned spu_iterations(unsigned shape)
{
    return shape == SPU_SINGLE ? 1 : SNL_ITERATIONS;
}

static uint32_t spu_value(struct stt_case access, unsigned shape)
{
    const uint32_t operand = access.follower == STT_REG ? SNF_STORE_WORD :
        stt_word(access, stt_read_bank(access), 0);
    const unsigned trips = spu_iterations(shape);
    uint32_t witness = SNF_STORE_WORD;
    for (unsigned i = 0; i < trips; ++i)
        witness = (witness << 1) ^ (operand ^ SNF_STORE_WORD);
    return witness;
}

static void spu_prepare(unsigned which, struct stt_case access, unsigned shape, uint32_t *image)
{
    const struct spu_body *const b = &spu_bodies[shape];
    memcpy(image, b->image, SNL_BODY_BYTES);
    if (access.offer)
        image[stt_slot(b->offer, b->image)] = *spd_store;
    if (access.follower != STT_REG) {
        const uintptr_t write = (uintptr_t)stt_bank(access.bank)->words;
        const uintptr_t read = (uintptr_t)stt_bank(stt_read_bank(access))->words;
        image[stt_slot(b->follow, b->image)] = *spd_lw | (uint16_t)(read - write);
    }
    if (which / SPU_OFFERS % SPU_DISTANCES) {
        const unsigned use = stt_slot(b->use, b->image);
        image[use] = b->use[1];
        image[use + 1] = b->use[0];
    }
}

static void spu_measure(struct spu_packet *p, bool compact, bool reverse)
{
    for (unsigned i = 0; i < SPU_CASES; ++i) {
        const unsigned which = reverse ? SPU_CASES - 1 - i : i;
        const struct stt_case access = spu_describe(which);
        if (compact && (!access.issuer || access.follower == STT_OTHER))
            continue;
        const unsigned shape = which / (STT_BANKS * STT_BANKS * SPU_ARMS);
        const uintptr_t target = (access.issuer ? IMEM : DMEM) + SNL_CODE_OFFSET;
        uint32_t image[SNL_BODY_BYTES / 4];
        spu_prepare(which, access, shape, image);
        prepare_image(target, image);
        if (!check_image(target, image)) {
            p->flags |= BAD_IMAGE;
            return;
        }
        for (unsigned k = 0; k < PHASES; ++k) {
            const unsigned phase = reverse ? PHASES - 1 - k : k;
            if (compact && phase % 3)
                continue;
            struct stt_row *const row = &p->rows[p->count++];
            stt_sample(row, which * PHASES + phase, target, access, p->origin, p->code,
                       spu_value(access, shape));
            p->flags |= row->flags;
        }
        if (!check_image(target, image)) {
            p->flags |= BAD_IMAGE;
            return;
        }
    }
}

static bool spu_matched(const struct spu_packet *p, unsigned phases, unsigned arms)
{
    for (unsigned start = 0; start < p->count; start += phases * arms)
        for (unsigned phase = 0; phase < phases; ++phase) {
            uint32_t lower = 0, upper = UINT32_MAX;
            for (unsigned arm = 0; arm < arms; ++arm) {
                const struct snl_observation *const s = &p->rows[start + arm * phases + phase].sample;
                const uint32_t lo = s->stamp[2] - s->edge[1], hi = s->stamp[2] - s->edge[0];
                if (lo > lower)
                    lower = lo;
                if (hi < upper)
                    upper = hi;
            }
            if (lower > upper)
                return false;
        }
    return true;
}

static void spu_grade(struct spu_packet *p, bool compact)
{
    const unsigned phases = compact ? SPU_COMPACT_PHASES : PHASES;
    const unsigned arms = (compact ? SPU_FOLLOWERS - 1 : SPU_FOLLOWERS) * SPU_OFFERS * SPU_DISTANCES;
    if (p->count != (compact ? SPU_COMPACT_ROWS : SPU_ROWS) || !spu_matched(p, phases, arms)) {
        p->flags |= BAD_PHASE;
        return;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        struct stt_row *const row = &p->rows[i];
        const unsigned which = row->cell / PHASES;
        const unsigned shape = which / (STT_BANKS * STT_BANKS * SPU_ARMS);
        const unsigned phase = row->cell % PHASES;
        const struct stt_case access = spu_describe(which);
        const bool load = access.follower != STT_REG;
        const bool immediate = which / SPU_OFFERS % SPU_DISTANCES == 0;
        const unsigned trips = spu_iterations(shape);
        /* Both scouts measure the same absolute baseline for the
           two loop landings. The three-clock LW interaction drops
           only for an IMEM SW with a delayed consumer. */
        const unsigned interaction = load && (!access.bank || immediate) ? 3 : 0;
        const int32_t excess = access.offer ? trips * ((access.bank ? 9 : 3) + interaction) : 0;
        const unsigned ref = !access.offer ? i : p->profile == SPU_REVERSE ? i + phases : i - phases;
        row->expected = (shape == SPU_SINGLE ? 575 : 2465) + 27 * trips * load + excess - phase % 3;
        row->contrast = (int32_t)row->clocks - (int32_t)p->rows[ref].clocks;
        const bool clocks_ok = accu_timing_in_range(row->clocks, row->expected, row->expected);
        const bool contrast_ok = accu_timing_in_range(row->contrast, excess, excess);
        if (!clocks_ok || !contrast_ok)
            row->flags |= BAD_TIMING;
        p->flags |= row->flags;
    }
}

static size_t spu_collect(struct spu_packet *p, unsigned profile)
{
    const bool compact = !profile;
    const size_t header = offsetof(struct spu_packet, rows);
    accu_probe_clear_buffers(p, header + (compact ? SPU_COMPACT_ROWS : SPU_ROWS) * sizeof *p->rows);
    p->magic = SPU_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->code = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);
    p->elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!compact && !accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    p->before = snl_state();
    if (!quiet(p->before))
        p->flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    if (!p->flags) {
        /* Default continues directly after PSDT with its sampler
           installed and the same quiet video and SP claims. */
        if (!compact)
            accu_install_code((void *)(uintptr_t)p->code, sp_cpu_clock, SCT_RUNNER_BYTES);
        spu_measure(p, compact, profile == SPU_REVERSE);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK))
        p->flags |= BAD_DEVICE;
    if (!p->flags)
        spu_grade(p, compact);
    p->elapsed = TICKS_READ() - p->elapsed;
    return header + p->count * sizeof *p->rows;
}

static void spu_run(struct accu_result *result, unsigned profile)
{
    struct spu_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const size_t bytes = spu_collect(p, profile);
    accu_probe_capture(ID, p, bytes);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}
