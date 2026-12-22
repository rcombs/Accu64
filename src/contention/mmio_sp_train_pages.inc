enum { MST_PAGE_TRAIN = 0x4d535432, MST_PAGE_SINGLE = 0x4d535433, MST_PAGE_COMPACT = 0x4d535434 };
enum { MST_SINGLE_COMPACT = 0x4d535435, MST_PAGE_COMPACT_OFFSET = 0x1a000, MST_SINGLE_COMPACT_OFFSET = 0x1b000 };
enum { PAGE_DRY, PAGE_FIRST, PAGE_LAST, PAGE_DISJOINT, PAGE_OTHER, PAGE_TARGETS };

#define MST_BASE_PHYSICAL ((ACCU_SCRATCH_BASE & 0x7fffff) + ACCU_dcr_source_OFFSET)
enum {
    MST_FIRST_PHYSICAL = MST_BASE_PHYSICAL,
    MST_LAST_PHYSICAL = MST_BASE_PHYSICAL + 0xc00,
    MST_DISJOINT_PHYSICAL = MST_LAST_PHYSICAL - 0x1800,
    MST_OTHER_PHYSICAL = MST_DISJOINT_PHYSICAL ^ 0x200000,
};

static const uint32_t mst_page_addresses[] = {
    [PAGE_DRY] = SEED,
    [PAGE_FIRST] = 0xa0000000u | MST_FIRST_PHYSICAL,
    [PAGE_LAST] = 0xa0000000u | MST_LAST_PHYSICAL,
    [PAGE_DISJOINT] = 0xa0000000u | MST_DISJOINT_PHYSICAL,
    [PAGE_OTHER] = 0xa0000000u | MST_OTHER_PHYSICAL,
};
/* The polled +68 and its two fixed neighbors are graded by actual
 * opening below. Their selectors are not timestamps. */
static const struct mst_cut {
    uint8_t age;
    int8_t lower, upper;
} mst_single_ages[] = {
    {28, -2, 2}, {36, -2, 2}, {42, -1, 1}, {48, 8, 18}, {56, 13, 22},
    {.age = 68}, {92, 7, 14}, {.age = 67}, {.age = 69},
};
static const uint8_t mst_compact_ages[] = {42, 56, 67, 69};

struct mst_page_clock {
    struct mst_clock cpu;
    uint32_t first_pointer, other_pointer;
    struct aperture prime;
    uint32_t first_word, other_word;
};

struct mst_page_row {
    struct mst_row row;
    uint32_t age;
    struct aperture prime;
    uint32_t first_word, other_word;
};

struct mst_page_packet {
    uint32_t magic, count, stride, flags, access_pc, rsp_offer_pc, dma, ram, bytes, samples;
    uint32_t video, h, v;
    uint32_t addresses[PAGE_TARGETS - 1];
    struct mst_page_row rows[];
};

extern const uint32_t accu_mst_warm_limit[], accu_mst_prime_hook[], accu_mst_finish_hook[];
extern const uint32_t accu_mst_count_slot[], accu_mst_age_slot[], accu_mst_first_slot[];
extern const uint32_t accu_mst_fixed[], accu_mst_prime[], accu_mst_finish[], accu_mst_pages_end[];

_Static_assert(offsetof(struct mst_page_clock, first_pointer) == MST_PRIME_FIRST &&
               offsetof(struct mst_page_clock, other_pointer) == MST_PRIME_OTHER &&
               offsetof(struct mst_page_clock, prime) == MST_PRIME_OPEN &&
               offsetof(struct mst_page_clock, first_word) == MST_FIRST_WORD &&
               offsetof(struct mst_page_clock, other_word) == MST_OTHER_WORD &&
               sizeof(struct mst_page_clock) <= ACCU_rdp_restart_offer_live_BYTES &&
               sizeof(struct mst_page_packet) + 2 * MST_DIRECTIONS * PAGE_TARGETS *
                   PSP_COUNT(mst_single_ages) * sizeof(struct mst_page_row) <= ACCU_probe_packet_BYTES &&
               MST_COMPACT_OFFSET + sizeof(struct mst_packet) + PSP_COUNT(mst_periods) *
                   MST_DIRECTIONS * MST_TARGETS * sizeof(struct mst_row) <= MST_PAGE_COMPACT_OFFSET &&
               MST_PAGE_COMPACT_OFFSET + sizeof(struct mst_page_packet) + MST_DIRECTIONS *
                   PAGE_TARGETS * sizeof(struct mst_page_row) <= MST_SINGLE_COMPACT_OFFSET &&
               MST_SINGLE_COMPACT_OFFSET + sizeof(struct mst_page_packet) + PSP_COUNT(mst_compact_ages) *
                   MST_DIRECTIONS * 2 * sizeof(struct mst_page_row) <= ACCU_probe_packet_BYTES,
               "MST placement sampler and packet");
