#define ICL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.103.icache_far_sweep")))
#define ICL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.103.icache_far_sweep")))

enum {
    ICL_FAR = 1,
    ICL_SWEEP_FIRST = 2900, ICL_SWEEP_STEP = 6, ICL_SWEEP_COUNT = 14,
    ICL_SWEEP_ROWS = VISITS * ICL_MODES * (ICL_SWEEP_COUNT + 1) * PLACEMENTS,
    ICL_NEAR_FIRST = 2512, ICL_NEAR_STEP = 8, ICL_NEAR_AGES = 7,
    ICL_NEAR_PREFIX_7 = ICL_NEAR_AGES, ICL_NEAR_PREFIX_8, ICL_NEAR_LATE, ICL_NEAR_GATES,
    ICL_NEAR_PHASES = 6, ICL_NEAR_CELLS = ICL_NEAR_PHASES * ICL_NEAR_GATES,
    ICL_NEAR_ROWS = VISITS * ICL_MODES * ICL_NEAR_CELLS * PLACEMENTS,
    ICL_TAP_PROFILE = 7, ICL_COMPARE_PROFILE = 8,
    ICL_REFRESH_PROFILE = 9, ICL_PRIME_PROFILE = 10, ICL_REMOTE_PROFILE = 11,
    ICL_DIRTY_PROFILE = 12, ICL_REFRESH_ARMS = 6,
    ICL_SOURCE_LOCAL = 13, ICL_SOURCE_RELOCATED = 14, ICL_SOURCE_PACKET = 0x10000,
    ICL_TAP_GATES = 4, ICL_TAP_ARMS = 4, ICL_TAP_CELLS = ICL_NEAR_PHASES * ICL_TAP_GATES,
    ICL_TAP_ROWS = VISITS * ICL_MODES * ICL_TAP_CELLS * ICL_TAP_ARMS,
    ICL_SINGLE_LATE = 6, ICL_SINGLE_CELLS,
    ICL_MI_VI = 8, ICL_MI_MASK_ONLY_VI = 0x595,
    ICL_COMPARE_APERTURE = 6,
    ICL_REFRESH_SHAM = 0, ICL_REFRESH_WRITE = 1, ICL_REFRESH_PAUSE = 2,
    ICL_PRIME_SAME = 4, ICL_PRIME_NEXT = 8,
    ICL_PRIME_BANK = 16, ICL_PRIME_DEVICE = 32,
    ICL_DIRTY_BIT = 0x100u << ((ICL_DIRTY_SINK >> 20) & 7),
    ICL_DIRTY_WORD = 0xc13b5d2e,
    /* Round the 43–44 extra CPU clocks for a same-page A miss up
       to Count. Keep the other-page delay in the trace ablations. */
    ICL_SINGLE_DELAY = 22, ICL_SOURCE_DELAY = 25,
    ICL_PRIMED_SINGLE_PACKET = 15, ICL_PRIMED_COMPARE_PACKET = 16,
    ICL_ARRIVAL_PACKET = 22, ICL_ARRIVAL_ARMS = 12, ICL_ARRIVAL_CELLS = 26,
    ICL_FILL_PACKET = 27, ICL_FILL_CELLS = 8,
    ICL_EXIT_PACKET = 30, ICL_EXIT_CELLS = 4, ICL_EXIT_LEADS = 3, ICL_EXIT_PATHS = 4,
    ICL_IRQ_SPACING_LINES = 64,
    ICL_ARRIVAL_PAUSED_BIT = 1,
};

enum icl_fill_path {
    ICL_DEMAND_ORIGINAL, ICL_DEMAND_FIRST_COLD, ICL_DEMAND_FIRST_WARM,
    ICL_FILL_COLD, ICL_FILL_WARM, ICL_FILL_SHAM, ICL_FILL_PATHS,
};

enum icl_single_arm {
    ICL_HOT_HOT, ICL_COLD_HOT, ICL_HOT_COLD, ICL_COLD_COLD,
    ICL_ALIAS_HOT_A, ICL_ALIAS_HOT_B,
    ICL_DELAYED_HOT_COLD, ICL_DELAYED_ALIAS_HOT_A, ICL_SINGLE_ARMS
};

enum { ICL_SINGLE_ROWS = VISITS * ICL_MODES * ICL_SINGLE_CELLS * ICL_SINGLE_ARMS };
enum { ICL_ARRIVAL_ROWS = VISITS * ICL_MODES * ICL_ARRIVAL_CELLS * ICL_ARRIVAL_ARMS };
enum { ICL_FILL_ARMS = ICL_FILL_PATHS * ICL_NEAR_PHASES };
enum { ICL_FILL_ROWS = VISITS * ICL_MODES * ICL_FILL_CELLS * ICL_FILL_ARMS };
enum { ICL_EXIT_ARMS = ICL_EXIT_LEADS * ICL_EXIT_PATHS * ICL_NEAR_PHASES };
enum { ICL_EXIT_ROWS = VISITS * ICL_MODES * ICL_EXIT_CELLS * ICL_EXIT_ARMS };
enum { ICL_REFRESH_ROWS = VISITS * ICL_MODES * ICL_SINGLE_CELLS * ICL_REFRESH_ARMS };

_Static_assert((unsigned)ICL_SWEEP_ROWS <= ICL_ROWS, "Far sweep fits the ICL packet");
_Static_assert(IC_INDEX(idr_runner) + ICL_NEAR_RUNNER_BYTES <= IC_INDEX(idr_a),
               "The entire phase gate is disjoint from both helper indices");
_Static_assert(IC_INDEX(idr_runner) + ICL_SINGLE_RUNNER_BYTES <= IC_INDEX(idr_a),
               "All priming, polling and timed lines are disjoint from both helpers");
_Static_assert(IC_INDEX(idr_runner) + ICL_COMPARE_RUNNER_BYTES <= IC_INDEX(idr_a),
               "The compare observer does not occupy either helper index");
_Static_assert(IC_INDEX(idr_runner) + ICL_ARRIVAL_RUNNER_BYTES <= IC_INDEX(idr_a),
               "The arrival observer does not occupy either helper index");
_Static_assert(IC_INDEX(idr_runner) + ICL_REFRESH_RUNNER_BYTES <= IC_INDEX(idr_a),
               "The refresh intervention does not occupy either helper index");
_Static_assert(ICL_DIRTY_SINK == ACCU_SCRATCH_BASE + ACCU_idr_far_warm_OFFSET + 0x800 &&
               ICL_DIRTY_SINK + 32 <= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET,
               "The same-value write is in the reserved scratch page beyond the far helper");
_Static_assert(offsetof(struct icl_row, edge) == offsetof(struct icl_row, sample) + ICL_PRE_OPEN,
               "The phase runner returns its two stamps in the unused edge words");
_Static_assert(offsetof(struct icl_row, edge.lo) == offsetof(struct icl_row, sample) + ICL_PRE_TAG_A &&
               offsetof(struct icl_row, edge.hi) == offsetof(struct icl_row, sample) + ICL_PRE_TAG_B,
               "The single-miss runner uses the remaining edge words for initial tags");

struct icl_phase_stamp {
    uint32_t pre_open, post_close;
};

struct icl_near_tail {
    uint32_t origin;
    struct icl_phase_stamp stamp[];
};

struct icl_tap_stamp {
    struct icl_phase_stamp phase;
    uint32_t a, b;
};

struct icl_single_stamp {
    struct icl_phase_stamp phase;
    uint32_t tag_a, tag_b, arm;
};

struct icl_single_tail {
    uint32_t origin;
    struct icl_single_stamp stamp[];
};

