/* Delay one RD_LEN by individual RSP slots against a mapped incumbent.
   Use independent local taps before interpreting a CPU reply. */
enum {
    CGR_ID = 4132, CGR_MAGIC = 0x43475231, /* CGR1 */
    CGR_ISSUES = 8,
    CGR_STOCK_HISTORY = 15, CGR_STOCK_HISTORY_REVERSE = 16,
    CGR_REPLY_SLOT = 21,
    CGR_DISPLACEMENT_CLOCK = 2742, CGR_DISPLACEMENT_STEP = 3, CGR_DISPLACEMENT_SLOT = 16,
};
enum cgr_owner { CGR_IDLE, CGR_STOCK, CGR_TRAIN, CGR_LATE, CGR_FIRST_AGE };
static const struct crb_owner_window cgr_windows[] = {
    [CGR_IDLE] = {0, CRB_OWNER_AGE},
    [CGR_STOCK] = {1536, CRB_OWNER_AGE},
    [CGR_TRAIN] = {TRAIN_BYTES, CRB_OWNER_AGE},
    [CGR_LATE] = {TRAIN_BYTES, CRB_OWNER_AGE + 12},
    [CGR_FIRST_AGE] = {TRAIN_BYTES, CRB_OWNER_AGE - 6},
    {TRAIN_BYTES, CRB_OWNER_AGE - 4},
    {TRAIN_BYTES, CRB_OWNER_AGE - 2},
    {TRAIN_BYTES, CRB_OWNER_AGE + 2},
    {TRAIN_BYTES, CRB_OWNER_AGE + 4},
    {TRAIN_BYTES, CRB_OWNER_AGE + 6},
    {TRAIN_BYTES, CRB_OWNER_AGE + 8},
    {TRAIN_BYTES, CRB_OWNER_AGE + 10},
};
/* At issue step 3, independent DMEM and DMA_BUSY taps switch between
   consecutive slots. These edges do not timestamp the private RI grant. */
static const uint8_t cgr_publish[] = {12, 22, 22, 12, 14, 17, 19, 23, 12, 12, 12, 12};
_Static_assert(COUNT(cgr_windows) == COUNT(cgr_publish), "CGR1 release calibrations");

enum { CGR_DIAGNOSTIC_REPLY = -1 };
static const struct {
    uint16_t clock;
    int8_t close[4]; /* Parked, train step 0, other train, and later DPC. */
} cgr_edges[] = {
    {2744, {0, 0, 0, 0}},
    {2752, {4, 0, 0, 4}},
    {2764, {0, 0, 4, 0}},
    {2774, {0, 4, 0, 0}},
    {2780, {0, 0, 0, CGR_DIAGNOSTIC_REPLY}},
};

static unsigned cgr_reply_column(const struct crb_key *k)
{
    if (k->owner == CGR_IDLE)
        return 0;
    if (k->owner == CGR_LATE)
        return 3;
    return k->delay ? 2 : 1;
}

static unsigned cgr_cpu_clock(const struct crb_key *k)
{
    return 2 * k->age + 5 + k->half;
}

static void cgr_pair(struct crb_packet *p, unsigned owner, unsigned shift, unsigned clock)
{
    for (unsigned dma = 0; dma < 2; ++dma)
        crb_add(p, owner, dma, CRB_VI, CRB_WORD, (clock - 4) / 2, clock & 1 ? 0 : -1, CGR_REPLY_SLOT, shift);
}

static void cgr_visitors(struct crb_packet *p, unsigned owner, unsigned shift, unsigned dma,
                         unsigned begin, unsigned end)
{
    crb_add(p, owner, dma, CRB_NOP, CRB_OFFER, CRB_ISOLATED, 0, 1, shift);
    for (unsigned slot = begin; slot <= end; ++slot)
        for (unsigned tap = CRB_WORD; tap <= CRB_CURSOR; ++tap)
            crb_add(p, owner, dma, CRB_NOP, tap, CRB_ISOLATED, 0, slot, shift);
}

