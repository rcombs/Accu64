/* The CSW1 isolated SW at the same PC, after a controlled page prime. */
enum {
    CSP_MAGIC = 0x43535031, /* CSP1 */
    CSP_FORWARD = ACCU_RECIPROCAL_FORWARD, CSP_REVERSE = ACCU_RECIPROCAL_REVERSE,
    CSP_COMPACT = ACCU_RECIPROCAL_COMPACT,
    CSP_DEMAND_READ = 0, CSP_OTHER_READ, CSP_OTHER_WRITE, CSP_PRIMERS,
    CSP_HIT = 0, CSP_CLEAN, CSP_DIRTY_STATE, CSP_STATES,
    CSP_CELLS = CSP_PRIMERS * PHASES * CSP_STATES,
    CSP_PACKET_OFFSET = 0x8000,
    CSP_BANK = 0x10000, CSP_REFRESH = 0x20000, CSP_BAD_MATCH = 64,
};

struct page_live {
    struct live csw;
    uint32_t resident, incoming, write, dirty, remote_seen, drain, complete;
};
struct page_row {
    uint32_t visit, primer, phase, state, flags, cycles, complete;
    uint32_t stamp[6], ordered, edge[2], ri[2], witness[2], drain, control;
    uint32_t tags[2], i_tags[4], before[2], after[2];
};
struct page_packet {
    uint32_t magic, version, profile, expected, complete, flags, elapsed, origin;
    uint32_t code, body, target, donor, prime[3], busy[2];
    struct page_row rows[VISITS * CSP_CELLS];
};

#define PAGE_LIVE (*(struct page_live *)ACCU_SCRATCH(clean_sw_live))
#define PAGE_PACKET (*(struct page_packet *)(ACCU_SCRATCH(probe_packet) + CSP_PACKET_OFFSET))
enum { CSP_WORDS = CSW_LINE_BYTES / sizeof(uint32_t) };
_Static_assert(offsetof(struct page_live, resident) == CSP_RESIDENT &&
               offsetof(struct page_live, complete) == CSP_COMPLETE &&
               CSW_LIVE + sizeof PAGE_LIVE < ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET &&
               sizeof PACKET <= CSP_PACKET_OFFSET &&
               CSP_PACKET_OFFSET + sizeof PAGE_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct page_packet, rows) == 68 && sizeof(struct page_row) == 128,
               "CSP1 live state and capture");
_Static_assert(!((CSW_DEMAND ^ CSP_DONOR) & D_INDEX) &&
               ((CSW_DEMAND ^ CSP_DONOR) >> 20) != 0 &&
               ((CSW_DEMAND ^ CSP_OTHER) >> 20) == 0 &&
               ((CSW_DEMAND ^ CSP_OTHER) >> 11) != 0 &&
               ((CSP_DONOR ^ CSP_DONOR_PRIME) >> 11) == 0 &&
               CSP_DONOR_PRIME + CSW_LINE_BYTES < ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES &&
               CSP_DONOR - CSW_LINE_BYTES >= ACCU_SCRATCH_BASE &&
               CSP_OTHER + CSW_LINE_BYTES <=
                   ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET + ACCU_cop1_cache_window_BYTES,
               "CSP1 same-index remote donor and fixed 2 KiB pages");

extern const uint32_t csp_image[];

static void csp_seed(void)
{
    volatile uint32_t *const target = UncachedAddr((void *)CSW_DEMAND);
    volatile uint32_t *const donor = UncachedAddr((void *)CSP_DONOR);
    const unsigned guard_bytes = 3 * CSW_LINE_BYTES;
    data_cache_hit_writeback_invalidate((void *)(CSW_DEMAND - CSW_LINE_BYTES), guard_bytes);
    data_cache_hit_writeback_invalidate((void *)(CSP_DONOR - CSW_LINE_BYTES), guard_bytes);
    for (int i = -CSP_WORDS; i < 2 * CSP_WORDS; ++i) {
        target[i] = seed(i);
        donor[i] = ~seed(i);
    }
    target[CSW_PRIME / 4] = CSW_PRIME_WORD;
    *(volatile uint32_t *)UncachedAddr((void *)CSP_DONOR_PRIME) = CSP_DONOR_WORD;
    *(volatile uint32_t *)UncachedAddr((void *)CSP_OTHER) = CSP_OTHER_WORD;
    __asm__ volatile("sync" ::: "memory");
}