struct icl_arrival_stamp {
    struct icl_single_stamp single;
    uint32_t cause_bits, refresh;
    uint32_t returned[2], near_irq[2], far_irq[2];
};

struct icl_arrival_tail {
    uint32_t origin;
    struct icl_arrival_stamp stamp[];
};

struct icl_fill_stamp {
    struct icl_arrival_stamp arrival;
    uint32_t path, entered[2];
};

struct icl_fill_tail {
    uint32_t origin;
    struct icl_fill_stamp stamp[];
};

struct icl_arrival_trace {
    uint32_t cause[ICL_IRQ_SAMPLES];
    uint32_t before, inside, last, open, restored, close;
    uint32_t returned[2], entered[2];
};

struct icl_refresh_trace {
    uint32_t mode, open, before, inside, close, last, restored, prime;
};
struct icl_refresh_stamp {
    struct icl_single_stamp single;
    struct icl_refresh_trace trace;
};
struct icl_refresh_tail {
    uint32_t origin;
    struct icl_refresh_stamp stamp[ICL_REFRESH_ROWS];
};

struct icl_source_stamp {
    struct icl_single_stamp single;
    uint32_t marks[3];
};
struct icl_source_tail {
    uint32_t origin, test_entry;
    struct icl_source_stamp stamp[ICL_SINGLE_ROWS];
};

_Static_assert(ICL_SOURCE_PACKET + sizeof(struct icl_report) +
               ICL_SINGLE_ROWS * sizeof(struct icl_row) + sizeof(struct icl_source_tail) <= ACCU_dcr_source_OFFSET &&
               (ICL_SOURCE_PACKET & 0x3fff) == (ACCU_probe_packet_OFFSET & 0x3fff),
               "The relocated packet stays clear of DPC scratch and preserves cache indices");
_Static_assert(sizeof(struct icl_refresh_trace) == ICL_REFRESH_TRACE_BYTES &&
               offsetof(struct icl_refresh_trace, prime) == ICL_REFRESH_PRIME_WORD,
               "RI gate trace matches the warmed runner");
_Static_assert(sizeof(struct icl_report) + ICL_REFRESH_ROWS * sizeof(struct icl_row) +
               sizeof(struct icl_refresh_tail) <= ACCU_probe_packet_BYTES, "Refresh fixture fits the packet");
_Static_assert(sizeof(struct icl_report) + ICL_NEAR_ROWS * (sizeof(struct icl_row) + sizeof(struct icl_phase_stamp)) +
               sizeof(uint32_t) <= ACCU_probe_packet_BYTES, "Near sweep fits the ICL packet");
_Static_assert(sizeof(struct icl_report) + ICL_TAP_ROWS * (sizeof(struct icl_row) + sizeof(struct icl_tap_stamp)) +
               sizeof(uint32_t) <= ACCU_probe_packet_BYTES, "Near checkpoint sweep fits the ICL packet");
_Static_assert(sizeof(struct icl_report) + ICL_ARRIVAL_ROWS * (sizeof(struct icl_row) +
               sizeof(struct icl_arrival_stamp)) + sizeof(struct icl_arrival_tail) <= ACCU_probe_packet_BYTES,
               "Arrival sweep fits the ICL packet");
_Static_assert(sizeof(struct icl_report) + ICL_FILL_ROWS * (sizeof(struct icl_row) +
               sizeof(struct icl_fill_stamp)) + sizeof(struct icl_fill_tail) <= ACCU_probe_packet_BYTES,
               "Fill comparison fits the ICL packet");
_Static_assert(sizeof(struct icl_report) + ICL_EXIT_ROWS * (sizeof(struct icl_row) +
               sizeof(struct icl_fill_stamp)) + sizeof(struct icl_fill_tail) <= ACCU_probe_packet_BYTES,
               "Hold-exit comparison fits the ICL packet");
_Static_assert(offsetof(struct icl_arrival_trace, before) == 28 &&
               offsetof(struct icl_arrival_trace, returned) == 52 &&
               offsetof(struct icl_arrival_trace, entered) == 60,
               "Arrival runner trace layout");

extern const uint32_t icl_near_runner[], icl_near_open[], icl_near_pair[], icl_near_close[];
extern const uint32_t icl_single_runner[], icl_single_open[], icl_single_pair[], icl_single_close[];
extern const uint32_t icl_compare_runner[], icl_compare_open[], icl_compare_pair[], icl_compare_close[];
extern const uint32_t icl_arrival_runner[], icl_arrival_open[], icl_arrival_pair[], icl_arrival_close[];
extern const uint32_t icl_fill_arrival_runner[], icl_fill_arrival_open[], icl_fill_arrival_pair[], icl_fill_arrival_close[];
extern const uint32_t icl_b_first_image[], icl_fill_slots[], icl_fill_sham_slots[];
extern const uint32_t icl_a_lead60[], icl_a_lead63[], icl_a_lead66[];
extern const uint32_t icl_a_lead102[], icl_a_lead105[], icl_a_lead108[];
extern const uint32_t icl_refresh_runner[], icl_refresh_open[], icl_refresh_pair[], icl_refresh_close[];
extern const uint32_t icl_dirty_runner[], icl_dirty_open[], icl_dirty_pair[], icl_dirty_close[];
extern const uint32_t icl_source_runner[], icl_source_open[], icl_source_pair[], icl_source_close[];

static const unsigned icl_tap_pairs[ICL_TAP_GATES] ICL_DATA = {7, 8, 9, 16};

static const unsigned icl_single_prime[ICL_SINGLE_ARMS] ICL_DATA = {
    [ICL_COLD_HOT] = ICL_DROP_A, [ICL_HOT_COLD] = ICL_DROP_B,
    [ICL_COLD_COLD] = ICL_DROP_A | ICL_DROP_B, [ICL_ALIAS_HOT_A] = ICL_PRIME_ALIAS_A,
    [ICL_DELAYED_HOT_COLD] = ICL_DROP_B, [ICL_DELAYED_ALIAS_HOT_A] = ICL_PRIME_ALIAS_A,
};

static const unsigned icl_single_misses[ICL_SINGLE_ARMS] ICL_DATA = {
    0, 1, 1, 2, 1, 2, 1, 1,
};

static const unsigned icl_arrival_ages[ICL_ARRIVAL_CELLS] ICL_DATA = {
    2940, 2948, 2956, 2960, 2964, 2967, 2969, 2970, 2971, 2972, 2973, 2974,
    2975, 2976, 2977, 2978, 2980, 2982, 2986, 2992, 3000, 3010, 3020, 3034, 3048, 3064,
};

static const unsigned icl_fill_ages[ICL_FILL_CELLS] ICL_DATA = {
    2880, 2970, 2971, 2972, 2973, 2974, 2975, 3064,
};

/* In each vertical mode, sweep around quiet reaching the later held
   outcome. Multiples of three preserve the offer's CPU/RCP residue. */
static const unsigned icl_exit_ages[ICL_EXIT_CELLS] ICL_DATA = {2840, 2970, 2972, 2974};
static const uint8_t icl_exit_lead[ICL_MODES][ICL_EXIT_LEADS] ICL_DATA = {
    {60, 63, 66}, {102, 105, 108},
};
static const uint32_t *const icl_exit_a[ICL_MODES][ICL_EXIT_LEADS] ICL_DATA = {
    {icl_a_lead60, icl_a_lead63, icl_a_lead66},
    {icl_a_lead102, icl_a_lead105, icl_a_lead108},
};
static const uint8_t icl_exit_path[ICL_EXIT_PATHS] ICL_DATA = {
    ICL_DEMAND_FIRST_COLD, ICL_DEMAND_FIRST_WARM, ICL_FILL_COLD, ICL_FILL_SHAM,
};

