enum {
    PUB_DRY_128, PUB_DRY_256, PUB_DMA_128, PUB_DMA_256, PUB_OTHER_PAGE, PUB_SHAPES,
    PUB_DRAM = 0, PUB_MEM, PUB_BUSY, PUB_LEN, PUB_FIRST, PUB_LAST, PUB_CUT, PUB_TAPS,
    PUB_STATUS = PUB_TAPS, PUB_IMEM,
    PUB_PHASES = 6, PUB_MAX_BYTES = 256, PUB_GUARDS = 16, PUB_MAX_GAP = 160,
    PUB_IMEM_ADDR = 0xa4001200, PUB_IMEM_WORDS = 1 + 2 * PUB_GUARDS / 4,
};
static const uint8_t pub_gaps[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 24, 32, 40, 64, 96, PUB_MAX_GAP,
};
static const uint8_t pub_long_gaps[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21, 22, 23, 24, 64, 96,
};
static const uint8_t pub_dry_gaps[] = {1, 16, 64};
static const uint8_t pub_other_gaps[] = {1, 2, 16};
struct pub_grid { const uint8_t *gap; unsigned count; };
static const struct pub_grid pub_grid[PUB_SHAPES] = {
    {pub_dry_gaps, sizeof pub_dry_gaps}, {pub_dry_gaps, sizeof pub_dry_gaps},
    {pub_gaps, sizeof pub_gaps}, {pub_long_gaps, sizeof pub_long_gaps},
    {pub_other_gaps, sizeof pub_other_gaps},
};
/* RSP Programmer's Guide, DMA Wait. Compare the two CPU-visible
   busy values with DMEM and untouched IMEM using separate replays.
   The 128-byte dry cohort also covers every displaced-primer cut. */
static const uint8_t release_dry_128[] = {
    1, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, PUB_MAX_GAP,
};
static const uint8_t release_128[] = {1, 43, 44, 45, 46, 47, 48, 49, 50, 51, PUB_MAX_GAP};
static const uint8_t release_256[] = {1, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, PUB_MAX_GAP};
static const uint8_t release_other[] = {1, 49, 50, 51, 52, 53, 54, 55, 56, PUB_MAX_GAP};
static const uint8_t release_taps[] = {PUB_BUSY, PUB_STATUS, PUB_FIRST, PUB_LAST, PUB_IMEM, PUB_CUT};
static const struct pub_grid release_grid[PUB_SHAPES] = {
    {release_dry_128, sizeof release_dry_128}, {release_256, sizeof release_256},
    {release_128, sizeof release_128}, {release_256, sizeof release_256},
    {release_other, sizeof release_other},
};
enum {
    PUB_ROWS = PUB_PHASES * PUB_TAPS * (sizeof pub_gaps + sizeof pub_long_gaps +
                                       2 * sizeof pub_dry_gaps + sizeof pub_other_gaps),
    RELEASE_ROWS = PUB_PHASES * sizeof release_taps * (sizeof release_dry_128 + sizeof release_128 +
                                                      2 * sizeof release_256 + sizeof release_other),
    ACCU_dvr_pub_source_OFFSET = ACCU_dvr_source_OFFSET,
    ACCU_dvr_pub_source_BYTES = PUB_MAX_BYTES + 2 * PUB_GUARDS,
    ACCU_dvr_pub_prime_OFFSET = ACCU_dvr_pub_source_OFFSET + PUB_GUARDS + 0x800,
    ACCU_dvr_pub_prime_BYTES = 16,
    PUB_OTHER_SOURCE = DVR_SOURCE + 0x800,
};
ACCU_SCRATCH_CHECK(dvr_pub_source, ACCU_dvr_pub_source_BYTES, 16);
ACCU_SCRATCH_CHECK(dvr_pub_prime, ACCU_dvr_pub_prime_BYTES, 16);
ACCU_SCRATCH_BEFORE(dvr_pub_source, dvr_pub_prime);
ACCU_SCRATCH_BEFORE(dvr_pub_prime, probe_packet);

