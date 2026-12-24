enum { PTB_SHAM, PTB_DEST_ROW, PTB_OTHER_ROW, PTB_PRIMES };
enum {
    PTB_ID = 2864, PTB_FORWARD = 1, PTB_REVERSE = 2,
    PTB_RADIUS = 12, PTB_AGES = 2 * PTB_RADIUS + 3, PTB_COMPACT_AGES = 4,
    PTB_LEAD = 1664, PTB_ROW_BYTES = 0x800,
    PTB_DEST_WORD = BUFFER_BYTES - GUARD_BYTES - sizeof(uint32_t),
    PTB_OTHER_WORD = PTB_DEST_WORD + 2 * PTB_ROW_BYTES,
    PTB_CELLS = PTM_PORTS * PTB_AGES * PTB_PRIMES,
};

struct ptb_row {
    struct ptm_row sample;
    uint32_t prime;
    struct prd_read opening;
};
struct ptb_packet {
    struct ptm_header header;
    uint32_t prime_pc, same_addr, other_addr;
    struct ptb_row rows[PRD_VISITS * PRD_BANKS * PTB_CELLS];
};

extern const uint32_t ptb_gate[], ptb_prime_wait[], ptb_prime_read[], ptb_prime_sham[],
                      ptb_post[], ptb_record[];

/* A destination-row prime advances the observed terminal edges at
   PTM1's fixed launch. The sham and the other same-region row agree.
   The one-clock difference between ports is part of the CPU sampling
   result. See the matched cold console cohorts in the qualification. */
static const uint8_t ptb_advances[PTM_PORTS] = {7, 8, 7};

#define PTB_PRIME_READ (*(struct prd_read *)((uint8_t *)&PRD_CLOCK + PRD_CLOCK_BYTES))
_Static_assert(PRD_CLOCK_OFFSET + PRD_CLOCK_BYTES + sizeof PTB_PRIME_READ <= ACCU_isolated_fill_live_BYTES &&
               BUFFER_OFFSET + PTB_DEST_WORD < PTB_ROW_BYTES && PTB_DEST_WORD >= BOUNDARY + GUARD_BYTES &&
               BUFFER_OFFSET + PTB_OTHER_WORD + sizeof(uint32_t) <= ACCU_semantic_data_BYTES &&
               offsetof(struct ptb_packet, rows) == 100 && sizeof(struct ptb_row) == 196 &&
               sizeof(struct ptb_packet) <= ACCU_probe_packet_BYTES, "PI destination prime workspace");

/* The copied image keeps the original WR_LEN and read PCs. The branch
   patches reuse existing delay slots of PTM1's prelaunch and postread
   paths. The only per-treatment opcode is the uncached prime or sham. */
static void ptb_branch(const uint32_t *site, const uint32_t *target)
{
    const uint32_t branch = 0x10000000u | (uint16_t)(target - site - 1);
    accu_install_code((void *)(uintptr_t)ptm_pc(site), &branch, sizeof branch);
}

static void ptb_check_prime(struct ptb_row *r)
{
    struct ptm_row *const s = &r->sample;
    const struct prd_read prime = r->opening;
    const uint32_t prime_age = s->clock.phase[2] - prime.lo;
    const uint32_t prime_duration = prime.hi - prime.lo;
    if (prime_age < 64 || prime_age > 80 || !prime_duration || prime_duration > 56 ||
        s->clock.phase[2] - prime.hi < 12 || s->clock.phase[2] - prime.hi > 80)
        s->flags |= BAD_PHASE;
    if (prime.word != SENTINEL_WORD)
        s->flags |= BAD_DATA;
}

static unsigned ptb_age(unsigned port, unsigned age, bool full)
{
    const unsigned edge = ptm_first_set[port];
    if (full)
        return !age ? PTM_EARLY : age == PTB_AGES - 1 ? PTM_LATE : edge - PTB_RADIUS + age - 1;
    return edge - 1 + age % 2 - (age < 2 ? ptb_advances[port] : 0);
}

static void ptb_grade_edges(struct ptb_packet *p, unsigned ages)
{
    const unsigned group = ages * PTB_PRIMES;
    for (unsigned i = 0; i < p->header.complete; i += group) {
        const struct ptm_row *clear[PTB_PRIMES] = {0}, *set[PTB_PRIMES] = {0};
        for (unsigned j = 0; j < group; ++j) {
            const struct ptb_row *const row = &p->rows[i + j];
            const struct ptm_row *const sample = &row->sample;
            const bool seen = ptm_sample_set(sample);
            const struct ptm_row **const end = seen ? &set[row->prime] : &clear[row->prime];
            if (!*end || (seen ? sample->clocks < (*end)->clocks : sample->clocks > (*end)->clocks))
                *end = sample;
        }

        /* The signed edges use one phase cohort across all three primes,
           including the last clear and first positive in each arm. */
        struct band launch = {INT32_MIN, INT32_MAX}, bank = launch;
        for (unsigned prime = 0; prime < PTB_PRIMES; ++prime) {
            if (!clear[prime] || !set[prime] || clear[prime]->clocks + 1 != set[prime]->clocks) {
                p->rows[i].sample.flags |= PRD_BAD_TIMING;
                p->header.flags |= PRD_BAD_TIMING;
                continue;
            }
            ptm_intersect(clear[prime], &launch, &bank);
            ptm_intersect(set[prime], &launch, &bank);
        }
        if (launch.lo > launch.hi || bank.lo > bank.hi) {
            p->rows[i].sample.flags |= BAD_PHASE;
            p->header.flags |= BAD_PHASE;
        }
    }
}