static ICL_CODE unsigned icl_near_pairs(unsigned gate)
{
    switch (gate) {
        case ICL_NEAR_PREFIX_7: return 7;
        case ICL_NEAR_PREFIX_8: return 8;
        default: return 16;
    }
}

/* Console results for the separate late cut at lines 344 and 350. */
static const struct icl_band icl_sweep_late[ICL_MODES] ICL_DATA = {{43, 49}, {45, 49}};

static inline uint32_t icl_valid_tag(uint32_t pc)
{
    return ((pc & 0x00fff000u) >> 4) | 0x80u;
}

static ICL_CODE bool icl_single_tags_ok(const struct icl_row *r, const struct icl_single_stamp *single)
{
    const uint32_t a = single->tag_a & 0xffffff80u, b = single->tag_b & 0xffffff80u;
    if (r->collide)
        return a == b && a == icl_valid_tag(single->arm == ICL_ALIAS_HOT_B ? r->b_pc : r->a_pc);
    const unsigned cold = icl_single_prime[single->arm];
    return ((cold & ICL_DROP_A) ? !(a & 0x80u) : a == icl_valid_tag(r->a_pc)) &&
           ((cold & ICL_DROP_B) ? !(b & 0x80u) : b == icl_valid_tag(r->b_pc));
}

/* The argument-zero setup stays in its qualified layout. Both scope
   runners put the pair loop at the same scratch PCs. */
static volatile uint32_t *const icl_mi_intr = (void *)0xa4300008;
static volatile uint32_t *const icl_mi_mask = (void *)0xa430000c;
static volatile uint32_t *const icl_ri = (void *)0xa4700010;
static volatile const uint32_t *const icl_bank_status = (void *)0xa470001c;
static uint32_t icl_saved_mask, icl_saved_status;
static bool icl_used_refresh_gate;