struct pub_plan { uint32_t target, origin, phase, len, prime; };
struct pub_trace {
    uint32_t edge[2], ri, gate[3], offer[2], close[3], value, prime;
};
struct pub_row {
    uint32_t shape, gap, phase, tap, flags;
    struct pub_trace trace;
    uint32_t issue, read_clocks, before_len, end_status, end_dram, end_mem, end_len, end_ri;
    uint32_t before_dram, before_mem;
};
struct pub_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, read_pc, source, local, other_source, gate_pc, max_bytes, reserved;
    struct bus before, after;
    struct pub_row row[PUB_ROWS];
};
#define PUB_PACKET (*(volatile struct pub_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
_Static_assert(sizeof PUB_PACKET <= ACCU_probe_packet_BYTES && offsetof(struct pub_packet, row) == 128 &&
               RELEASE_ROWS <= PUB_ROWS &&
               sizeof(struct pub_row) == 112 && sizeof(struct pub_trace) == 52 &&
               offsetof(struct pub_trace, gate) == DVR_PUB_GATE &&
               offsetof(struct pub_trace, offer) == DVR_PUB_OFFER &&
               offsetof(struct pub_trace, close) == DVR_PUB_CLOSE &&
               offsetof(struct pub_trace, prime) == DVR_PUB_PRIME &&
               offsetof(struct pub_plan, prime) == DVR_PUB_PLAN_PRIME &&
               DVR_DEST + PUB_MAX_BYTES + PUB_GUARDS <= 0x1000, "DVR1 SP publication layout");

extern const uint32_t dvr_pub_image[], dvr_pub_gate[], dvr_pub_read[], dvr_pub_end[];
typedef void pub_worker(volatile struct pub_trace *, const struct pub_plan *);
static volatile uint32_t *const pub_imem = (void *)PUB_IMEM_ADDR;

static unsigned pub_length(unsigned shape)
{
    return shape == PUB_DRY_256 || shape == PUB_DMA_256 ? PUB_MAX_BYTES : DVR_DMA_BYTES;
}

static uint32_t pub_target(unsigned tap, unsigned length)
{
    static const uint32_t targets[] = {0xa4040004, 0xa4040000, 0xa4040018, 0xa4040008, 0xa4000000 + DVR_DEST};
    if (tap == PUB_STATUS)
        return 0xa4040010;
    if (tap == PUB_IMEM)
        return PUB_IMEM_ADDR;
    return tap < PUB_LAST ? targets[tap] : 0xa4000000 + DVR_DEST + length - 4;
}

static void pub_install(uint32_t *image, size_t bytes, bool dma, unsigned gap, unsigned tap)
{
    memcpy(image, dvr_pub_image, bytes);
    const size_t read = dvr_pub_read - dvr_pub_image;
    const size_t offer = read - gap;
    image[offer - 4] = 0x40084800; /* mfc0 t0, Count */
    image[offer - 1] = 0x40094800; /* mfc0 t1, Count */
    if (dma)
        image[offer] = 0xaeb40008; /* sw s4, SP_RD_LEN(s5) */
    if (tap == PUB_CUT) {
        image[read] = 0x40024800; /* mfc0 v0, Count */
        image[read + 1] = 0;     /* No load use in the issue-only replay. */
    }
    accu_install_code(ACCU_SCRATCH(dvr_code), image, bytes);
}

static unsigned pub_emit_phase(const volatile struct pub_trace *t, uint32_t origin)
{
    return 2 * ((t->gate[2] - origin) % 3) + (t->gate[1] - t->gate[0] - 1);
}

static bool pub_stamp_times(const volatile struct pub_trace *t, int32_t *offer, int32_t *close)
{
    const volatile uint32_t *const gate = t->gate;
    const uint32_t gate_half = gate[1] - gate[0] - 1;
    const uint32_t offer_half = 2 - (t->offer[1] - t->offer[0]);
    const uint32_t close_half = t->close[1] - t->close[0] - 1;
    if (gate_half > 1 || offer_half > 1 || close_half > 1 ||
        gate[2] - gate[0] != 4 || t->close[2] - t->close[0] != 3 ||
        t->offer[1] - gate[2] > 128 || t->close[0] - gate[2] > 1024)
        return false;
    *offer = 2 * (t->offer[1] - gate[2]) + offer_half - gate_half + 1;
    *close = 2 * (t->close[0] - gate[2]) + close_half - gate_half;
    return true;
}