static void csp_backing(struct page_row *r)
{
    const volatile uint32_t *const target = UncachedAddr((void *)CSW_DEMAND);
    const volatile uint32_t *const donor = UncachedAddr((void *)CSP_DONOR);
    const uint32_t donor_word = r->state == CSP_DIRTY_STATE ? CSP_DIRTY_WORD : ~seed(0);
    r->before[0] = target[0];
    r->before[1] = donor[0];
    if (r->before[0] != seed(0) || r->before[1] != donor_word)
        r->flags |= BAD_BACKING;

    data_cache_hit_writeback_invalidate((void *)CSW_DEMAND, CSW_LINE_BYTES);
    data_cache_hit_writeback_invalidate((void *)CSP_DONOR, CSW_LINE_BYTES);
    r->after[0] = target[0];
    r->after[1] = donor[0];
    for (int i = -CSP_WORDS; i < 2 * CSP_WORDS; ++i)
        if (target[i] != (i ? seed(i) : 0) || donor[i] != (i ? ~seed(i) : donor_word))
            r->flags |= BAD_BACKING;

    const uint32_t other = *(const volatile uint32_t *)UncachedAddr((void *)CSP_OTHER);
    if (target[CSW_PRIME / 4] != CSW_PRIME_WORD ||
        *(const volatile uint32_t *)UncachedAddr((void *)CSP_DONOR_PRIME) != CSP_DONOR_WORD ||
        other != (r->primer == CSP_OTHER_WRITE ? CSP_WRITE_WORD : CSP_OTHER_WORD))
        r->flags |= BAD_BACKING;
}

static void csp_measure(struct page_row *r, uint32_t origin)
{
    csp_seed();
    PAGE_LIVE.resident = r->state == CSP_HIT ? CSW_DEMAND : CSP_DONOR;
    PAGE_LIVE.incoming = (r->primer == CSP_DEMAND_READ ? CSW_DEMAND + CSW_PRIME : CSP_OTHER) | 0x20000000u;
    PAGE_LIVE.write = r->primer == CSP_OTHER_WRITE;
    PAGE_LIVE.dirty = r->state == CSP_DIRTY_STATE;
    PAGE_LIVE.complete = 0;
    ((void (*)(const uint32_t *, struct page_live *, unsigned, unsigned))CSW_CODE)
        ((void *)CSW_DEMAND, &PAGE_LIVE, origin, r->phase);
    r->complete = PAGE_LIVE.complete;
    if (!r->complete) {
        r->flags = BAD_EDGE;
        data_cache_hit_writeback_invalidate((void *)PAGE_LIVE.resident, CSW_LINE_BYTES);
        return;
    }

    const struct live *const l = &PAGE_LIVE.csw;
    memcpy(r->stamp, l->stamp, sizeof r->stamp);
    memcpy(r->edge, l->edge, sizeof r->edge);
    memcpy(r->ri, l->ri, sizeof r->ri);
    r->ordered = l->ordered;
    r->witness[0] = PAGE_LIVE.remote_seen;
    r->witness[1] = l->prime;
    r->drain = PAGE_LIVE.drain;
    r->control = l->control;
    r->tags[0] = l->pre[0];
    r->tags[1] = l->post[0];

    const uint32_t half = r->stamp[1] - r->stamp[0] - 1;
    const unsigned realized = 2 * ((r->stamp[2] - origin) % 3) + half;
    if (!accu_count_phase_cycles(r->stamp, &r->cycles) || realized != r->phase ||
        r->ordered - r->stamp[5] > 64)
        r->flags |= BAD_PHASE;
    if (r->edge[1] - r->edge[0] > 96 || r->stamp[2] - r->edge[1] < CSP_AGE ||
        r->ordered - r->edge[0] > CSP_LAST_AGE || r->drain - r->edge[1] > 192 ||
        r->stamp[2] - r->drain < 128)
        r->flags |= BAD_EDGE;
    if (r->control || (r->ri[0] & (CSP_REFRESH | CSP_BANK)) != (CSP_REFRESH | CSP_BANK) ||
        r->ri[0] != r->ri[1])
        r->flags |= BAD_DEVICE;

    if (!tagged(r->tags[0], PAGE_LIVE.resident, 0xc0) || !tagged(r->tags[1], CSW_DEMAND, 0xc0))
        r->flags |= BAD_TAG;
    for (unsigned i = 0; i < CSW_I_LINES; ++i) {
        const uintptr_t address = CSW_CODE + (CSW_OPEN & -32) + i * 32;
        if (!tagged(l->i_pre[i], address, 0x80) || !tagged(l->i_post[i], address, 0x80))
            r->flags |= BAD_TAG;
    }
    const unsigned close = ((CSW_BODY + 4) - (CSW_OPEN & -32)) / 32;
    r->i_tags[0] = l->i_pre[0];
    r->i_tags[1] = l->i_post[0];
    r->i_tags[2] = l->i_pre[close];
    r->i_tags[3] = l->i_post[close];

    const uint32_t incoming = r->primer == CSP_DEMAND_READ ? CSW_PRIME_WORD :
                              r->primer == CSP_OTHER_READ ? CSP_OTHER_WORD : CSP_WRITE_WORD;
    if (r->witness[0] != CSP_DONOR_WORD || r->witness[1] != incoming)
        r->flags |= BAD_BACKING;
    csp_backing(r);
}