static void cgr_reply(struct crb_packet *p, unsigned owner, unsigned shift)
{
    for (unsigned clock = 2732; clock <= 2851; ++clock)
        cgr_pair(p, owner, shift, clock);
    static const uint16_t control[] = {1368, 1381, 1410, CRB_DRAINED};
    for (unsigned i = 0; i < COUNT(control); ++i)
        for (int half = -1; half <= 0; ++half)
            for (unsigned dma = 0; dma < 2; ++dma)
                for (unsigned command = CRB_NOP; command <= CRB_MI; command += 2)
                    crb_add(p, owner, dma, command, CRB_WORD, control[i], half, 21, shift);
}

static void cgr_history(struct crb_packet *p, unsigned owner, unsigned shift)
{
    static const uint16_t clocks[] = {2742, 2752, 2764, 2770, 2776, 2784, 2794, 2824, 2836, 2848};
    static const uint8_t taps[] = {8, 16, 20, 21, 24, 32, 48, 64};
    for (unsigned i = 0; i < COUNT(clocks); ++i)
        for (unsigned j = 0; j < COUNT(taps); ++j)
            for (unsigned dma = 0; dma < 2; ++dma)
                for (unsigned command = CRB_NOP; command <= CRB_VI; ++command)
                    for (unsigned observer = CRB_WORD; observer <= CRB_CURSOR; ++observer)
                        crb_add(p, owner, dma, command, observer, (clocks[i] - 4) / 2,
                                clocks[i] & 1 ? 0 : -1, taps[j], shift);
}

static void cgr_displacement(struct crb_packet *p, bool expanded)
{
    /* The original stock history already visits NOP and VI at the
       center clock and slot. Add MI and independent flanking taps. */
    for (unsigned dma = 0; dma < 2; ++dma)
        crb_add(p, CGR_STOCK, dma, CRB_NOP, CRB_OFFER, CRB_ISOLATED, 0, 1, CGR_DISPLACEMENT_STEP);
    const unsigned flank = expanded;
    for (unsigned clock = CGR_DISPLACEMENT_CLOCK - flank; clock <= CGR_DISPLACEMENT_CLOCK + flank; ++clock)
        for (unsigned slot = CGR_DISPLACEMENT_SLOT - 1; slot <= CGR_DISPLACEMENT_SLOT + 1; ++slot) {
            const bool present = expanded && clock == CGR_DISPLACEMENT_CLOCK && slot == CGR_DISPLACEMENT_SLOT;
            for (unsigned command = present ? CRB_MI : CRB_NOP; command <= CRB_MI; ++command)
                for (unsigned dma = 0; dma < 2; ++dma)
                    for (unsigned tap = CRB_WORD; tap <= CRB_CURSOR; ++tap)
                        crb_add(p, CGR_STOCK, dma, command, tap, (clock - 4) / 2,
                                clock & 1 ? 0 : -1, slot, CGR_DISPLACEMENT_STEP);
        }
}

static void cgr_compact(struct crb_packet *p)
{
    static const uint8_t owners[] = {CGR_IDLE, CGR_TRAIN, CGR_LATE};
    static const uint8_t taps[] = {1, 8, 12, 16, 20, 21, 22, 24, 32};
    for (unsigned k = 0; k < COUNT(owners); ++k) {
        const unsigned owner = owners[k];
        for (unsigned dma = 0; dma < 2; ++dma) {
            crb_add(p, owner, dma, CRB_NOP, CRB_OFFER, CRB_ISOLATED, 0, 1, 3);
            for (unsigned i = 0; i < COUNT(taps); ++i)
                for (unsigned tap = CRB_WORD; tap <= CRB_CURSOR; ++tap)
                    crb_add(p, owner, dma, CRB_NOP, tap, CRB_ISOLATED, 0, taps[i], 3);
            for (int half = -1; half <= 0; ++half)
                crb_add(p, owner, dma, CRB_MI, CRB_WORD, 1380, half, 21, 3);
            crb_add(p, owner, dma, CRB_NOP, CGR_SIGNAL_TAP, 1380, 0, 12, 3);
            for (unsigned slot = 4; slot <= 12; slot += 4)
                crb_add(p, owner, dma, CGR_POST_SIGNAL, CGR_SIGNAL_TAP, 1380, 0, slot, 3);
        }
        for (unsigned i = 0; i < COUNT(cgr_edges); ++i)
            cgr_pair(p, owner, 3, cgr_edges[i].clock);
    }
    for (unsigned i = 0; i < COUNT(cgr_edges); ++i)
        cgr_pair(p, CGR_TRAIN, 0, cgr_edges[i].clock);
    cgr_displacement(p, false);
}