static void pub_observation(volatile struct pub_row *r, unsigned length)
{
    const bool dma = r->shape >= PUB_DMA_128;
    const uint32_t value = r->trace.value;
    const uint32_t end = dma ? length : 0;
    switch (r->tap) {
    case PUB_DRAM:
        if (dma ? value < DVR_SOURCE || value > DVR_SOURCE + end || (value & 7) : value != r->before_dram)
            r->flags |= BAD_BACKING;
        break;
    case PUB_MEM:
        if (dma ? value < DVR_DEST || value > DVR_DEST + end || (value & 7) : value != r->before_mem)
            r->flags |= BAD_BACKING;
        break;
    case PUB_BUSY:
        if (value > (unsigned)dma)
            r->flags |= BAD_BACKING;
        break;
    case PUB_STATUS:
        if (value != r->end_status && (!dma || value != (r->end_status | SP_STATUS_DMA_BUSY)))
            r->flags |= BAD_BACKING;
        break;
    case PUB_IMEM:
        if (value != seed(PUB_IMEM_ADDR))
            r->flags |= BAD_BACKING;
        break;
    case PUB_LEN:
        if (dma ? value > 0xff8 || (value & 7) : value != r->before_len)
            r->flags |= BAD_BACKING;
        break;
    case PUB_FIRST:
    case PUB_LAST: {
        const unsigned offset = r->tap == PUB_FIRST ? 0 : length - 4;
        if (value != (DVR_SENTINEL ^ (offset / 4)) && (!dma || value != seed(DVR_SOURCE + offset)))
            r->flags |= BAD_BACKING;
        break;
    }
    }
}

static void pub_measure(volatile struct pub_packet *p, unsigned shape, unsigned gap, unsigned phase,
                        unsigned tap, uint32_t *image, size_t bytes)
{
    const bool dma = shape >= PUB_DMA_128;
    const unsigned length = pub_length(shape);
    const unsigned gate_to_read = dvr_pub_read - dvr_pub_gate;
    const uint32_t prime = shape == PUB_OTHER_PAGE ? PUB_OTHER_SOURCE : DVR_SOURCE;
    const struct pub_plan plan = {pub_target(tap, length), p->origin, (phase + 6 - gate_to_read % 6) % 6,
                                  length - 1, 0xa0000000 | prime};
    volatile struct pub_row *const r = &p->row[p->count++];
    *r = (struct pub_row){.shape = shape, .gap = gap, .phase = phase, .tap = tap};
    volatile uint32_t *const guarded = dvr_dmem - PUB_GUARDS / 4;
    for (unsigned i = 0; i < (PUB_MAX_BYTES + 2 * PUB_GUARDS) / 4; ++i)
        guarded[i] = DVR_SENTINEL ^ (i - PUB_GUARDS / 4);
    dvr_sp[0] = DVR_DEST;
    dvr_sp[1] = DVR_SOURCE;
    /* The programming writes select the next descriptor. Idle reads
       still expose the previous working cursor if no DMA is started. */
    r->before_dram = dvr_sp[1];
    r->before_mem = dvr_sp[0];
    r->before_len = dvr_sp[2];
    pub_install(image, bytes, dma, gap, tap);
    ((pub_worker *)ACCU_SCRATCH(dvr_code))(&r->trace, &plan);

    const volatile struct pub_trace *const t = &r->trace;
    int32_t offer, close;
    if (!pub_stamp_times(t, &offer, &close) ||
        pub_emit_phase(t, p->origin) != plan.phase || offer != (int32_t)(gate_to_read - gap) ||
        t->edge[1] - t->edge[0] > 80 || t->gate[2] - t->edge[1] < 384 || t->gate[2] - t->edge[1] > 512 ||
        !(t->ri & BANK) || ((t->ri ^ p->before.ri) & ~BANK) || t->prime != seed(prime))
        r->flags |= BAD_PHASE;
    uint32_t drain[2];
    if (!dvr_drain(&r->end_status, drain)) {
        r->flags |= BAD_SETUP;
        p->flags |= r->flags;
        return;
    }
    r->end_dram = dvr_sp[1];
    r->end_mem = dvr_sp[0];
    r->end_len = dvr_sp[2];
    r->end_ri = *ri;
    const unsigned transferred = dma ? length : 0;
    if (!(r->end_status & 1) || dvr_sp[5] || dvr_sp[6] || r->end_ri != t->ri ||
        r->end_dram != (dma ? DVR_SOURCE + transferred : r->before_dram) ||
        r->end_mem != (dma ? DVR_DEST + transferred : r->before_mem) ||
        r->end_len != (dma ? 0xff8u : r->before_len))
        r->flags |= BAD_BACKING;
    if (p->version == 6) {
        if (r->end_status != p->reserved)
            r->flags |= BAD_BACKING;
        for (unsigned i = 0; i < PUB_IMEM_WORDS; ++i)
            if ((pub_imem - PUB_GUARDS / 4)[i] != seed(PUB_IMEM_ADDR - PUB_GUARDS + 4 * i))
                r->flags |= BAD_BACKING;
    }
    for (unsigned i = 0; i < (PUB_MAX_BYTES + 2 * PUB_GUARDS) / 4; ++i) {
        const unsigned offset = 4 * i - PUB_GUARDS;
        const uint32_t sentinel = DVR_SENTINEL ^ (i - PUB_GUARDS / 4);
        if (guarded[i] != (offset < transferred ? seed(DVR_SOURCE + offset) : sentinel))
            r->flags |= BAD_BACKING;
    }
    pub_observation(r, length);
    p->flags |= r->flags;
}