static ICL_CODE void icl_restore_compare(void)
{
    if (icl_used_refresh_gate) {
        const uint32_t value = *icl_ri;
        if (!(value & ICL_RI_ENABLE)) {
            *icl_ri = value | ICL_RI_ENABLE;
            __asm__ volatile("sync" ::: "memory");
        }
        icl_used_refresh_gate = false;
    }
    accu_probe_restore_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (icl_saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *icl_mi_mask = command;
    __asm__ volatile("sync" ::: "memory");
    C0_WRITE_STATUS(icl_saved_status);
}

/* Watch the compare without issuing MMIO in the polling loop. This is the
   eight-Cause-read sequence used by vo_irq_image. The Count reads sit
   nine clocks apart, and the polling loop repeats every 15 clocks.
   Report the bracket in CPU clocks relative to the measured opening. */
static ICL_CODE bool icl_irq_edge(unsigned line, uint32_t open, unsigned half, struct icl_edge *edge)
{
    vi[3] = line;
    vi[4] = 0;
    __asm__ volatile("sync" ::: "memory");
    /* VI acknowledgement can reach CPU Cause after the MMIO completes. */
    const uint32_t armed = TICKS_READ();
    while (TICKS_READ() - armed < 128)
        ;
    uint32_t cause;
    __asm__ volatile("mfc0 %0,$13" : "=r"(cause));
    if (cause & 0x400)
        return false;
    uint32_t capture[10];
    __asm__ volatile(
        ".set push\n"
        ".set noreorder\n"
        "lui $2,1\n"
        "1: mfc0 $8,$9\n"
        "mfc0 $9,$13\n"
        "mfc0 $10,$13\n"
        "mfc0 $11,$13\n"
        "mfc0 $12,$13\n"
        "mfc0 $13,$13\n"
        "mfc0 $14,$13\n"
        "mfc0 $15,$13\n"
        "mfc0 $24,$13\n"
        "mfc0 $25,$9\n"
        "andi $3,$24,1024\n"
        "bnez $3,2f\n"
        " addiu $2,$2,-1\n"
        "bgtz $2,1b\n"
        " nop\n"
        "2: sw $8,0(%0)\n"
        "sw $25,4(%0)\n"
        "sw $9,8(%0)\n"
        "sw $10,12(%0)\n"
        "sw $11,16(%0)\n"
        "sw $12,20(%0)\n"
        "sw $13,24(%0)\n"
        "sw $14,28(%0)\n"
        "sw $15,32(%0)\n"
        "sw $24,36(%0)\n"
        ".set pop\n"
        :: "r"(capture) : "$2", "$3", "$8", "$9", "$10", "$11", "$12",
           "$13", "$14", "$15", "$24", "$25", "memory");
    const unsigned ticks = capture[1] - capture[0];
    if ((ticks != 4 && ticks != 5) || !(capture[9] & 0x400))
        return false;
    unsigned first = 0;
    while (!(capture[2 + first] & 0x400))
        ++first;
    for (unsigned i = first; i < 8; ++i)
        if (!(capture[2 + i] & 0x400))
            return false;
    const uint32_t base = 2 * (capture[0] - open) + ticks - 4 - half;
    *edge = (struct icl_edge){line - 2, line, base + (first ? first : -7u), base + first + 1};
    return true;
}


static ICL_CODE unsigned icl_sweep_visit(struct icl_row *r, unsigned index, icl_run run,
                                        const struct icl_gate *gate, uint32_t origin,
                                        struct icl_phase_stamp *stamp, struct icl_single_stamp *single,
                                        struct icl_tap_stamp *tap, bool compare, struct icl_refresh_trace *refresh,
                                        bool dirty_bank, uint32_t *marks, struct icl_arrival_stamp *arrival,
                                        struct icl_fill_stamp *fill, bool paused, unsigned delay)
{
    const unsigned byte = entry_bytes[gate->entry];
    /* Leave room to check and reinstall the helper images between
       phase groups before the next pair starts polling its anchor. */
    if (refresh || arrival)
        r->line = 124;
    else if (single) {
        /* Give each arm its own field at the old colliding arm's line. */
        const unsigned phase = r->phase == ICL_SINGLE_LATE ? ICL_SWEEP_COUNT : r->phase + 1;
        r->line = ICL_FIRST_LINE + ICL_LINE_STRIDE * (2 * phase + (1 ^ r->visit)) + ICL_PHASE_GAP * phase;
    } else if (tap) {
        /* All three crossing prefixes use the same physical VI line. */
        r->line = gate->lead ? 128 : 136;
    } else
        r->line = ICL_FIRST_LINE + (stamp ? ICL_PHASE_GAP * (r->phase % ICL_NEAR_GATES)
                                          : ICL_LINE_STRIDE * index + ICL_PHASE_GAP * r->phase);
    r->a_pc = (uintptr_t)ACCU_SCRATCH(idr_a) + byte;
    r->b_pc = (uintptr_t)accu_scratch + b_offsets[r->placement][r->collide] + byte;
    struct icl_sample *const s = &r->sample;
    s->anchor = r->line - gate->lead;
    s->age = gate->age;
    if (fill || (single && single->arm >= ICL_DELAYED_HOT_COLD))
        s->age += marks ? ICL_SOURCE_DELAY : ICL_SINGLE_DELAY;
    if (stamp || single) {
        /* Equal scanline for both members, independent field per arm.
           Take RI at the same prepare line before warming the runner. */
        if (!icl_wait_line(522) || !icl_wait_line(r->line - 4))
            return BAD_PHASE;
        if (stamp) {
            s->tag_a = r->phase / (tap ? ICL_TAP_GATES : ICL_NEAR_GATES);
            s->tag_b = origin;
        }
    }
    if (compare) {
        vi[3] = s->anchor;
        vi[4] = 0;
        __asm__ volatile("sync" ::: "memory");
    }
    if (refresh)
        s->tag_a = (uintptr_t)refresh;
    if (marks)
        s->tag_b = (uintptr_t)marks;
    struct icl_arrival_trace trace;
    if (arrival)
        s->tag_b = (uintptr_t)&trace;
    const unsigned prime = (single ? icl_single_prime[single->arm] : 0) |
                           (paused ? ICL_IRQ_PAUSE : 0) | (delay << 13);
    r->ri_before = *(volatile uint32_t *)0xa4700010u;
    if (run(r->a_pc, r->b_pc, gate->pairs | 0x100 | prime, s))
        return BAD_PHASE;

    const struct cut *const c = &s->cut;
    unsigned failed = 0;
    if (refresh) {
        const bool paused = (refresh->mode & 3) == ICL_REFRESH_PAUSE;
        const uint32_t changed = paused ? ICL_RI_ENABLE : 0;
        if (!(refresh->before & ICL_RI_ENABLE) ||
            ((refresh->before ^ refresh->inside) & ~ICL_RI_BANK) != changed ||
            ((refresh->inside ^ refresh->last) & (paused ? UINT32_MAX : ~ICL_RI_BANK)) ||
            ((refresh->before ^ refresh->restored) & ~ICL_RI_BANK) ||
            c->open - refresh->open < 128 || c->open - refresh->open > 300 ||
            refresh->close - refresh->open > 512)
            failed |= BAD_DEVICE;
        if ((refresh->mode & 12) == ICL_PRIME_SAME && refresh->prime != idr_b0[0])
            failed |= BAD_RETURN;
        if (dirty_bank && (refresh->mode & 12) &&
            !!(refresh->prime & ICL_DIRTY_BIT) != !!(refresh->mode & ICL_DIRTY_NEXT))
            failed |= BAD_DEVICE;
    }
    if (compare && ((!arrival && !(*icl_mi_intr & ICL_MI_VI)) ||
                    c->beam_hi - c->beam_lo != ICL_COMPARE_APERTURE))
        failed |= BAD_PHASE;
    struct icl_phase_stamp *const measured = single ? &single->phase : stamp;
    if (measured) {
        if (single) {
            single->tag_a = r->edge.lo;
            single->tag_b = r->edge.hi;
        }
        if (tap) {
            tap->a = r->edge.lo;
            tap->b = r->edge.hi;
        }
        *measured = (struct icl_phase_stamp){r->edge.previous, r->edge.line};
        r->edge = (struct icl_edge){0};
        const uint32_t before = c->open - measured->pre_open;
        const uint32_t after = measured->post_close - c->close;
        if (before < 1 || before > 2 || after < 1 || after > 2 ||
            (stamp && 2 * ((c->open - origin) % 3) + 2 - before !=
                      r->phase / (tap ? ICL_TAP_GATES : ICL_NEAR_GATES)))
            failed |= BAD_PHASE;
    }
    const uint32_t coarse = s->age - (stamp ? ICL_NEAR_GATE_LEAD : arrival ? 3 : 0);
    if (c->previous != s->anchor - 2 || c->beam != s->anchor ||
        c->beam_hi - c->beam_lo > 128 ||
        s->gate_lo - c->beam_hi < coarse || s->gate_lo - c->beam_hi > coarse + 12 ||
        c->open - s->gate_hi > (stamp ? 64u : 16u) || c->after_count - c->close > 128 ||
        c->open == c->close ||
        (c->after != s->anchor && c->after != r->line))
        failed |= BAD_PHASE;
    if (arrival) {
        unsigned seen = 0;
        for (unsigned i = 0; i < ICL_IRQ_SAMPLES; ++i)
            seen |= !!(trace.cause[i] & 0x400) << i;
        if (seen && (seen | (seen - 1)) != (1u << ICL_IRQ_SAMPLES) - 1)
            failed |= BAD_PHASE;
        const uint32_t before = trace.before, inside = trace.inside, last = trace.last, restored = trace.restored;
        if (!(before & ICL_RI_ENABLE) ||
            ((before ^ inside) & ~ICL_RI_BANK) != (paused ? ICL_RI_ENABLE : 0) ||
            ((inside ^ last) & (paused ? UINT32_MAX : ~ICL_RI_BANK)) ||
            ((before ^ restored) & ~ICL_RI_BANK) ||
            trace.close - trace.open > 512)
            failed |= BAD_DEVICE;
        const unsigned bank = (before & ICL_RI_BANK ? 1 : 0) |
                              (inside & ICL_RI_BANK ? 2 : 0) |
                              (last & ICL_RI_BANK ? 4 : 0) |
                              (restored & ICL_RI_BANK ? 8 : 0);
        arrival->cause_bits = seen;
        arrival->refresh = (bank << 1) | paused;
    } else if (!gate->lead) {
        r->edge = (struct icl_edge){c->previous, c->beam, c->beam_lo, c->beam_hi};
    } else if (c->after == s->anchor) {
        if (!icl_next_edge(r->line, &r->edge))
            r->edge = (struct icl_edge){0};
    }
    if (!arrival && !icl_next_edge(r->line + 2, &r->next))
        failed |= BAD_PHASE;
    if (arrival) {
        /* Only the post-close observations reprogram the comparator.
           The phase sweep retains both raw future IRQ brackets in CPU
           clocks from OPEN and the two independent B-return stamps. */
        struct icl_edge near, far;
        const unsigned half = 2 - (c->open - measured->pre_open);
        arrival->returned[0] = trace.returned[0];
        arrival->returned[1] = trace.returned[1];
        if (fill) {
            fill->entered[0] = trace.entered[0];
            fill->entered[1] = trace.entered[1];
            const unsigned path = fill->path % ICL_FILL_PATHS;
            if (path == ICL_DEMAND_FIRST_COLD || path == ICL_DEMAND_FIRST_WARM) {
                if (trace.entered[0] - c->open > trace.returned[0] - c->open ||
                    trace.entered[1] - trace.entered[0] > 1)
                    failed |= BAD_PHASE;
            } else if (trace.entered[0] || trace.entered[1]) {
                failed |= BAD_RETURN;
            }
        }
        if (trace.returned[1] - trace.returned[0] > 1 || trace.returned[0] - c->open > c->close - c->open)
            failed |= BAD_PHASE;
        if (!icl_irq_edge(r->line + 2, c->open, half, &near) ||
            !icl_irq_edge(r->line + 2 + 2 * ICL_IRQ_SPACING_LINES, c->open, half, &far))
            failed |= BAD_PHASE;
        else {
            arrival->near_irq[0] = near.lo;
            arrival->near_irq[1] = near.hi;
            arrival->far_irq[0] = far.lo;
            arrival->far_irq[1] = far.hi;
        }
    }
    if (stamp) {
        const unsigned age = r->phase % ICL_NEAR_GATES;
        /* The long collision visits cross. The resident and late
           controls stay in their launch lines. Retain the shorter
           collision endpoints as independent observations. */
        if (tap ? !gate->lead || !r->collide : age == ICL_NEAR_LATE || age < ICL_NEAR_AGES || !r->collide) {
            const uint32_t expected = r->collide ? r->line : s->anchor;
            if (c->after != expected)
                failed |= BAD_PHASE;
        }
    }
    r->ri_after = *(volatile uint32_t *)0xa4700010u;
    if (!(r->ri_before & ICL_RI_ENABLE) || ((r->ri_before ^ r->ri_after) & ~ICL_RI_BANK))
        failed |= BAD_DEVICE;
    if (c->a != gate->pairs || c->b != gate->pairs)
        failed |= BAD_RETURN;
    if ((s->tag_a & 0xffffff80u) != icl_valid_tag(r->collide ? r->b_pc : r->a_pc) ||
        (s->tag_b & 0xffffff80u) != icl_valid_tag(r->b_pc) ||
        (single && !icl_single_tags_ok(r, single)))
        failed |= ICL_BAD_TAG;
    return failed;
}

static ICL_CODE void icl_sweep_score(struct accu_result *result, const struct icl_report *p,
                                    const struct icl_near_tail *near,
                                    const struct icl_single_tail *single, bool tapped,
                                    const struct icl_refresh_tail *refresh, const struct icl_source_tail *source)
{
    static const uint8_t near_extra[3] ICL_DATA = {1, 0, 2};
    static const uint8_t open_a[3] ICL_DATA = {58, 57, 57};
    static const uint8_t turn_b[3] ICL_DATA = {64, 65, 65};
    static const uint8_t open_b[3] ICL_DATA = {57, 57, 58};
    const struct icl_tap_stamp *const taps = tapped ? (const void *)near->stamp : NULL;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct icl_row *const r = &p->row[i];
        /* Resident pair is 14 CPU clocks including Count endpoints.
           See VR4300 User's Manual §§6.3.3 and 11.3.3. */
        if (near) {
            const struct icl_phase_stamp *const s = tapped ? &taps[i].phase : &near->stamp[i];
            const unsigned gates = tapped ? ICL_TAP_GATES : ICL_NEAR_GATES;
            const unsigned gate = r->phase % gates;
            const unsigned pairs = tapped ? icl_tap_pairs[gate] : icl_near_pairs(gate);
            const unsigned resident_cycles = 11 * pairs + 3;
            const unsigned settled_cycles = 111 * pairs + 3 + near_extra[r->phase / gates % 3];
            const uint32_t half_before = 2 - (r->sample.cut.open - s->pre_open);
            const uint32_t half_after = s->post_close - r->sample.cut.close - 1;
            const uint32_t cycles = 2 * icl_elapsed(r) + half_after - half_before;
            if (!r->collide)
                accu_timing_check(result, cycles, resident_cycles, resident_cycles);
            else if (tapped ? pairs == 7 || pairs == 16 : gate == ICL_NEAR_PREFIX_7 || gate == ICL_NEAR_LATE) {
                /* A settled collision train spends 111 clocks per pair.
                   The first refill accounts for the residue-dependent part. */
                accu_timing_check(result, cycles, settled_cycles, settled_cycles);
            }
            const bool witnessed = tapped && (((i % ICL_TAP_ARMS) ^ (r->visit ? 3 : 0)) & 2);
            if (witnessed) {
                const uint32_t open = r->sample.cut.open;
                const unsigned after_b = r->sample.cut.close - taps[i].b;
                accu_timing_check(result, after_b, 3, 3);
                if (!r->collide) {
                    const unsigned want_b = (resident_cycles - 6 + half_before) / 2;
                    accu_timing_check(result, taps[i].b - open, want_b, want_b);
                }
                if (!r->collide || pairs != 9) {
                    /* The A slot still lies on the settled cadence at
                       pair eight. After B, the closing runway is six
                       clocks in both hit and collision controls. */
                    const unsigned a = r->collide ? settled_cycles - 60 : resident_cycles - 10;
                    const unsigned want = (a + half_before) / 2;
                    accu_timing_check(result, taps[i].a - open, want, want);
                }
            }
        } else if (single || refresh || source) {
            const struct icl_single_stamp *const work = source ? &source->stamp[i].single :
                                                        refresh ? &refresh->stamp[i].single : &single->stamp[i];
            const unsigned misses = icl_single_misses[work->arm];
            const struct icl_phase_stamp *const s = &work->phase;
            const unsigned half_before = 2 - (r->sample.cut.open - s->pre_open);
            const unsigned half_after = s->post_close - r->sample.cut.close - 1;
            const unsigned cycles = 2 * icl_elapsed(r) + half_after - half_before;
            const unsigned origin = source ? source->origin : refresh ? refresh->origin : single->origin;
            const unsigned residue = (2 * ((r->sample.cut.open - origin) % 3) + half_before) % 3;
            /* 14 resident CPU clocks and at least 14 more per serialized
               miss before external service (VR4300 UM §§6.3.3, 11.3.3). */
            if (!misses)
                accu_timing_check(result, cycles, 14, 14);
            else if (refresh && (refresh->stamp[i].trace.mode & 12)) {
                const unsigned row = refresh->stamp[i].trace.mode & 12;
                const unsigned offset = refresh->stamp[i].trace.mode & ICL_DIRTY_NEXT ? 3 : 0;
                const unsigned expected = (row == ICL_PRIME_SAME ? open_b[residue] : turn_b[residue]) + offset;
                accu_timing_check(result, cycles, expected, expected);
            } else if (single) {
                const unsigned a = open_a[residue];
                const unsigned a_stall = misses == 2 ? a - 14 : 0;
                const unsigned b = open_b[(residue + a_stall) % 3];
                const unsigned quiet = work->arm == ICL_COLD_HOT ? a : b + a_stall;
                /* HSYNC+1 is 3094 VI clocks, nominally 2979.1667 Count.
                   Round out for +/-500 ppm and Count quantization.
                   Project the edge from both neighboring brackets.
                   Give the VI 16 Count of lead before that edge.
                   Only the predicted quiet span selects the grade. */
                const uint32_t open = r->sample.cut.open;
                const int32_t from_previous = (int32_t)(r->sample.cut.beam_lo + 2977 - open);
                const int32_t from_next = (int32_t)(r->next.lo - 2982 - open);
                const int32_t edge_lo = from_previous > from_next ? from_previous : from_next;
                const bool clear = r->phase == ICL_SINGLE_LATE ||
                                   (int32_t)((quiet + 1) / 2 + 16) < edge_lo;
                accu_timing_check(result, cycles, quiet, clear ? quiet : INT32_MAX);
            } else
                accu_timing_check(result, cycles, 14 + 14 * misses, INT32_MAX);
        } else if (!r->collide)
            accu_timing_check(result, icl_elapsed(r), 7, 7);
        else if (r->phase == ICL_SWEEP_COUNT) {
            const struct icl_band band = icl_sweep_late[r->mode];
            accu_timing_check(result, icl_elapsed(r) - 7, band.lo, band.hi);
        }
    }
}