_Static_assert(MST_DISJOINT_PHYSICAL >= (ACCU_SCRATCH_BASE & 0x7fffff) + ACCU_dcr_commands_OFFSET +
                   ACCU_dcr_commands_BYTES &&
               (MST_FIRST_PHYSICAL >> 11) == ((MST_BASE_PHYSICAL + 4) >> 11) &&
               (MST_LAST_PHYSICAL >> 11) == ((MST_BASE_PHYSICAL + MST_BYTES + 3) >> 11) &&
               (MST_DISJOINT_PHYSICAL >> 11) != (MST_FIRST_PHYSICAL >> 11) &&
               (MST_DISJOINT_PHYSICAL >> 20) == (MST_LAST_PHYSICAL >> 20) &&
               MST_OTHER_PHYSICAL >= ACCU_EXPANSION_FIXTURE_BASE &&
               MST_OTHER_PHYSICAL + 4 <= ACCU_EXPANSION_FIXTURE_END,
               "Guarded words outside the descriptor and distinct 2 KiB pages");

static void mst_page_instruction(uint32_t *code, const uint32_t *slot, uint32_t instruction)
{
    accu_install_code(code + (slot - accu_mst_image), &instruction, sizeof instruction);
}

static uint32_t mst_page_branch(const uint32_t *slot, const uint32_t *destination)
{
    return 0x10000000u | ((destination - slot - 1) & 0xffffu);
}

static void mst_install_pages(uint32_t *code, unsigned samples)
{
    const size_t bytes = 4 * (accu_mst_pages_end - accu_mst_image);
    accu_install_code(code, accu_mst_image, bytes);
    mst_page_instruction(code, accu_mst_warm_limit, (*accu_mst_warm_limit & 0xffff0000u) | bytes);
    mst_page_instruction(code, accu_mst_prime_hook, mst_page_branch(accu_mst_prime_hook, accu_mst_prime));
    mst_page_instruction(code, accu_mst_finish_hook, mst_page_branch(accu_mst_finish_hook, accu_mst_finish));
    mst_page_instruction(code, accu_mst_finish_hook + 1, 0);
    mst_page_instruction(code, accu_mst_count_slot, (*accu_mst_count_slot & 0xffff0000u) | samples);
    mst_page_instruction(code, accu_mst_first_slot, (*accu_mst_first_slot & 0xffff0000u) | samples);
}

static uint32_t mst_page_trial(struct mst_page_row *visit, volatile uint32_t *ram,
                               unsigned bytes, unsigned samples)
{
    struct mst_row *const row = &visit->row;
    struct mst_page_clock *const plan = (void *)ACCU_SCRATCH(rdp_restart_offer_live);
    void *const code = ACCU_SCRATCH(dcr_code);
    unsigned (*const sampler)(struct mst_clock *, void *) = code;
    /* Install the dry opcode and deadline before warming the fixed sampler. */
    mst_page_instruction(code, accu_mst_access, row->target == PAGE_DRY ? 0x00c01025u : *accu_mst_access);
    if (visit->age == 67 || visit->age == 69) {
        mst_page_instruction(code, accu_mst_age_slot, mst_page_branch(accu_mst_age_slot, accu_mst_fixed));
        mst_page_instruction(code, accu_mst_fixed, *accu_mst_fixed + (visit->age - 67));
    } else {
        mst_page_instruction(code, accu_mst_age_slot, (*accu_mst_age_slot & 0xffff0000u) | visit->age);
    }
    mst_stage(row->direction, ram, bytes);
    *plan = (struct mst_page_clock){.cpu = row->cpu, .first_pointer = mst_page_addresses[PAGE_FIRST],
        .other_pointer = mst_page_addresses[PAGE_OTHER]};
    plan->cpu.target = mst_page_addresses[row->target];
    const unsigned status = sampler(&plan->cpu, code);
    row->cpu = plan->cpu;
    visit->prime = plan->prime;
    visit->first_word = plan->first_word;
    visit->other_word = plan->other_word;
    if (status)
        return status == 2 ? MST_IRQ : MST_SETUP;
    unsigned flags = mst_collect(row, ram, bytes, samples, visit->age, row->target == PAGE_DRY ? SEED : GUARD);
    if (visit->first_word != GUARD || visit->other_word != GUARD ||
        visit->prime.lo - row->cpu.edge.hi >= row->cpu.phase ||
        visit->prime.hi - row->cpu.edge.hi >= row->cpu.phase)
        flags |= MST_SETUP;
    for (unsigned target = PAGE_FIRST; target < PAGE_TARGETS; ++target)
        if (*(volatile const uint32_t *)(uintptr_t)mst_page_addresses[target] != GUARD)
            flags |= MST_PAYLOAD;
    return flags;
}