static bool pub_second_parcel(const volatile struct pub_row *r)
{
    return r->shape == PUB_DMA_256 && (r->gap >= 23 || (r->gap == 22 && r->phase % 3 == 1));
}

static uint32_t pub_expected_value(const volatile struct pub_row *r, bool release)
{
    const bool dry = r->shape < PUB_DMA_128;
    const unsigned length = pub_length(r->shape);
    const unsigned cursor = pub_second_parcel(r) ? PUB_MAX_BYTES : DVR_DMA_BYTES;
    switch (r->tap) {
    case PUB_DRAM:
        return dry ? r->before_dram : DVR_SOURCE + cursor;
    case PUB_MEM:
        return dry ? r->before_mem : DVR_DEST + cursor;
    case PUB_BUSY:
    case PUB_STATUS:
        if (release) {
            /* CPU taps see terminal BUSY release at the same cuts where
               DMEM and untouched IMEM regain the dry read span. */
            static const uint8_t release_gap[][3] = {{45, 45, 46}, {74, 73, 74}, {53, 52, 53}};
            const bool busy = !dry && r->gap < release_gap[r->shape - PUB_DMA_128][r->phase % 3];
            return r->tap == PUB_BUSY ? busy : r->end_status | (busy ? SP_STATUS_DMA_BUSY : 0);
        }
        return !dry && r->gap <= (length == DVR_DMA_BYTES ? 40u : 64u);
    case PUB_IMEM:
        return seed(PUB_IMEM_ADDR);
    case PUB_LEN:
        if (dry)
            return r->before_len;
        return cursor == length ? 0xff8u : 0x78u;
    default: {
        const unsigned offset = r->tap == PUB_FIRST ? 0 : length - 4;
        return dry ? DVR_SENTINEL ^ (offset / 4) : seed(DVR_SOURCE + offset);
    }
    }
}