static void ptb_grade(struct ptb_packet *p, struct accu_result *result, unsigned ages)
{
    for (unsigned i = 0; i < p->header.complete; i += PTB_PRIMES) {
        struct band launch = {INT32_MIN, INT32_MAX}, bank = launch;
        for (unsigned j = 0; j < PTB_PRIMES; ++j)
            ptm_intersect(&p->rows[i + j].sample, &launch, &bank);
        if (launch.lo > launch.hi || bank.lo > bank.hi) {
            p->rows[i].sample.flags |= BAD_PHASE;
            p->header.flags |= BAD_PHASE;
        }
    }

    for (unsigned i = 0; i < p->header.complete; ++i) {
        struct ptb_row *const row = &p->rows[i];
        struct ptm_row *const r = &row->sample;
        const bool set = ptm_sample_set(r);
        const unsigned edge = ptm_first_set[r->port] - (row->prime == PTB_DEST_ROW ? ptb_advances[r->port] : 0);
        if (r->port == PTM_STATUS && (r->clock.tap.word & 15) != (set ? PI_IRQ : PI_DMA_BUSY))
            r->flags |= BAD_IRQ;
        if (set != (r->clocks >= edge))
            r->flags |= PRD_BAD_TIMING;
        p->header.flags |= r->flags;
    }
    ptb_grade_edges(p, ages);
    accu_exact_scored(result, p->header.flags, PRD_BAD_TIMING);
}

static void ptb_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    /* Use PTM1's checked phase zero and the safe 1664-Count RI lead.
       The VR4300 User's Manual §6.3.3 defines the Count cadence. The
       terminal thresholds and any row contrast require console data. */
    const unsigned profile = accu_test_argument();
    const unsigned ages = profile ? PTB_AGES : PTB_COMPACT_AGES;
    const unsigned cells = PTM_PORTS * ages * PTB_PRIMES;
    const unsigned per_visit = PRD_BANKS * cells;
    const unsigned total = per_visit * (profile ? PRD_VISITS : 1);
    struct ptb_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const uint32_t start = TICKS_READ();
    uint32_t asset;
    const bool phase_ready = ptm_configure(&p->header, total, profile, &asset);
    p->header.magic = 0x50544231; /* PTB1 */
    p->header.version = 1;
    p->header.stride = sizeof(struct ptb_row);
    p->prime_pc = ptm_pc(ptb_prime_read);
    p->same_addr = p->header.destination + PTB_DEST_WORD;
    p->other_addr = p->header.destination + PTB_OTHER_WORD;

    if (phase_ready) {
        volatile uint32_t *const other = (void *)(uintptr_t)(p->other_addr | 0xa0000000u);
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)((p->other_addr & ~15u) | 0x80000000u), 16);
        *other = SENTINEL_WORD;
        accu_install_code(CODE, ptm_image, PTM_CODE_BYTES);
        ptb_branch(ptb_gate, ptb_prime_wait);
        ptb_branch(ptb_post, ptb_record);

        for (unsigned i = 0; i < total; ++i) {
            const unsigned visit = i / per_visit, step = i % per_visit;
            const bool reverse = (visit != 0) ^ (profile == PTB_REVERSE);
            const unsigned slot = reverse ? per_visit - 1 - step : step;
            const unsigned cell = slot % cells, cohort = cell / PTB_PRIMES;
            const unsigned port = cohort / ages, age = cohort % ages;
            const unsigned prime = cell % PTB_PRIMES;
            const unsigned clocks = ptb_age(port, age, profile != 0);
            struct ptb_row *const r = &p->rows[p->header.complete++];
            *r = (struct ptb_row){.sample = {.visit = visit, .bank = slot / cells,
                .bytes = BOUNDARY, .lead = PTB_LEAD, .port = port, .clocks = clocks}, .prime = prime};
            const uint32_t address = prime == PTB_OTHER_ROW ? p->other_addr : p->same_addr;
            const uint32_t *const instruction = prime == PTB_SHAM ? ptb_prime_sham : ptb_prime_read;
            accu_install_code((void *)(uintptr_t)p->prime_pc, instruction, sizeof *instruction);
            PTB_PRIME_READ = (struct prd_read){0};
            ptm_visit(&p->header, &r->sample, asset, address | 0xa0000000u);
            r->opening = PTB_PRIME_READ;
            ptb_check_prime(r);
            p->header.flags |= r->sample.flags;
            if (r->sample.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
                break;
        }
        p->header.ri_after = *ri;
        if (!(p->header.ri_after & PRD_REFRESH))
            p->header.flags |= BAD_PHASE;
        if (*other != SENTINEL_WORD)
            p->header.flags |= BAD_DATA;
    } else {
        p->header.flags = BAD_SETUP;
    }
    p->header.elapsed = TICKS_READ() - start;
    if (p->header.complete == total)
        ptb_grade(p, result, ages);
    else
        accu_exact(result, p->header.flags ? p->header.flags : BAD_SETUP, 0);
    accu_probe_capture(PTB_ID, p, offsetof(struct ptb_packet, rows) + p->header.complete * sizeof p->rows[0]);
}

static const struct accu_parameter_range ptb_ranges[] = {
    {PTB_FORWARD, PTB_REVERSE, 1, "Full destination-prime sweep, reciprocal starting order"},
};
static const struct accu_parameters ptb_parameters = {.ranges = ptb_ranges, .range_count = LEN(ptb_ranges)};
const struct accu_test_meta accu_meta_2864 = {.parameters = &ptb_parameters};