static void csp_grade(struct accu_result *result, struct page_packet *p, unsigned visits, unsigned phases)
{
    /* VR4300 UM §§4.6.6–7, 11.3.2: the replacement refill gates store
       return. Resolve its CPU-clock rounding directly for each prime. */
    static const uint8_t miss[CSP_PRIMERS][3] = {{40, 40, 41}, {47, 48, 48}, {50, 51, 51}};
    const unsigned cells = CSP_PRIMERS * phases * CSP_STATES;
    for (unsigned visit = 0; visit < visits; ++visit) {
        const bool reverse = (visit != 0) != (p->profile == CSP_REVERSE);
        for (unsigned phase = 0; phase < phases; ++phase) {
            int32_t excess[CSP_PRIMERS][CSP_STATES];
            uint32_t lo = 0, hi = UINT32_MAX;
            for (unsigned primer = 0; primer < CSP_PRIMERS; ++primer) {
                const unsigned first = (primer * phases + phase) * CSP_STATES;
                const unsigned hit_cell = reverse ? cells - 1 - first : first;
                const int32_t hit = p->rows[visit * cells + hit_cell].cycles;
                for (unsigned state = 0; state < CSP_STATES; ++state) {
                    const unsigned cell = reverse ? hit_cell - state : hit_cell + state;
                    const struct page_row *const r = &p->rows[visit * cells + cell];
                    const uint32_t young = r->stamp[2] - r->edge[1];
                    const uint32_t old = r->stamp[2] - r->edge[0];
                    lo = young > lo ? young : lo;
                    hi = old < hi ? old : hi;
                    const int32_t expected = state == CSP_HIT ? 3 : miss[primer][phase % 3];
                    accu_timing_check(result, r->cycles, expected, expected);
                    excess[primer][state] = (int32_t)r->cycles - hit;
                    accu_timing_check(result, excess[primer][state], expected - 3, expected - 3);
                }
            }
            if (lo > hi)
                p->flags |= CSP_BAD_MATCH;
            for (unsigned primer = CSP_OTHER_READ; primer < CSP_PRIMERS; ++primer)
                for (unsigned state = CSP_CLEAN; state < CSP_STATES; ++state) {
                    const int32_t expected = miss[primer][phase % 3] - miss[CSP_DEMAND_READ][phase % 3];
                    const int32_t turn = excess[primer][state] - excess[CSP_DEMAND_READ][state];
                    accu_timing_check(result, turn, expected, expected);
                }
        }
    }
}

static void csp_run(struct accu_result *result, unsigned profile, uint32_t origin, bool prepared)
{
    struct page_packet *const p = &PAGE_PACKET;
    const unsigned visits = profile == CSP_COMPACT ? 1 : VISITS;
    const unsigned phases = profile == CSP_COMPACT ? 3 : PHASES;
    const unsigned cells = CSP_PRIMERS * phases * CSP_STATES;
    memset(p, 0, offsetof(struct page_packet, rows));
    p->elapsed = TICKS_READ();
    p->magic = CSP_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = visits * cells;
    p->origin = origin;
    p->code = CSW_CODE;
    p->body = CSW_CODE + CSW_BODY;
    p->target = CSW_DEMAND;
    p->donor = CSP_DONOR;
    p->prime[0] = CSW_DEMAND + CSW_PRIME;
    p->prime[1] = CSP_OTHER;
    p->prime[2] = CSP_DONOR_PRIME;
    p->busy[0] = accu_refresh_devices_busy();
    if (!prepared || vi[0] || p->busy[0]) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code((void *)CSW_CODE, csp_image, CSW_CODE_BYTES);
        install(SINGLE);
        for (unsigned visit = 0; visit < visits; ++visit)
            for (unsigned i = 0; i < cells; ++i) {
                const unsigned cell = ((visit != 0) != (profile == CSP_REVERSE)) ? cells - 1 - i : i;
                struct page_row row = {.visit = visit, .state = cell % CSP_STATES,
                                       .phase = cell / CSP_STATES % phases, .primer = cell / (phases * CSP_STATES)};
                csp_measure(&row, origin);
                p->flags |= row.flags;
                p->rows[p->complete++] = row;
            }
        p->busy[1] = accu_refresh_devices_busy();
        if (p->busy[1])
            p->flags |= BAD_DEVICE;
    }
    if (!p->flags)
        csp_grade(result, p, visits, phases);
    if (p->flags)
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - p->elapsed;
    if (accu_test_argument())
        accu_probe_capture(ID, p, offsetof(struct page_packet, rows) + p->complete * sizeof(struct page_row));
}