static ICL_CODE void icl_arrival_score(struct accu_result *result, const struct icl_report *p,
                                      const struct icl_arrival_tail *tail, const struct icl_fill_tail *fill,
                                      bool hold_exit)
{
    static const uint8_t quiet_cost[] ICL_DATA = {54, 52, 9, 53, 53, 9};
    static const int8_t endpoint_offset[] ICL_DATA = {0, -2, 0, -1, -1, 0};
    const uint32_t origin = fill ? fill->origin : tail->origin;

    for (unsigned i = 0; i < p->count; ++i) {
        const struct icl_row *const r = &p->row[i];
        const struct cut *const c = &r->sample.cut;
        const struct icl_fill_stamp *const f = fill ? &fill->stamp[i] : NULL;
        const struct icl_arrival_stamp *const s = f ? &f->arrival : &tail->stamp[i];
        const unsigned path = f ? f->path % ICL_FILL_PATHS : ICL_DEMAND_ORIGINAL;
        const int32_t lead = hold_exit ? icl_exit_lead[r->mode][f->path / ICL_FILL_PATHS] : 0;
        const unsigned first_half = 2 - (c->open - s->single.phase.pre_open);
        const unsigned last_half = s->single.phase.post_close - c->close - 1;
        const unsigned phase = (2 * ((c->open - origin) % 3) + first_half) % 6;
        const int32_t cycles = 2 * (c->close - c->open) + last_half - first_half;
        const int32_t returned = 2 * (s->returned[0] - c->open) + (s->returned[1] - s->returned[0]) - first_half;
        const bool entry_mark = path == ICL_DEMAND_FIRST_COLD || path == ICL_DEMAND_FIRST_WARM;
        const bool resident_control = path == ICL_DEMAND_FIRST_WARM || path == ICL_FILL_SHAM;
        const int32_t observed = entry_mark
            ? 2 * (f->entered[0] - c->open) + (f->entered[1] - f->entered[0]) - first_half
            : returned;
        const int32_t quiet = quiet_cost[path] + lead + (!resident_control && phase % 3 == 2);
        accu_timing_check(result, cycles - returned, 3, 3);
        if (entry_mark)
            accu_timing_check(result, returned - observed, 7, 7);
        const bool paused = s->refresh & ICL_ARRIVAL_PAUSED_BIT;
        const bool direct_irq = s->cause_bits != 0 && s->cause_bits != (1u << ICL_IRQ_SAMPLES) - 1;
        const bool empty_pause = paused && r->mode == 0;

        /* The following line bounds the target edge with clock and
           sampling allowance. Leave margin around the observed
           stalls on both flanks, independent of the actual refill. */
        const int32_t first_irq = (int32_t)s->near_irq[0] - 5964;
        const int32_t last_irq = (int32_t)s->near_irq[1] - 5954;
        /* Wait past the latest observed VI/refresh hold for each
           vertical window, with spare clocks beyond its release. The
           IRQ upper bound already includes scanline period and sample
           uncertainty. */
        static const uint8_t late_margin[2][ICL_MODES] ICL_DATA = {
            {96, 128}, // Refresh enabled
            {32, 64},  // Refresh paused
        };
        /* A direct IRQ puts B after the short empty-V interlock when
           refresh is paused. The wider unbracketed sweep crosses it. */
        const bool quiet_visit = resident_control || (empty_pause && direct_irq) ||
                                 57 + lead + (phase % 3 == 2) + 32 < first_irq ||
                                 last_irq < -(int32_t)late_margin[paused][r->mode];
        accu_timing_check(result, observed, quiet, quiet_visit ? quiet : INT32_MAX);

        /* Adjacent low and high Cause samples date IP2 directly and
           select the deadlines for this CPU/RCP and vertical phase. */
        if (resident_control || !direct_irq || empty_pause)
            continue;
        unsigned first_high = 1;
        while (!(s->cause_bits & (1u << first_high)))
            ++first_high;
        const int32_t irq = (int32_t)first_high - ICL_IRQ_FIRST;
        const unsigned residue = (phase + first_high + 3 - ICL_IRQ_FIRST % 3) % 3;
        if (residue < 2) {
            const int32_t offset = endpoint_offset[path];
            int32_t slow = (r->mode == 0 ? 124 + (int32_t)residue : paused ? 93 : 168) + offset;
            int32_t fast = r->mode == 0 ? 123 + offset : slow - 2 + residue;
            const int32_t from_irq = observed - irq;
            if (hold_exit) {
                /* A request near the exit can be held until either
                   deadline or finish on its own quiet schedule. The
                   two alternatives converge at the later deadline. */
                const int32_t quiet_from_irq = quiet - irq;
                if (fast < quiet_from_irq)
                    fast = quiet_from_irq;
                if (slow < quiet_from_irq)
                    slow = quiet_from_irq;
            }
            const int32_t expected = from_irq == slow ? slow : fast;
            accu_timing_check(result, from_irq, expected, expected);
        }
    }
}