static const struct mst_clock *mst_page_clock_at(const struct mst_page_row *group, unsigned cells, unsigned arm)
{
    return &group[group[0].row.visit ? cells - 1 - arm : arm].row.cpu;
}

/* Qualified on independent NTSC cold boots. Compare each live arm to
   its own parked address before grading the same-bank interaction. */
static bool mst_page_score(struct accu_result *result, const struct mst_page_packet *report, unsigned targets)
{
    static const uint8_t train_bounds[2][PAGE_TARGETS - 1][2] = {
        {{100, 147}, {100, 152}, {125, 172}, {72, 128}},
        {{65, 111}, {48, 87}, {54, 112}, {50, 91}},
    };
    const unsigned cells = MST_DIRECTIONS * targets;
    for (unsigned first = 0; first < report->count; first += cells) {
        const struct mst_page_row *const group = &report->rows[first];
        const bool spaced = group[0].row.cpu.period == 64;
        unsigned age_index = 0;
        if (report->samples == 1) {
            while (age_index < PSP_COUNT(mst_single_ages) && mst_single_ages[age_index].age != group[0].age)
                ++age_index;
            if (age_index == PSP_COUNT(mst_single_ages))
                return false;
        }
        for (unsigned direction = MST_IN; direction <= MST_OUT; ++direction) {
            int32_t extra[PAGE_TARGETS] = {0};
            const struct mst_clock *solo[PAGE_TARGETS], *joint[PAGE_TARGETS];
            for (unsigned target = 1; target < targets; ++target) {
                solo[target] = mst_page_clock_at(group, cells, target);
                joint[target] = mst_page_clock_at(group, cells, direction * targets + target);
                if (!mst_matched(joint[target], solo[target]))
                    return false;
                extra[target] = (int32_t)joint[target]->sum - (int32_t)solo[target]->sum;
                if (report->samples == 1) {
                    const unsigned age = group[0].age;
                    if (age == 67 || age == 68 || age == 69) {
                        const unsigned open = joint[target]->first.lo - joint[target]->release.lo;
                        if (age != 68 && (open != age + 5 ||
                            open != solo[target]->first.lo - solo[target]->release.lo))
                            return false;
                        if (open != 72 && open != 74)
                            return false;
                        /* The later grant adds twelve Count. The parked
                         * and live reads can each move by one Count in
                         * opposite directions at the same opening. */
                        const int grant = open == 74 ? 12 : 0;
                        const int lower = direction == MST_IN ? 6 : 7;
                        const int upper = direction == MST_IN ? 8 : 10;
                        accu_timing_check(result, extra[target], grant + lower - 2, grant + upper + 2);
                    } else {
                        const struct mst_cut cut = mst_single_ages[age_index];
                        accu_timing_check(result, extra[target], cut.lower, cut.upper);
                    }
                } else {
                    const uint8_t *const bounds = train_bounds[spaced][target - 1];
                    accu_timing_check(result, extra[target], bounds[0], bounds[1]);
                }
            }
            if (report->samples == 1)
                continue;
            if (!mst_matched(joint[PAGE_DISJOINT], joint[PAGE_OTHER]) ||
                !mst_matched(solo[PAGE_DISJOINT], solo[PAGE_OTHER]) ||
                !mst_matched(joint[PAGE_DISJOINT], solo[PAGE_OTHER]) ||
                !mst_matched(solo[PAGE_DISJOINT], joint[PAGE_OTHER]))
                return false;
            const int32_t difference = extra[PAGE_DISJOINT] - extra[PAGE_OTHER];
            if (!spaced)
                accu_timing_check(result, difference, 24, 82);
            else if (direction == MST_OUT)
                accu_timing_check(result, difference, 6, 38);
        }
    }
    return true;
}

