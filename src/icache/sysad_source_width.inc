/* Use the SRW1 opening and issue PCs for all source instructions. */
enum { X_MISS, X_HIT, X_STORE_HIT, X_STORE_ALT, X_STATES };
enum { X_ALU, X_LW, X_LD, X_LBU, X_LHU, X_LWU, X_LWC1, X_LDC1, X_LB, X_LH, X_READS };

static const uint8_t width_gaps[] = {0, 1, 2, 3};
static const struct width_arm {
    unsigned write, witness;
} width_arms[] = {
    {SHAM, ISOLATED}, {SHAM, ADJACENT}, {STORE, LATE},
}, width_store_arms[] = {
    {STORE, EARLY}, {STORE, LATE}, {STORE_DOUBLE, EARLY}, {STORE_DOUBLE, LATE},
};

enum {
    WIDTH_FORWARD = 11, WIDTH_REVERSE = 12,
    WIDTH_ARMS = sizeof width_arms / sizeof *width_arms,
    WIDTH_STORE_ARMS = sizeof width_store_arms / sizeof *width_store_arms,
    WIDTH_ROWS = PHASES * (X_STORE_HIT * X_READS * (sizeof width_gaps * WIDTH_ARMS - 1) +
                         (X_STATES - X_STORE_HIT) * 2 * 2 * WIDTH_STORE_ARMS),
};

_Static_assert((unsigned)WIDTH_ROWS <= ROWS && offsetof(struct live, saved_fpr) == SRX_SAVED_FPR &&
               ((SRX_LINE_ALT & 0x1fffu) + 16 <=
                   ((ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET) & 0x1fffu)) &&
               ((SRX_LINE_ALT ^ SRF_LINE) & 0x1ffff800u) == 0,
               "SRW1 source-width scratch layout");

extern const uint32_t accu_srx_image[], accu_srx_end[], accu_srx_store[];
extern const uint32_t accu_srx_early[], accu_srx_late[], accu_srx_first[], accu_srx_post[], accu_srx_fpr_read[];

static const struct sampler width_sampler = {
    accu_srx_image, accu_srx_end, accu_srx_store, accu_srx_early, accu_srx_late, SRV_CODE,
};
static uint32_t width_status;

static bool width_scope(const struct packet *p)
{
    return p->version == 6;
}

static bool width_fpr(unsigned op)
{
    return op == X_LWC1 || op == X_LDC1;
}

static void width_install(unsigned gap, unsigned op, struct width_arm arm, unsigned bytes)
{
    enum { OP_STORE, OP_FIRST_SHAM, OP_FIRST_READ, OP_WITNESS_SHAM, OP_WITNESS_READ, OP_CONSUME };
    uint32_t image[SRV_CODE_BYTES / 4];
    memcpy(image, accu_srx_image, bytes);
    const ptrdiff_t store = accu_srx_store - accu_srx_image;
    image[store - gap - 1] = accu_srx_first[op];
    if (arm.write)
        image[store] = arm.write == STORE ? accu_srw_ops[OP_STORE] : *accu_srf_store_doubleword;
    const uint32_t *const slot = arm.witness == ADJACENT ? accu_srx_store :
                                 arm.witness == LATE ? accu_srx_late : accu_srx_early;
    image[slot - accu_srx_image] = accu_srw_ops[arm.witness ? OP_WITNESS_READ : OP_WITNESS_SHAM];
    image[slot - accu_srx_image + 1] = accu_srw_ops[OP_CONSUME];
    if (width_fpr(op))
        image[accu_srx_post - accu_srx_image] = *accu_srx_fpr_read;
    accu_install_code((void *)SRV_CODE, image, bytes);
}

static unsigned width_check(const struct packet *p, const struct row *r, const struct data_witness *data)
{
    const unsigned op = r->first;
    const bool hit = r->sink != X_MISS;
    const uint32_t values[] = {
        [X_ALU] = 0, [X_LW] = line_data[0], [X_LD] = line_data[1],
        [X_LBU] = line_data[0] >> 24, [X_LHU] = line_data[0] >> 16,
        [X_LWU] = line_data[0], [X_LWC1] = line_data[0], [X_LDC1] = line_data[1],
        [X_LB] = (uint32_t)(int32_t)(int8_t)(line_data[0] >> 24),
        [X_LH] = (uint32_t)(int32_t)(int16_t)(line_data[0] >> 16),
    };
    const uint32_t high = op == X_LD || op == X_LDC1 ? line_data[0] :
                          op == X_LW || op == X_LB || op == X_LH ? UINT32_MAX : 0;
    unsigned flags = inspect_window(p, r);
    if (!demand_tag(data->tag_before, hit) || !demand_tag(data->tag_after, hit || op != X_ALU))
        flags |= BAD_CACHE;
    /* LWC1 specifies the low word. Keep its upper bits as evidence. */
    if (r->words[0] != values[op] || (op != X_LWC1 && data->first_high != high) ||
        r->words[1] != (r->witness ? VERSION_WORD : 0) ||
        r->seeds[0] != PEER_SEED || r->seeds[1] != RAM_SEED)
        flags |= BAD_WORD;
    for (unsigned i = 0; i < 6; ++i) {
        uint32_t expected = initial_word(i);
        if (i == 2 && r->write)
            expected = r->write == STORE_DOUBLE ? 0 : SRW_PATTERN;
        if (i == 3 && r->write == STORE_DOUBLE)
            expected = SRW_PATTERN;
        if (r->settled[i] != expected)
            flags |= BAD_WORD;
    }
    return flags;
}