/* The near sweep keeps the settled video and helper setup of the far
   sweep. It visits six Count residues relative to a DPC response. */
void ICL_CODE accu_icache_line_sweep(struct accu_result *result, unsigned argument)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const bool source_probe = argument == ICL_SOURCE_LOCAL || argument == ICL_SOURCE_RELOCATED;
    const uint32_t initial_bank = source_probe ? *icl_bank_status : 0;
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    struct icl_report *const p = argument == ICL_SOURCE_RELOCATED ? (void *)(accu_scratch + ICL_SOURCE_PACKET) :
                                                               (void *)ACCU_SCRATCH(probe_packet);
    void *const code = ACCU_SCRATCH(idr_runner);
    void *const plane = ACCU_SCRATCH(timed_scanout);
    const bool tapped = argument == ICL_TAP_PROFILE;
    const bool hold_exit = argument == ICL_FILL_EXIT_ENABLED;
    const bool fill = hold_exit || argument == ICL_FILL_PAUSED || argument == ICL_FILL_ENABLED;
    const bool arrival = fill || argument == ICL_ARRIVAL_PAUSED || argument == ICL_ARRIVAL_ENABLED;
    const bool paused = argument == ICL_ARRIVAL_PAUSED || argument == ICL_FILL_PAUSED;
    const bool dirty_bank = argument == ICL_DIRTY_PROFILE;
    const bool remote = argument == ICL_REMOTE_PROFILE;
    const bool primed = argument == ICL_PRIME_PROFILE || remote;
    const bool gated = argument == ICL_REFRESH_PROFILE || primed || dirty_bank;
    const bool compare = argument == ICL_COMPARE_PROFILE || arrival || gated || source_probe;
    const bool guarded = argument == 3 || argument == 4 || tapped;
    const bool split = argument == 5 || argument == 6 || (compare && !gated);
    const bool reverse = source_probe || (argument & 1) == 0;
    const unsigned rows = hold_exit ? ICL_EXIT_ROWS : fill ? ICL_FILL_ROWS : arrival ? ICL_ARRIVAL_ROWS : gated ? ICL_REFRESH_ROWS : tapped ? ICL_TAP_ROWS :
                          split ? ICL_SINGLE_ROWS : guarded ? ICL_NEAR_ROWS : ICL_SWEEP_ROWS;
    struct icl_near_tail *const near = guarded ? (void *)&p->row[rows] : NULL;
    struct icl_single_tail *const single = split && !source_probe && !arrival ? (void *)&p->row[rows] : NULL;
    struct icl_arrival_tail *const arrival_tail = arrival && !fill ? (void *)&p->row[rows] : NULL;
    struct icl_fill_tail *const fill_tail = fill ? (void *)&p->row[rows] : NULL;
    struct icl_refresh_tail *const refresh = gated ? (void *)&p->row[rows] : NULL;
    struct icl_source_tail *const source = source_probe ? (void *)&p->row[rows] : NULL;
    struct icl_tap_stamp *const taps = tapped ? (void *)near->stamp : NULL;
    const size_t stamp_size = fill ? sizeof *fill_tail->stamp : arrival ? sizeof *arrival_tail->stamp :
                              source_probe ? sizeof *source->stamp : gated ? sizeof *refresh->stamp : split ? sizeof *single->stamp :
                              tapped ? sizeof *taps : guarded ? sizeof *near->stamp : 0;
    const size_t tail_header = sizeof(uint32_t) * (source_probe ? 2 : 1);
    const size_t tail_size = stamp_size ? tail_header + rows * stamp_size : 0;
    const unsigned bytes_to_clear = sizeof *p + rows * sizeof(struct icl_row) + tail_size;
    const uint32_t *const image = fill ? icl_fill_arrival_runner : arrival ? icl_arrival_runner : source_probe ? icl_source_runner : dirty_bank ? icl_dirty_runner :
                                  gated ? icl_refresh_runner : compare ? icl_compare_runner :
                                  split ? icl_single_runner : guarded ? icl_near_runner : icl_runner;
    const unsigned image_bytes = arrival ? ICL_ARRIVAL_RUNNER_BYTES :
                                 gated ? ICL_REFRESH_RUNNER_BYTES : compare ? ICL_COMPARE_RUNNER_BYTES :
                                 split ? ICL_SINGLE_RUNNER_BYTES : guarded ? ICL_NEAR_RUNNER_BYTES : IDR_RUNNER_BYTES;
    memset(p, 0, bytes_to_clear);
    p->magic = ICL_MAGIC;
    p->version = source_probe ? argument : dirty_bank ? 12 : remote ? 11 : primed ? 10 : gated ? 9 :
                 hold_exit ? ICL_EXIT_PACKET : fill ? ICL_FILL_PACKET : arrival ? ICL_ARRIVAL_PACKET : compare ? ICL_PRIMED_COMPARE_PACKET : tapped ? 7 :
                 split ? ICL_PRIMED_SINGLE_PACKET :
                 guarded ? 3 : 2;
    p->stride = sizeof(struct icl_row);
    p->runner = (uintptr_t)code;
    p->open = p->runner + ((uintptr_t)(fill ? icl_fill_arrival_open : arrival ? icl_arrival_open :
                                    source_probe ? icl_source_open : dirty_bank ? icl_dirty_open : gated ? icl_refresh_open :
                                    compare ? icl_compare_open : split ? icl_single_open :
                                    guarded ? icl_near_open : icl_open) - (uintptr_t)image);
    p->pair = p->runner + ((uintptr_t)(fill ? icl_fill_arrival_pair : arrival ? icl_arrival_pair :
                                    source_probe ? icl_source_pair : dirty_bank ? icl_dirty_pair : gated ? icl_refresh_pair :
                                    compare ? icl_compare_pair : split ? icl_single_pair :
                                    guarded ? icl_near_pair : icl_pair) - (uintptr_t)image);
    p->close = p->runner + ((uintptr_t)(fill ? icl_fill_arrival_close : arrival ? icl_arrival_close :
                                     source_probe ? icl_source_close : dirty_bank ? icl_dirty_close : gated ? icl_refresh_close :
                                     compare ? icl_compare_close : split ? icl_single_close :
                                     guarded ? icl_near_close : icl_close) - (uintptr_t)image);
    p->scan = PhysicalAddr(plane);
    p->tv = get_tv_type();
    p->modes = ICL_MODES;
    /* ERA1 uses scratch that overlaps the future scanout plane. Take
       the standard DPC reference with VI stopped, before seeding it. */
    uint32_t *const origin = fill ? &fill_tail->origin : arrival ? &arrival_tail->origin : source ? &source->origin : gated ? &refresh->origin :
                             split ? &single->origin : guarded ? &near->origin : NULL;
    if (source)
        source->test_entry = initial_bank;
    if (origin) {
        if (!video(false, p->scan)) {
            p->flags |= BAD_DEVICE;
            goto finish;
        }
        if (!accu_rdp_entry_phase(origin)) {
            p->flags |= BAD_PHASE;
            goto finish;
        }
    }
    accu_install_code(code, image, image_bytes);
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        pixels[i] = SCAN_WORD;
    volatile uint32_t *const dirty_word = UncachedAddr((void *)ICL_DIRTY_SINK);
    if (dirty_bank) {
        data_cache_hit_writeback_invalidate((void *)ICL_DIRTY_SINK, sizeof *dirty_word);
        *dirty_word = ICL_DIRTY_WORD;
    }
    __asm__ volatile("sync" ::: "memory");
    if (!origin && !video(false, p->scan)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    if (compare) {
        icl_saved_status = C0_STATUS();
        C0_WRITE_STATUS(icl_saved_status & ~1u);
        icl_saved_mask = *icl_mi_mask;
        icl_used_refresh_gate = gated || arrival;
        accu_on_cleanup(icl_restore_compare);
        *icl_mi_mask = ICL_MI_MASK_ONLY_VI;
        __asm__ volatile("sync" ::: "memory");
    }
    /* video() already crossed an empty field before stopping the beam.
       Resume that closed geometry without another field restart. */
    vi[0] = VISIBLE;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned order = 0; order < VISITS; ++order)
        for (unsigned pass = 0; pass < ICL_MODES; ++pass) {
            const unsigned visit = order ^ reverse;
            const unsigned mode = pass ^ visit;
            const uint32_t vertical = mode ? WINDOW_V : EMPTY_V;
            if (!icl_select_vertical(vertical)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            struct devices *const state = p->state[visit][mode];
            snapshot(&state[0]);
            if (!(state[0].refresh & ICL_RI_ENABLE)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            const uint32_t status = C0_STATUS();
            C0_WRITE_STATUS(status & ~1u);
            unsigned slot = 0;
            const unsigned cells = hold_exit ? ICL_EXIT_CELLS : fill ? ICL_FILL_CELLS : arrival ? ICL_ARRIVAL_CELLS : tapped ? ICL_TAP_CELLS : split || gated ? ICL_SINGLE_CELLS :
                                   guarded ? ICL_NEAR_CELLS : ICL_SWEEP_COUNT + 1;
            const unsigned arms = hold_exit ? ICL_EXIT_ARMS : fill ? ICL_FILL_ARMS : arrival ? ICL_ARRIVAL_ARMS : gated ? ICL_REFRESH_ARMS :
                                  tapped ? ICL_TAP_ARMS : split ? ICL_SINGLE_ARMS : PLACEMENTS;
            for (unsigned phase = 0; phase < cells; ++phase) {
                const unsigned age = tapped ? phase % ICL_TAP_GATES : guarded ? phase % ICL_NEAR_GATES : phase;
                const bool prefix = guarded && (age == ICL_NEAR_PREFIX_7 || age == ICL_NEAR_PREFIX_8);
                const unsigned programmed = guarded ? ICL_NEAR_FIRST + ICL_NEAR_STEP * age
                                                    : ICL_SWEEP_FIRST + ICL_SWEEP_STEP * (age + (split || gated));
                const struct icl_gate sweep_gate = {
                    arrival ? (hold_exit ? icl_exit_ages[age] : fill ? icl_fill_ages[age] : icl_arrival_ages[age]) -
                                  ICL_SINGLE_DELAY :
                    tapped || prefix ? icl_gates[ICL_CROSS_TRAIN].age : programmed,
                    2, tapped ? icl_tap_pairs[age] : guarded ? icl_near_pairs(age) : 1, 0,
                };
                const struct icl_gate *gate = &sweep_gate;
                if (tapped ? age == ICL_TAP_GATES - 1 : guarded && age == ICL_NEAR_LATE)
                    gate = &icl_gates[ICL_CLEAR_TRAIN];
                if (!arrival && (split || gated ? age == ICL_SINGLE_LATE : !guarded && age == ICL_SWEEP_COUNT))
                    gate = &icl_gates[ICL_LATE];
                const unsigned entry = gate->entry;
                icl_helpers(entry, true, &p->flags);
                void *const b_helper = ACCU_SCRATCH(idr_far_warm);
                void *const b_slot = (void *)(p->pair + ICL_TAP_B_FROM_PAIR - sizeof(uint32_t));
                const uint32_t *const original_b = icl_fill_arrival_pair + 2;
                for (unsigned arm = 0; arm < arms; ++arm) {
                    const unsigned index = p->count++;
                    struct icl_row *const r = &p->row[index];
                    r->visit = visit;
                    r->mode = mode;
                    r->placement = guarded ? 0 : ICL_FAR;
                    r->phase = phase;
                    struct icl_fill_stamp *const f = fill ? &fill_tail->stamp[index] : NULL;
                    struct icl_arrival_stamp *const ar = f ? &f->arrival :
                                                         arrival ? &arrival_tail->stamp[index] : NULL;
                    struct icl_single_stamp *const cut = ar ? &ar->single : source ? &source->stamp[index].single :
                                                         gated ? &refresh->stamp[index].single :
                                                         split ? &single->stamp[index] : NULL;
                    struct icl_refresh_trace *const trace = gated ? &refresh->stamp[index].trace : NULL;
                    struct icl_tap_stamp *const checkpoint = tapped ? &taps[index] : NULL;
                    const unsigned ordered = arm ^ (visit ? 3 : 0);
                    if (trace) {
                        const unsigned plan = visit ? arms - 1 - arm : arm;
                        if (dirty_bank) {
                            const unsigned local = plan % 3;
                            trace->mode = plan >= 3 ? ICL_REFRESH_PAUSE : ICL_REFRESH_SHAM;
                            if (local)
                                trace->mode |= ICL_PRIME_NEXT;
                            if (local == 2)
                                trace->mode |= ICL_DIRTY_NEXT;
                            cut->arm = ICL_HOT_COLD;
                        } else if (remote) {
                            const unsigned last = plan % 3 == 0 ? 0 : plan % 3 == 1 ? ICL_PRIME_BANK : ICL_PRIME_DEVICE;
                            const unsigned first = plan >= 3 ? ICL_PRIME_NEXT : ICL_PRIME_SAME;
                            trace->mode = last | first | ICL_REFRESH_PAUSE;
                            cut->arm = ICL_HOT_COLD;
                        } else if (primed) {
                            trace->mode = 4 * (plan % 3) | (plan >= 3 ? ICL_REFRESH_PAUSE : ICL_REFRESH_SHAM);
                            cut->arm = ICL_HOT_COLD;
                        } else {
                            trace->mode = plan / 2;
                            cut->arm = plan & 1 ? ICL_HOT_COLD : ICL_HOT_HOT;
                        }
                    } else if (f) {
                        const unsigned cell = (visit ? arms - 1 - arm : arm) / ICL_NEAR_PHASES;
                        const unsigned lead_index = hold_exit ? cell / ICL_EXIT_PATHS : 0;
                        const unsigned path = hold_exit ? icl_exit_path[cell % ICL_EXIT_PATHS] : cell;
                        const bool entry_mark = path == ICL_DEMAND_FIRST_COLD || path == ICL_DEMAND_FIRST_WARM;
                        const bool cold = path <= ICL_DEMAND_FIRST_COLD || path == ICL_FILL_COLD;
                        f->path = path + lead_index * ICL_FILL_PATHS;
                        cut->arm = cold ? ICL_DELAYED_HOT_COLD : ICL_HOT_HOT;
                        if (arm % ICL_NEAR_PHASES == 0) {
                            if (hold_exit)
                                accu_install_code(ACCU_SCRATCH(idr_a), icl_exit_a[mode][lead_index], IDR_HELPER_BYTES);
                            accu_install_code(b_helper, entry_mark ? icl_b_first_image : b_images[entry],
                                              IDR_HELPER_BYTES);
                            const uint32_t *const slots = path == ICL_FILL_SHAM ? icl_fill_sham_slots :
                                                          path >= ICL_FILL_COLD ? icl_fill_slots : original_b;
                            accu_install_code(b_slot, slots, 2 * sizeof *slots);
                        }
                    } else if (arrival) {
                        cut->arm = ICL_DELAYED_HOT_COLD;
                    } else if (cut) {
                        cut->arm = visit ? arms - 1 - arm : arm;
                        r->collide = cut->arm == ICL_ALIAS_HOT_A || cut->arm == ICL_ALIAS_HOT_B ||
                                     cut->arm == ICL_DELAYED_ALIAS_HOT_A;
                    } else if (checkpoint) {
                        r->collide = ordered & 1;
                        /* Keep the two returns in separate registers through
                           the close. Each new pair replaces the prior taps. */
                        const uint32_t a = ordered & 2 ? 0x401a4800u : 0;
                        const uint32_t b = ordered & 2 ? 0x401b4800u : 0;
                        accu_install_code((void *)(p->pair + ICL_TAP_A_FROM_PAIR), &a, sizeof a);
                        accu_install_code((void *)(p->pair + ICL_TAP_B_FROM_PAIR), &b, sizeof b);
                    } else
                        r->collide = arm ^ visit;
                    struct icl_phase_stamp *const stamps = checkpoint ? &checkpoint->phase : near ? &near->stamp[index] : NULL;
                    r->flags = icl_sweep_visit(r, slot, (icl_run)code, gate,
                                              origin ? *origin : 0, stamps, cut,
                                              checkpoint, compare, trace, dirty_bank,
                                              source ? source->stamp[index].marks : NULL, ar, f, paused,
                                              arrival ? (visit ? arms - 1 - arm : arm) % 6 : 0);
                    if (checkpoint && ((ordered & 2)
                        ? checkpoint->a - r->sample.cut.open >= checkpoint->b - r->sample.cut.open ||
                          checkpoint->b - r->sample.cut.open >= (uint32_t)icl_elapsed(r)
                        : checkpoint->a != 0 || checkpoint->b != 0))
                        r->flags |= BAD_PHASE;
                    if (!origin && slot && r->sample.cut.open - (r - 1)->next.hi > TICKS_FROM_MS(2))
                        r->flags |= BAD_PHASE;
                    ++slot;
                    p->flags |= r->flags;
                    if (r->flags && !r->sample.cut.beam) {
                        C0_WRITE_STATUS(status);
                        goto finish;
                    }
                }
                if (fill) {
                    if (hold_exit)
                        accu_install_code(ACCU_SCRATCH(idr_a), a_images[entry], IDR_HELPER_BYTES);
                    accu_install_code(b_helper, b_images[entry], IDR_HELPER_BYTES);
                    accu_install_code(b_slot, original_b, 2 * sizeof *original_b);
                }
                icl_helpers(entry, false, &p->flags);
            }
            C0_WRITE_STATUS(status);
            snapshot(&state[1]);
            for (unsigned i = 0; i < 2; ++i) {
                /* Reuse IDL1's quiet-client checks after verifying H is closed. */
                struct devices d = state[i];
                if (d.h_start != 0)
                    p->flags |= BAD_DEVICE;
                d.h_start = WINDOW_H;
                if (!device_window_ok(&d, true, p->scan, vertical))
                    p->flags |= BAD_DEVICE;
            }
            if ((state[0].refresh ^ state[1].refresh) & ~ICL_RI_BANK)
                p->flags |= BAD_DEVICE;
        }
    if (tapped) {
        const uint32_t nop = 0;
        accu_install_code((void *)(p->pair + ICL_TAP_A_FROM_PAIR), &nop, sizeof nop);
        accu_install_code((void *)(p->pair + ICL_TAP_B_FROM_PAIR), &nop, sizeof nop);
    }
    if (dirty_bank && *dirty_word != ICL_DIRTY_WORD)
        p->flags |= BAD_RETURN;
    if (!code_intact(code, image, image_bytes))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        if (pixels[i] != SCAN_WORD) {
            p->flags |= BAD_CODE;
            break;
        }
finish:
    if (p->count != rows)
        p->flags |= BAD_PHASE;
    size_t bytes = offsetof(struct icl_report, row) + p->count * sizeof(struct icl_row);
    if (origin) {
        const size_t tail_bytes = tail_header + p->count * stamp_size;
        if (p->count != rows)
            memmove(&p->row[p->count], origin, tail_bytes);
        bytes += tail_bytes;
    }
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    if (arrival)
        icl_arrival_score(result, p, arrival_tail, fill_tail, hold_exit);
    else
        icl_sweep_score(result, p, near, single, tapped, refresh, source);
}

#undef ICL_DATA
#undef ICL_CODE