static void cgr_schedule(struct crb_packet *p)
{
    static const uint8_t taps[] = {1, 4, 8, 12, 16, 20, 24, 28, 32, 40, 48, 64};
    if (!p->profile) {
        cgr_compact(p);
        return;
    }
    if (p->profile >= 19) {
        cgr_history(p, CGR_TRAIN, 0);
        return;
    }
    if (p->profile >= CGR_STOCK_HISTORY) {
        const bool stock = p->profile <= CGR_STOCK_HISTORY_REVERSE;
        cgr_history(p, stock ? CGR_STOCK : CGR_LATE, CGR_DISPLACEMENT_STEP);
        if (stock)
            cgr_displacement(p, true);
        return;
    }
    if (p->profile >= 13) {
        static const uint16_t ages[] = {1376, 1380, 1384, 1394, 1402};
        static const uint8_t signal_slots[] = {1, 4, 8, 12, 16, 20, 24, 32, 48};
        for (unsigned owner = CGR_IDLE; owner <= CGR_LATE; ++owner)
            for (unsigned i = 0; i < COUNT(ages); ++i)
                for (int half = -1; half <= 0; ++half)
                    for (unsigned j = 0; j < COUNT(signal_slots); ++j)
                        for (unsigned dma = 0; dma < 2; ++dma)
                            crb_add(p, owner, dma, CGR_POST_SIGNAL, CGR_SIGNAL_TAP, ages[i],
                                    half, signal_slots[j], 3);
        for (unsigned owner = CGR_IDLE; owner <= CGR_LATE; ++owner)
            for (unsigned j = 0; j < COUNT(signal_slots); ++j)
                for (unsigned dma = 0; dma < 2; ++dma)
                    crb_add(p, owner, dma, CRB_NOP, CGR_SIGNAL_TAP, 1384, 0, signal_slots[j], 3);
        return;
    }
    if (p->profile >= 11) {
        for (unsigned owner = CGR_FIRST_AGE; owner < COUNT(cgr_windows); ++owner)
            cgr_visitors(p, owner, 3, 1, 1, 36);
        return;
    }
    if (p->profile >= 9) {
        for (unsigned owner = CGR_IDLE; owner <= CGR_LATE; ++owner)
            for (unsigned dma = 0; dma < 2; ++dma)
                cgr_visitors(p, owner, 3, dma, 1, 36);
        return;
    }
    if (p->profile >= 7) {
        cgr_reply(p, CGR_IDLE, 3);
        cgr_reply(p, CGR_STOCK, 3);
        cgr_reply(p, CGR_LATE, 3);
        return;
    }
    if (p->profile >= 3) {
        const unsigned start = p->profile >= 5 ? 4 : 0;
        for (unsigned shift = start; shift < start + 4; ++shift)
            cgr_reply(p, CGR_TRAIN, shift);
        return;
    }
    for (unsigned owner = CGR_IDLE; owner <= CGR_LATE; ++owner)
        for (unsigned shift = 0; shift < CGR_ISSUES; ++shift) {
            crb_add(p, owner, 1, CRB_NOP, CRB_OFFER, CRB_ISOLATED, 0, 1, shift);
            for (unsigned i = 0; i < COUNT(taps); ++i)
                for (unsigned tap = CRB_WORD; tap <= CRB_CURSOR; ++tap)
                    crb_add(p, owner, 1, CRB_NOP, tap, CRB_ISOLATED, 0, taps[i], shift);
        }
}

static unsigned cgr_signal_grade(const struct crb_row *r)
{
    const struct crb_key *const k = &r->key;
    const bool signal = !!(r->local & SP_STATUS_SIG2);
    bool expected;
    if (k->command == CRB_NOP)
        expected = false;
    else if ((k->age == 1376 && k->slot == 1) ||
             (k->age == 1402 && k->slot == 48))
        expected = true;
    else if (k->age == 1402 && k->slot == 1)
        expected = false;
    else if (k->age == 1380 && k->slot >= 4 && k->slot <= 12) {
        const bool waiting = k->dma && !k->half && (k->owner == CGR_STOCK || k->owner == CGR_TRAIN);
        expected = k->slot == 12 || (k->slot == 8 && !waiting);
    } else if (k->age == 1394 && k->slot >= 20 && k->slot <= 32) {
        expected = k->slot == 32 || (k->slot == 24 && k->dma &&
                                    (k->owner == CGR_IDLE || k->owner == CGR_LATE));
    } else
        return 0;
    return signal == expected ? 0 : BAD_WORD;
}