static int32_t pub_expected_clocks(const volatile struct pub_row *r)
{
    const unsigned phase = r->phase % 3;
    const int32_t gap = r->gap;
    const unsigned offer_phase = (phase + 3 - gap % 3) % 3;
    const bool local = r->tap == PUB_FIRST || r->tap == PUB_LAST || r->tap == PUB_IMEM;
    const int32_t idle = 24 + (phase == 1) + 6 * local;
    if (r->shape < PUB_DMA_128)
        return idle;
    if (!local) {
        static const uint8_t overlap[][3] = {
            {27, 28, 27}, {27, 28, 27}, {29, 29, 27}, {29, 28, 28},
            {27, 28, 27}, {26, 26, 27}, {26, 25, 25},
        };
        if (gap <= 6)
            return 33 + (offer_phase != 0) - gap;
        if (gap <= 13)
            return overlap[gap - 7][phase];
        return idle + 3 * (gap <= 24 && pub_second_parcel(r));
    }

    /* DMEM return follows the offer-relative delivery schedule until
       it reaches the idle load floor. Three intermediate gaps have
       their own phase-dependent return clocks. */
    static const uint8_t delivery[][2][3] = {
        {{77, 77, 78}, {75, 76, 76}},
        {{105, 106, 106}, {104, 104, 105}},
        {{84, 85, 85}, {83, 83, 84}},
    };
    static const uint8_t overlap[][3][3] = {
        {{71, 71, 70}, {71, 71, 70}, {66, 67, 70}},
        {{99, 100, 99}, {99, 100, 99}, {95, 95, 99}},
    };
    const unsigned shape = r->shape - PUB_DMA_128;
    if (shape < 2 && gap >= 7 && gap <= 9)
        return overlap[shape][gap - 7][phase];
    const int32_t blocked = delivery[shape][gap > 6][offer_phase] - gap;
    return blocked > idle ? blocked : idle;
}

static void pub_score(struct accu_result *result, volatile struct pub_packet *p)
{
    struct { uint16_t lo, hi; } ages[PUB_PHASES][PUB_MAX_GAP + 1] = {0};
    const bool release = p->version == 6;
    const unsigned taps = release ? sizeof release_taps : PUB_TAPS;
    const bool reverse = p->profile == DVR_PUBLICATION_REVERSE || p->profile == DVR_RELEASE_REVERSE;
    accu_exact(result, 0, 0);
    for (unsigned i = 0; i < p->count; i += taps) {
        volatile struct pub_row *const group = &p->row[i];
        const volatile struct pub_row *const cut = &group[reverse ? 0 : taps - 1];
        int32_t offer, close;
        if (!pub_stamp_times(&cut->trace, &offer, &close) || cut->trace.close[0] - cut->trace.value != 1) {
            p->flags |= BAD_PHASE;
            continue;
        }
        const int32_t issue = close - offer - 2;
        dvr_score_clocks(result, issue, cut->gap);
        for (unsigned j = 0; j < taps; ++j) {
            volatile struct pub_row *const r = &group[j];
            const volatile struct pub_trace *const t = &r->trace;
            const uint32_t youngest = t->gate[2] - t->edge[1], oldest = t->gate[2] - t->edge[0];
            if (youngest > ages[r->phase][r->gap].lo)
                ages[r->phase][r->gap].lo = youngest;
            if (!ages[r->phase][r->gap].hi || oldest < ages[r->phase][r->gap].hi)
                ages[r->phase][r->gap].hi = oldest;
            if (ages[r->phase][r->gap].lo > ages[r->phase][r->gap].hi ||
                t->ri != cut->trace.ri || !pub_stamp_times(t, &offer, &close)) {
                r->flags |= BAD_PHASE;
                p->flags |= BAD_PHASE;
                continue;
            }
            r->issue = issue;
            r->read_clocks = close - offer - issue;
            if (r->tap != PUB_CUT) {
                if (t->value != pub_expected_value(r, release)) {
                    r->flags |= BAD_BACKING;
                    p->flags |= BAD_BACKING;
                }
                const int32_t expected = pub_expected_clocks(r);
                if (r->read_clocks != (uint32_t)expected)
                    r->flags |= BAD_TIMING;
                dvr_score_clocks(result, r->read_clocks, expected);
            }
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
    else if (accu_outside(result))
        p->flags |= BAD_TIMING;
}

static void pub_capture(struct accu_result *result)
{
    volatile struct pub_packet *const p = &PUB_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        if (p->flags)
            accu_exact(result, p->flags, 0);
        else
            pub_score(result, p);
    }
    accu_probe_capture(MWB_ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct pub_packet, row) + p->count * sizeof *p->row);
}