static void width_visit(struct packet *p, unsigned state, unsigned gap, unsigned op,
                        struct width_arm arm, unsigned phase)
{
    const unsigned address = state >= X_STORE_HIT ? PEER_STORE : DMEM;
    const unsigned first = state == X_STORE_ALT ? SRX_LINE_ALT : SRF_LINE;
    volatile uint32_t *const words = word(address) - 2;
    for (unsigned i = 0; i < 6; ++i)
        words[i] = initial_word(i);
    LIVE = (struct live){.origin = p->origin, .phase = phase, .sink = address, .first = first,
        .prime = {PEER, RAM + 16}, .cache_hit = state != X_MISS};
    ((void (*)(struct live *))SRV_CODE)(&LIVE);

    const unsigned index = p->count++;
    struct row *const r = &p->rows[index];
    *r = (struct row){.sink = state, .gap = gap, .first = op, .write = arm.write,
        .witness = arm.witness, .phase = phase};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->words, LIVE.words, sizeof r->words);
    memcpy(r->seeds, LIVE.seeds, sizeof r->seeds);
    const uint32_t code_tag = ((SRW_CODE & 0x1ffff000u) >> 4) | 0x80;
    for (unsigned i = 0; i < SRW_TAG_LINES; ++i)
        if ((LIVE.tags[i] & 0x0fffff80u) != code_tag)
            r->bad_tags |= 1u << i;
    for (unsigned i = 0; i < 6; ++i)
        r->settled[i] = words[i];
    p->data[index] = LIVE.victim.data;
    r->flags = width_check(p, r, &p->data[index]);
    p->flags |= r->flags;
}

static void width_sweep(struct packet *p, unsigned bytes)
{
    const bool reverse = p->profile == WIDTH_REVERSE;
    for (unsigned s = 0; s < X_STATES; ++s) {
        const unsigned state = ordered(s, X_STATES, reverse);
        const bool store = state >= X_STORE_HIT;
        const unsigned gaps = store ? 2 : sizeof width_gaps;
        const unsigned reads = store ? 2 : X_READS;
        const struct width_arm *const arms = store ? width_store_arms : width_arms;
        const unsigned count = store ? WIDTH_STORE_ARMS : WIDTH_ARMS;
        for (unsigned g = 0; g < gaps; ++g)
            for (unsigned f = 0; f < reads; ++f)
                for (unsigned a = 0; a < count; ++a) {
                    const unsigned gap = width_gaps[ordered(g, gaps, reverse)];
                    const unsigned op = ordered(f, reads, reverse);
                    const struct width_arm arm = arms[ordered(a, count, reverse)];
                    if (gap == 2 && arm.witness == ADJACENT)
                        continue;
                    width_install(gap, op, arm, bytes);
                    for (unsigned phase = 0; phase < PHASES; ++phase)
                        width_visit(p, state, gap, op, arm, ordered(phase, PHASES, reverse));
                }
    }
}

static int width_reference(const struct row *r, unsigned phase)
{
    struct row base = *r;
    base.first = ALU;
    base.phase = phase;
    base.sink = r->sink >= X_STORE_HIT ? TO_RAM : TO_DMEM;
    return port_expected(&base);
}

static void width_score(struct accu_result *result, struct packet *p)
{
    for (unsigned i = 0; i < p->count;) {
        const struct row *const group = &p->rows[i];
        const struct row *controls[WRITES][WITNESSES][PHASES] = {0};
        const struct row *isolated[X_READS][PHASES] = {0};
        unsigned end = i;
        do {
            const struct row *const r = &p->rows[end++];
            if (r->first == X_ALU)
                controls[r->write][r->witness][r->phase] = r;
            if (r->witness == ISOLATED)
                isolated[r->first][r->phase] = r;
        } while (end < p->count && p->rows[end].sink == group->sink && p->rows[end].gap == group->gap);

        while (i < end) {
            const struct row *const r = &p->rows[i++];
            const bool miss = r->sink == X_MISS && r->first != X_ALU;
            const unsigned first_phase = (r->phase + SRW_STORE_SLOT - r->gap - 1) % 3;
            const int first_expected = miss ? read_penalty(FILL_FIRST, first_phase) : 0;
            const int hold = miss && r->witness ? (r->write ? 3 : 2) : 0;
            const int remaining = hold > (int)r->gap ? hold - (int)r->gap : 0;
            const unsigned issue_phase = (r->phase + first_expected + remaining) % PHASES;
            const int expected = width_reference(r, issue_phase) + first_expected + remaining;
            accu_timing_check(result, clocks(r), expected, expected);
            if (r->first == X_ALU || r->witness == ISOLATED)
                continue;

            const struct row *const quiet = isolated[X_ALU][r->phase];
            const struct row *const alone = isolated[r->first][r->phase];
            const int first = alone ? clocks(alone) - clocks(quiet) : 0;
            const int shift = first + remaining;
            const unsigned phase = ((int)r->phase + shift % PHASES + PHASES) % PHASES;
            const struct row *const control = controls[r->write][r->witness][phase];
            const struct row *const pair[] = {control, r};
            const struct row *const quartet[] = {quiet, alone, control, r};
            const bool matched_window = alone ? matched(quartet, (int[]){shift, shift, 0, shift}, 4)
                                             : matched(pair, (int[]){0, shift}, 2);
            if (!matched_window) {
                p->flags |= BAD_MATCH;
                continue;
            }
            accu_timing_check(result, clocks(r) - clocks(control) - first, remaining, remaining);
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}