static unsigned cgr_local_grade(const struct crb_row *r)
{
    const struct crb_key *const k = &r->key;
    const struct tc_trace *const t = &r->time;
    if (t->pi.hi - t->pi.lo != 3 || t->sp.hi - t->sp.lo != 3)
        return BAD_PHASE;
    if (k->observer == CGR_SIGNAL_TAP)
        return cgr_signal_grade(r);
    if (k->observer == CRB_OFFER) {
        const unsigned marker = k->delay < 2 ? 1378 : 1382;
        if (t->marker.lo - t->open[2] != marker || t->marker.hi - t->marker.lo != 7)
            return BAD_PHASE;
    }
    if (k->command != CRB_NOP || k->age != CRB_ISOLATED || k->delay != 3)
        return 0;
    const bool busy = k->dma && k->slot < cgr_publish[k->owner];
    if (k->observer == CRB_WORD && r->local != (k->dma && !busy ? SP_HIGH : GUARD))
        return BAD_WORD;
    if (k->observer == CRB_BUSY && !!(r->local & SP_STATUS_DMA_BUSY) != busy)
        return BAD_SP;
    if (k->observer == CRB_CURSOR && k->owner <= CGR_LATE) {
        /* Distinguish earlier/later progress from a matching sample at
           the shared plateau. A later equal cursor cannot rule out
           divergent progress earlier in the request's lifetime. */
        static const struct {
            unsigned slot;
            uint16_t parked, train[2], late[2];
        } cursor[] = {
            {8, 0x1080, {0x1508, 0x1510}, {0x14e0, 0x14e0}},
            {16, 0x1080, {0x1530, 0x1530}, {0x14e0, 0x14e0}},
            {21, 0x1080, {0x1530, 0x1530}, {0x14f0, 0x14e0}},
            {22, 0x1080, {0x1530, 0x1530}, {0x14f8, 0x14e0}},
            {32, 0x1080, {0x1548, 0x1530}, {0x1530, 0x1508}},
        };
        for (unsigned i = 0; i < COUNT(cursor); ++i)
            if (k->slot == cursor[i].slot) {
                const unsigned at = k->owner == CGR_IDLE ? cursor[i].parked :
                                    k->owner == CGR_LATE ? cursor[i].late[k->dma] : cursor[i].train[k->dma];
                return r->local == PAGE_A + at ? 0 : BAD_DP;
            }
    }
    return 0;
}

static unsigned cgr_displacement_grade(const struct crb_row *r)
{
    const struct crb_key *const k = &r->key;
    const bool vi = k->command == CRB_VI && cgr_cpu_clock(k) == CGR_DISPLACEMENT_CLOCK;
    const bool published = vi && k->dma;

    if (k->observer == CRB_WORD)
        return r->local == (published ? SP_HIGH : GUARD) ? 0 : BAD_WORD;
    if (k->observer == CRB_BUSY)
        return !!(r->local & SP_STATUS_DMA_BUSY) == (k->dma && !published) ? 0 : BAD_SP;

    /* The sham VI read still changes the earlier cursor by one
       qword at slot 15. The adjacent sham taps reach 0x1d1530. */
    const unsigned cursor = published ? 0x1d14e0 :
                            vi && k->slot == CGR_DISPLACEMENT_SLOT - 1 ? 0x1d1528 : 0x1d1530;
    return r->local == cursor ? 0 : BAD_DP;
}