static void dvr_publication_run(struct accu_result *result, unsigned profile)
{
    const bool release = profile == DVR_RELEASE_FORWARD || profile == DVR_RELEASE_REVERSE;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof PUB_PACKET);
    if (!accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    volatile struct pub_packet *const p = &PUB_PACKET;
    memset((void *)p, 0, offsetof(struct pub_packet, row));
    p->magic = DVR_MAGIC;
    p->version = release ? 6 : 5;
    p->stride = sizeof *p->row;
    p->profile = profile;
    p->expected = release ? RELEASE_ROWS : PUB_ROWS;
    p->elapsed = TICKS_READ();
    p->read_pc = HCM_CODE + DVR_DEMAND;
    p->source = DVR_SOURCE;
    p->local = DVR_DEST;
    p->other_source = PUB_OTHER_SOURCE;
    p->gate_pc = HCM_CODE + 4 * (dvr_pub_gate - dvr_pub_image);
    p->max_bytes = PUB_MAX_BYTES;
    accu_after_cleanup(pub_capture);

    uint32_t origin;
    const size_t bytes = 4 * (dvr_pub_end - dvr_pub_image);
    if (bytes > DVR_CODE_BYTES || !accu_guard_rcp_origin(&origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;
    p->before = snapshot();
    if (!quiet(&p->before)) {
        p->flags = BAD_SETUP;
        return;
    }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dvr_pub_source), ACCU_dvr_pub_source_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dvr_pub_prime), ACCU_dvr_pub_prime_BYTES);
    volatile uint32_t *const source = UncachedAddr(ACCU_SCRATCH(dvr_pub_source));
    volatile uint32_t *const other = UncachedAddr(ACCU_SCRATCH(dvr_pub_prime));
    for (unsigned i = 0; i < ACCU_dvr_pub_source_BYTES / 4; ++i)
        source[i] = seed(DVR_SOURCE - PUB_GUARDS + 4 * i);
    *other = seed(PUB_OTHER_SOURCE);

    if (release) {
        p->reserved = dvr_sp[4];
        for (unsigned i = 0; i < PUB_IMEM_WORDS; ++i)
            (pub_imem - PUB_GUARDS / 4)[i] = seed(PUB_IMEM_ADDR - PUB_GUARDS + 4 * i);
    }
    const bool reverse = profile == DVR_PUBLICATION_REVERSE || profile == DVR_RELEASE_REVERSE;
    const struct pub_grid *const grid = release ? release_grid : pub_grid;
    const unsigned taps = release ? sizeof release_taps : PUB_TAPS;
    uint32_t image[DVR_CODE_BYTES / sizeof(uint32_t)];
    for (unsigned i = 0; i < PUB_SHAPES && !(p->flags & BAD_SETUP); ++i) {
        const unsigned shape = reverse ? PUB_SHAPES - 1 - i : i;
        const unsigned rows = grid[shape].count * PUB_PHASES * taps;
        for (unsigned j = 0; j < rows && !(p->flags & BAD_SETUP); ++j) {
            const unsigned k = reverse ? rows - 1 - j : j;
            const unsigned tap = release ? release_taps[k % taps] : k % taps;
            pub_measure(p, shape, grid[shape].gap[k / (PUB_PHASES * taps)], k / taps % PUB_PHASES,
                        tap, image, bytes);
        }
    }
    p->after = snapshot();
    if (!quiet(&p->after) || ((p->before.ri ^ p->after.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < ACCU_dvr_pub_source_BYTES / 4; ++i)
        if (source[i] != seed(DVR_SOURCE - PUB_GUARDS + 4 * i))
            p->flags |= BAD_BACKING;
    if (*other != seed(PUB_OTHER_SOURCE))
        p->flags |= BAD_BACKING;
}

#undef PUB_PACKET