static bool mst_prepare_pages(uint32_t addresses_out[PAGE_TARGETS - 1], bool compact)
{
    const void *const remote = accu_expansion_workspace(MST_OTHER_PHYSICAL, 4);
    if (!remote || !mbc_quiet_sp(compact) ||
        (dpc[DPC_STATUS] & DPC_BUSY) || (sp[5] | sp[6]) ||
        (accu_mst_pages_end - accu_mst_image) * 4 > ACCU_dcr_code_BYTES ||
        (accu_mst_worker_end - accu_mst_worker) * 4 > 4096 - RSP_ENTRY)
        return false;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    for (unsigned target = PAGE_FIRST; target < PAGE_TARGETS; ++target) {
        const uint32_t address = mst_page_addresses[target];
        addresses_out[target - 1] = address & 0x7fffff;
        data_cache_hit_writeback_invalidate(CachedAddr((void *)(uintptr_t)(address & ~15u)), 16);
        *(volatile uint32_t *)(uintptr_t)address = GUARD;
    }
    *(volatile uint32_t *)0xa430000cu = 0x556; /* SP alone drives IP2. */
    return true;
}

static void sp_train_pages(struct accu_result *result, bool single, bool compact)
{
    void *const code = ACCU_SCRATCH(dcr_code);
    volatile uint32_t *const ram = BUFFER + 4;
    const unsigned offset = !compact ? 0 : single ? MST_SINGLE_COMPACT_OFFSET : MST_PAGE_COMPACT_OFFSET;
    struct mst_page_packet *const report = (void *)(ACCU_SCRATCH(probe_packet) + offset);
    *report = (struct mst_page_packet){
        .magic = single ? (compact ? MST_SINGLE_COMPACT : MST_PAGE_SINGLE) :
                          (compact ? MST_PAGE_COMPACT : MST_PAGE_TRAIN),
        .stride = sizeof(struct mst_page_row),
        .dma = PhysicalAddr(ram), .ram = MST_LAST_PHYSICAL, .bytes = MST_BYTES,
        .samples = single ? 1 : MST_SAMPLES,
        .access_pc = (uintptr_t)code + 4 * (accu_mst_access - accu_mst_image),
        .rsp_offer_pc = RSP_ENTRY + 4 * (accu_mst_offer - accu_mst_worker),
    };
    if (!mst_prepare_pages(report->addresses, compact)) {
        report->flags = MST_SETUP;
        goto export;
    }
    report->video = vi[0];
    report->h = vi[9];
    report->v = vi[10];
    mst_install_pages(code, report->samples);
    const unsigned schedules = single ? (compact ? PSP_COUNT(mst_compact_ages) : PSP_COUNT(mst_single_ages)) :
        (compact ? 1 : PSP_COUNT(psp_phases) * PSP_COUNT(mst_periods));
    const unsigned targets = single && compact ? 2 : PAGE_TARGETS;
    const unsigned cohort = schedules * MST_DIRECTIONS * targets;
    for (unsigned visit = 0; visit < (compact ? 1u : 2u); ++visit) {
        for (unsigned i = 0; i < cohort; ++i) {
            const unsigned arm = visit ? cohort - 1 - i : i;
            const unsigned schedule = arm / (MST_DIRECTIONS * targets);
            const unsigned target = arm % targets;
            struct mst_page_row *const sample = &report->rows[report->count++];
            *sample = (struct mst_page_row){
                .row = {.visit = visit, .target = single && compact && target ? PAGE_OTHER : target,
                    .direction = arm / targets % MST_DIRECTIONS,
                    .cpu.phase = psp_phases[single ? 0 : schedule / PSP_COUNT(mst_periods)],
                    .cpu.period = single ? 0 : mst_periods[schedule % PSP_COUNT(mst_periods)]},
                .age = single ? (compact ? mst_compact_ages[schedule] : mst_single_ages[schedule].age) : MST_START_AGE,
            };
            sample->row.flags = mst_page_trial(sample, ram, MST_BYTES, report->samples);
            report->flags |= sample->row.flags;
            if (sample->row.flags & (MST_SETUP | MST_IRQ))
                goto export;
        }
    }
export:
    if (!compact || report->flags)
        accu_exact(result, report->flags, 0);
    if (!report->flags && !mst_page_score(result, report, single && compact ? 2 : PAGE_TARGETS)) {
        report->flags = MST_SAMPLER;
        accu_exact(result, report->flags, 0);
    }
    const bool timing_miss = accu_has_timing(result) &&
        ((int32_t)result->value < (int32_t)result->lower || (int32_t)result->value > (int32_t)result->upper);
    if (!compact || report->flags || timing_miss) {
        const size_t bytes = sizeof *report + report->count * sizeof(struct mst_page_row);
        data_cache_hit_writeback(report, bytes);
        accu_probe_capture(ID, report, bytes);
    }
}

#include "mmio_sp_train_grant.inc"