static void cgr_report(struct accu_result *result, struct crb_packet *p)
{
    if (result->kind == ACCU_FAULT)
        return;
    const bool stock_history = p->profile == CGR_STOCK_HISTORY || p->profile == CGR_STOCK_HISTORY_REVERSE;
    const bool displacement = !p->profile || stock_history;
    uint32_t observed[3][3] = {{0}};
    unsigned offers = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        struct crb_row *const r = &p->rows[i];
        const struct crb_key *const k = &r->key;
        r->flags |= cgr_local_grade(r);
        if (displacement && k->owner == CGR_STOCK && k->delay == CGR_DISPLACEMENT_STEP) {
            const unsigned clock = cgr_cpu_clock(k) - (CGR_DISPLACEMENT_CLOCK - 1);
            const unsigned slot = k->slot - (CGR_DISPLACEMENT_SLOT - 1);
            if (k->observer == CRB_OFFER)
                offers |= 1u << k->dma;
            if (clock < COUNT(observed) && slot < COUNT(observed[0]) &&
                k->command <= CRB_MI && k->observer <= CRB_CURSOR) {
                const unsigned arm = (2 * k->command + k->dma) * 3 + k->observer;
                if (observed[clock][slot] & (1u << arm))
                    r->flags |= BAD_SETUP;
                observed[clock][slot] |= 1u << arm;
                r->flags |= cgr_displacement_grade(r);
            }
        }
        p->flags |= r->flags;
    }
    if (displacement) {
        /* Each cut needs all three independent taps for every command
           and SP mask, along with both matched offer-side controls. */
        const unsigned flank = stock_history;
        if (offers != 3)
            p->flags |= BAD_SETUP;
        for (unsigned clock = 1 - flank; clock <= 1 + flank; ++clock)
            for (unsigned slot = 0; slot < COUNT(observed[0]); ++slot)
                if (observed[clock][slot] != (1u << (3 * 2 * 3)) - 1)
                    p->flags |= BAD_SETUP;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;

    for (unsigned i = 0; i < p->count; ++i) {
        const struct crb_row *const dry = &p->rows[i];
        const struct crb_key *const k = &dry->key;
        crb_score(result, dry);
        /* Only the reply sweep schedules adjacent sham/active rows.
           The displacement schedule groups independent local taps. */
        if (p->profile >= 9 || k->command != CRB_VI || k->observer != CRB_WORD ||
            k->slot != CGR_REPLY_SLOT || k->dma)
            continue;
        const struct crb_row *const active = &p->rows[i + 1];
        if (i + 1 >= p->count || !active->key.dma || active->key.command != CRB_VI ||
            active->key.owner != k->owner || active->key.delay != k->delay ||
            cgr_cpu_clock(&active->key) != cgr_cpu_clock(k)) {
            p->flags |= BAD_SETUP;
            accu_exact(result, p->flags, 0);
            return;
        }
        for (unsigned edge = 0; edge < COUNT(cgr_edges); ++edge) {
            const int expected = cgr_edges[edge].close[cgr_reply_column(k)];
            if (cgr_edges[edge].clock == cgr_cpu_clock(k) && expected != CGR_DIAGNOSTIC_REPLY)
                accu_timing_check(result, (int)crb_close(active) - (int)crb_close(dry), expected, expected);
        }
    }
}

static void cbus_retry(struct accu_result *result)
{
    static const struct crb_scope scope = {
        .id = CGR_ID, .magic = CGR_MAGIC, .last_profile = 20, .shift_rsp = true,
        .windows = cgr_windows, .schedule = cgr_schedule, .report = cgr_report,
    };
    crb_run(result, &scope);
}

static const struct accu_parameter_range cgr_ranges[] = {
    {1, 2, 1, "RSP request issue and mapped DPC service in reciprocal order"},
    {3, 6, 1, "VI reply at each CPU clock across eight SP issue slots"},
    {7, 8, 1, "Matched SP issue with independently changed DPC progress"},
    {9, 10, 1, "Independent word, BUSY and DPC cursor taps"},
    {11, 12, 1, "Remaining service across DPC launch offsets"},
    {13, 14, 1, "Independent RSP visibility of the CPU SIG2 command"},
    {15, 18, 1, "Matched VI and NOP controls with independent local histories"},
    {19, 20, 1, "Matched local histories at the first SP issue slot"},
};
static const struct accu_parameters cgr_parameters = {.ranges = cgr_ranges, .range_count = COUNT(cgr_ranges)};
const struct accu_test_meta accu_meta_4132 = {.parameters = &cgr_parameters};
