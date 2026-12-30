#define IFA_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.480.si_imem_admission")))

enum {
    IFA_MAGIC = 0x49464131, /* IFA1 */
};
enum {
    IFA_CACHED_LW, IFA_IMEM_LW, IFA_IMEM_SHAM,
    IFA_FINE = 15, IFA_SWEEP = IFA_FINE + 2, IFA_ROWS = 6 * IFA_SWEEP,
    IFA_VI_H_TOTAL = 2047,
    IFA_LAST_ELIGIBLE_ENTRY = 1019,
    IFA_CACHED_DISPATCH = 16, IFA_IMEM_DISPATCH = 101, IFA_SHAM_TAIL = 63,
    IFH_BUCKETS = 3, IFH_ROWS = 4 * IFH_BUCKETS,
    IFH_QUIET = IFH_BUCKETS - 1,
    IFE_ROWS = 16, IFE_QUIET_PAIR = 6,
    IFA_ATTEMPTS = 2, IFA_INCOMPLETE = 1 << 5,
    IFM_TARGET = 1, IFM_QUIET_FIRST = 2, IFM_UNRESOLVED_GUARD = 4,
    IFM_GUARD_DELAY_SHIFT = 8, IFM_TARGET_LIMIT = 0x18000,
};

struct ifa_live {
    struct dlh_live train;
    uint32_t bank_old[2], bank_now[3], store_close, tag_before, tag_after;
    uint32_t entry, use, worker, dependent;
};

struct ifa_row {
    uint32_t arm, position, age, error, flags, phase;
    struct dlh_bus before, after;
    struct ifa_live live;
    uint32_t entry_age, reference_slot, expected[DLH_READS];
};

struct ifa_packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed, htotal;
    uint32_t pif[2][WORDS];
    struct prb_group witness;
    struct ifa_row rows[IFA_ROWS];
};

struct ifh_live {
    struct ifa_live base;
    uint32_t edge_lo, edge_hi, edge_ri, age;
    int32_t goal_lo, goal_hi;
    uint32_t late, position, history76[2], fixed_age, limit;
    uint32_t sparse, shift[2], fallback;
    uint32_t suffixes, no_bank, last_bank, rejection;
    uint32_t rejected_guard, slot_mask, match_half, padding;
};

struct ifa_attempt {
    uint32_t steps, error, limit, sparse, origin;
    uint32_t last_guard[3], last_bank, suffixes, no_bank, rejection, rejected_guard;
};

struct ifa_search {
    uint32_t count;
    struct ifa_attempt attempt[IFA_ATTEMPTS];
};

struct ifa_quiet_cut {
    uint32_t edge_lo, edge_hi, edge_ri, qualified;
    int32_t goal_lo, goal_hi;
    struct prb_group phase;
};

struct ifh_cut {
    uint32_t edge_lo, edge_hi, edge_ri, late;
    int32_t goal_lo, goal_hi;
    uint32_t begin, count, anchor[4];
    uint32_t marker[IFH_MARKERS][IFH_MARKER_BYTES / 4];
    struct prb_group phase;
};

struct ifl_bank_header {
    uint32_t begin, count, anchor[4];
};

typedef uint32_t ifl_bank_marker[IFH_MARKER_BYTES / 4];

struct ifl_bank_train {
    struct ifl_bank_header header;
    ifl_bank_marker marker[IFL_GROUPS * IFL_MARKERS];
};

struct ifm_bank_train {
    struct ifl_bank_header header;
    ifl_bank_marker marker[IFL_TURN_GROUPS * IFL_MARKERS];
};

/* Each cell presents the same opening to all three arms. The +384
   setting for position 76 keeps two adjacent eligible reply words. */
static const struct {
    uint8_t position, slot, half;
    int16_t shift, lower, upper;
} ifm_cases[] = {
    {75, 0, 0, -3, -48, -39}, {75, 0, 1, 0, -48, -39}, {75, 0, 0, 3, -48, -39},
    {75, 2, 0, -3, -48, -39}, {75, 2, 1, 0, -48, -39}, {75, 2, 0, 3, -48, -39},
    {75, 0, 0, 0, -45, -34}, {75, 2, 0, 0, -45, -34},
    {76, 2, 1, 384, -16, -5},
    {75, 0, 1, 0, 1160, 1490}, {75, 2, 1, 0, 1160, 1490},
};
enum { IFM_ROWS = 3 * (sizeof ifm_cases / sizeof ifm_cases[0]) };

_Static_assert(offsetof(struct ifh_live, edge_lo) == IFH_EDGE_LO &&
               offsetof(struct ifh_live, goal_lo) == IFH_GOAL_LO &&
               offsetof(struct ifh_live, late) == IFH_LATE &&
               offsetof(struct ifh_live, history76) == IFH_HISTORY76 &&
               offsetof(struct ifh_live, fixed_age) == IFH_FIXED_AGE &&
               offsetof(struct ifh_live, limit) == IFH_LIMIT &&
               offsetof(struct ifh_live, sparse) == IFH_SPARSE &&
               offsetof(struct ifh_live, shift) == IFH_SHIFT75 &&
               offsetof(struct ifh_live, fallback) == IFH_FALLBACK &&
               offsetof(struct ifh_live, suffixes) == IFH_SUFFIXES &&
               offsetof(struct ifh_live, last_bank) == IFH_LAST_BANK &&
               offsetof(struct ifh_live, rejection) == IFH_REJECTION &&
               offsetof(struct ifh_live, rejected_guard) == IFH_REJECTED_GUARD &&
               offsetof(struct ifh_live, slot_mask) == IFH_SLOT_MASK &&
               offsetof(struct ifh_live, match_half) == IFM_HALF &&
               sizeof(struct ifh_live) == IFH_LIVE_BYTES &&
               IFH_LIVE_BYTES % 16 == 0 &&
               IFE_ROWS * (sizeof(struct ifh_cut) + sizeof(struct ifa_row) + sizeof(struct ifa_search) +
                           sizeof(struct ifl_bank_train)) +
                   offsetof(struct ifa_packet, rows) <= sizeof(struct ifa_packet) &&
               IFH_BANK_CODE + 0x800 <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET + ACCU_probe_packet_BYTES,
               "IFH1 paired BANK cuts use the IFA1 packet reservation");

_Static_assert(offsetof(struct ifa_live, bank_old) == IFA_BANK &&
               offsetof(struct ifa_live, entry) == IFA_ENTRY &&
               offsetof(struct ifa_live, worker) == IFA_WORKER &&
               offsetof(struct ifa_live, dependent) == IFM_DEPENDENT &&
               sizeof(struct ifa_live) == IFA_LIVE_BYTES && !(IFA_LIVE_BYTES & 15) &&
               sizeof(struct ifa_packet) + IFA_ROWS * (sizeof(struct ifa_quiet_cut) + sizeof(struct ifa_search)) <=
                   IFA_LIVE - (ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET) &&
               IFA_LIVE + IFH_LIVE_BYTES <= IFA_CODE &&
               IFA_CODE + IFA_CODE_BYTES <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET + ACCU_probe_packet_BYTES,
               "IFA1 captures must leave the hot scratch code and record intact");

_Static_assert(IFM_ROWS * (sizeof(struct ifa_row) + sizeof(struct ifa_quiet_cut) +
                          sizeof(struct ifa_search) + sizeof(struct ifm_bank_train)) +
                   offsetof(struct ifa_packet, rows) <=
               IFA_LIVE - (ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET),
               "Matched-turn capture and warmed live record are disjoint");

extern const uint32_t ifh_image[], ifh_image_end[], ifa_dispatch[], ifh_bank_image[], ifh_bank_end[];
extern const uint32_t ifl_bank_image[], ifl_bank_end[];
extern const uint32_t ifm_image[], ifm_image_end[], ifm_workers[2][8];
extern const uint32_t ift_bank_image[], ift_bank_end[];
typedef unsigned ifa_runner(struct ifa_live *, unsigned, uint32_t, uint32_t);

static IFA_TEXT bool ifa_restore_sp(void)
{
    volatile struct pfr_sp_save *const saved = pfr_saved_sp();
    if (!saved->active)
        return true;
    volatile uint32_t *const imem = (void *)PFR_IMEM;
    for (unsigned i = 0; i < 8; ++i)
        imem[i] = saved->words[1][i];
    fence();
    for (unsigned i = 0; i < 8; ++i)
        if (imem[i] != saved->words[1][i])
            return false;
    saved->active = false;
    return true;
}

static IFA_TEXT void ifa_cleanup(void)
{
    struct accu_result refresh = {0};
    accu_refresh_fault();
    ifa_restore_sp();
    accu_refresh_cleanup(&refresh);
    accu_probe_restore_video();
}

static IFA_TEXT void ifa_close_vector(uint32_t expected[DLH_READS], unsigned position,
                                      unsigned entry_age, unsigned tail)
{
    const int guard = (int)position - DLH_SLOT_ZERO;
    const int delta = (int)entry_age - IFA_LAST_ELIGIBLE_ENTRY;
    int slot = pxs_next(guard + 1 + (delta + DLH_PERIOD - 1) / DLH_PERIOD);
    for (unsigned i = 0; i < DLH_READS; ++i) {
        expected[i] = DLH_PERIOD * (DLH_SERVICE * (i + 1) + slot - guard) + (i == 0 ? tail : 0);
        slot = pxs_next(slot + 1);
    }
}

static IFA_TEXT bool ifa_quiet_window(struct ifh_live *h, const struct ifa_row *r)
{
    const bool cached = r->arm == IFA_CACHED_LW;
    const unsigned first_entry = r->age + (cached ? IFA_CACHED_DISPATCH : IFA_IMEM_DISPATCH);
    const unsigned last_entry = first_entry + (cached ? 0 : 2);
    const int nominal = (r->age + IFA_IMEM_DISPATCH + 2) / 2;
    uint32_t early[DLH_READS], late[DLH_READS];
    ifa_close_vector(early, r->position, first_entry, cached ? 2 : 59);
    ifa_close_vector(late, r->position, last_entry, cached ? 2 : 61);

    /* Keep a horizontal opportunity away from the whole entry path,
       each predicted return and the next read issued from each return.
       Both first-slot predictions are allowed in this scheduling step.
       The exact grader still selects one from the realized entry. */
    int run = 0, best = 0;
    for (int phase = nominal + 100; phase < IFH_PERIOD - 96; ++phase) {
        bool safe = true;
        for (unsigned i = 0; r->arm != IFA_IMEM_SHAM && i < DLH_READS; ++i) {
            const int a = (phase + IFH_PERIOD - (int)(early[i] / 2 % IFH_PERIOD)) % IFH_PERIOD;
            const int b = (phase + IFH_PERIOD - (int)(late[i] / 2 % IFH_PERIOD)) % IFH_PERIOD;
            safe &= a >= 112 && b >= 112 && a < IFH_PERIOD - 64 && b < IFH_PERIOD - 64;
        }
        run = safe ? run + 1 : 0;
        if (run > best) {
            best = run;
            h->goal_lo = phase - run + 1 - nominal;
            h->goal_hi = phase + 1 - nominal;
        }
    }
    return best >= 96;
}

static IFA_TEXT bool ifa_grade_slots(struct ifa_row *r, const uint32_t reference[3])
{
    const struct dlh_sample *const samples = r->live.train.sample;
    const bool cached = r->arm == IFA_CACHED_LW;
    const unsigned dispatch = cached ? IFA_CACHED_DISPATCH :
        IFA_IMEM_DISPATCH + (3 - r->phase % 3) % 3;
    const unsigned opening_half = puc_half(samples[0].open);
    r->entry_age = puc_clocks(reference, samples[0].open) + dispatch;

    /* The register-copy control measures dispatch plus a 63-clock
       entry-to-close tail (PFR1). Each IMEM dispatch lands on the
       next three-clock entry. Check the independently captured entry
       Count against that placement before grading the PIF timeline. */
    if (r->live.entry - samples[0].open[0] != (opening_half + dispatch) / 2)
        return false;
    if (r->arm == IFA_IMEM_SHAM) {
        r->expected[0] = r->entry_age + IFA_SHAM_TAIL;
        return puc_clocks(reference, samples[0].close) == (int)r->expected[0];
    }

    /* The cutoff is an observed worker-entry age from the preceding
       guard reply. A DRAM instruction can step across it by one CPU
       clock. The IMEM path advances in steps of three CPU clocks.
       Advance the nominal offer independently of the observed close. */
    const int delta = (int)r->entry_age - IFA_LAST_ELIGIBLE_ENTRY;
    if (delta <= -DLH_PERIOD || delta > 4 * DLH_PERIOD)
        return false;
    if (!cached && r->reference_slot == 1)
        return true; /* This absolute IMEM return phase is still observational. */
    const unsigned tail = cached ? 2 : 59 - r->reference_slot + (r->reference_slot ? 3 : 0);
    ifa_close_vector(r->expected, r->position, r->entry_age, tail);
    bool matched = true;
    for (unsigned i = 0; i < DLH_READS; ++i)
        matched &= puc_clocks(reference, samples[i].close) == (int)r->expected[i];
    return matched;
}

static IFA_TEXT unsigned ifa_grade(struct ifa_row *r, const struct prb_group *w,
                                  unsigned limit, bool quiet)
{
    const struct ifa_live *const t = &r->live;
    const struct dlh_live *const h = &t->train;
    if (r->error == DLH_NO_HISTORY)
        return IFA_INCOMPLETE;
    if (r->error)
        return r->error == DLH_PAYLOAD_ERROR ? DLH_DATA_ERROR : DLH_ACQUIRE;
    if (h->steps >= limit)
        return DLH_ACQUIRE;
    const uint32_t *const reference = dlh_reference(h, r->position - DLH_CONTROL_HISTORY);
    if (!reference)
        return DLH_ACQUIRE;

    /* The first read is from the original PFR1 entry. The warmed
       caller captures the closing triplet even for the copy sham. */
    const struct dlh_sample *const first = &h->sample[0];
    if (!puc_taps(first->open) || !puc_taps(first->close))
        return DLH_PHASE;
    const int age = puc_clocks(reference, first->open);
    const uint32_t tag = ((IFA_RETURN_PC & 0x1ffff000u) >> 4) | 0x80;
    r->phase = (2 * ((first->open[0] - w->origin) % 3) + puc_half(first->open)) % 6;
    r->reference_slot = (2 * ((reference[0] - w->origin) % 3) + puc_half(reference)) % 3;
    unsigned flags = 0;
    if (age != (int)r->age || t->entry - first->open[2] > 128 ||
        first->close[0] - t->entry > 4096 ||
        (t->tag_before & 0xffffffc0u) != tag || (t->tag_after & 0xffffffc0u) != tag ||
        (t->bank_old[1] ^ t->bank_now[2]) != DLH_RI_BANK ||
        t->bank_now[1] - t->bank_old[0] >= IFA_BANK_DEADLINE ||
        h->pause_start - t->bank_now[1] < IFA_BANK_SETTLE ||
        t->store_close - t->bank_old[0] >= IFA_BANK_DEADLINE + 48 ||
        (h->ri_before ^ h->ri_paused) != DLH_RI_ENABLE ||
        first->open[0] - t->store_close < 224 ||
        h->pause_end - h->pause_start > 10000)
        flags |= DLH_PHASE;
    if (t->use != h->payload)
        flags |= DLH_DATA_ERROR;
    const uint32_t *prior = reference;
    for (unsigned i = 0; i < DLH_READS; ++i) {
        const struct dlh_sample *const s = &h->sample[i];
        if (s->data != h->payload)
            flags |= DLH_DATA_ERROR;
        if (!puc_taps(s->open) || !puc_taps(s->close) ||
            puc_clocks(s->open, s->close) <= 0 ||
            (i && (puc_clocks(prior, s->open) < 8 || puc_clocks(prior, s->open) >= DLH_PERIOD)))
            flags |= DLH_PHASE;
        prior = s->close;
    }
    if (!(flags & DLH_PHASE) && quiet && !ifa_grade_slots(r, reference))
        flags |= DLH_PATH;
    return flags;
}

static IFA_TEXT bool ifa_bank_window(const struct ifa_live *t, uint32_t edge_lo, uint32_t edge_hi,
                                     uint32_t edge_ri, int *lo, int *hi)
{
    const struct dlh_live *const train = &t->train;
    const uint32_t span = edge_hi - edge_lo;
    const uint32_t edge_center = edge_lo + span / 2;
    const uint32_t reference = train->guard[train->steps % DLH_GUARDS].close[0];
    const unsigned lines = (reference - edge_center) / IFH_PERIOD + 1;
    if (lines > IFH_EDGE_LINES || span > 64)
        return false;
    const uint32_t bank_before = edge_ri ^ ((lines - 1) & 1 ? DLH_RI_BANK : 0);
    const uint32_t open = train->sample[0].open[0];
    *lo = (int32_t)(edge_lo + lines * IFH_PERIOD - open);
    *hi = (int32_t)(edge_hi + lines * IFH_PERIOD - open);
    return bank_before == train->ri_before;
}

static IFA_TEXT bool ifa_check_bank(const struct ifh_live *t, bool quiet, bool allow_outside_target)
{
    int lo, hi;
    if (!ifa_bank_window(&t->base, t->edge_lo, t->edge_hi, t->edge_ri, &lo, &hi))
        return false;
    const int midpoint = lo + (hi - lo) / 2 - 51;
    return (!quiet || lo >= 102) &&
        (allow_outside_target || (midpoint >= t->goal_lo - 1 && midpoint <= t->goal_hi));
}

static IFA_TEXT void ifh_keep_plan(struct ifh_cut *b, const struct ifh_live *t)
{
    b->edge_lo = t->edge_lo;
    b->edge_hi = t->edge_hi;
    b->edge_ri = t->edge_ri;
    b->late = t->late;
    b->goal_lo = t->goal_lo;
    b->goal_hi = t->goal_hi;
}

static IFA_TEXT bool ifl_read_bank(struct ifl_bank_header *b, ifl_bank_marker *marker,
                                 unsigned count, unsigned bytes, uint32_t ri)
{
    for (unsigned i = 0; i < bytes; i += 32)
        asm volatile ("cache 0x14,0(%0)" :: "r"(IFL_BANK_CODE + i) : "memory");
    b->begin = count_now();
    unsigned (*const mark)(ifl_bank_marker *, uint32_t *, unsigned) = (void *)IFL_BANK_CODE;
    b->count = mark(marker, b->anchor, count);
    if (b->count != count || b->anchor[1] - b->anchor[0] > 128)
        return false;
    const uint32_t start = b->begin;
    uint32_t last = start;
    for (unsigned i = 0; i < b->count; ++i) {
        const uint32_t *const m = marker[i];
        if (!(last - start < m[0] - start && m[0] - start < m[2] - start &&
              m[2] - start < m[5] - start && m[5] - start < m[7] - start &&
              m[7] - start < b->anchor[3] - start) ||
            m[3] - m[2] - 1 > 1 || m[6] - m[5] - 1 > 1 ||
            ((m[1] ^ ri) & ~DLH_RI_BANK) || ((m[1] ^ m[4]) & ~DLH_RI_BANK) ||
            ((m[1] ^ m[8]) & ~DLH_RI_BANK))
            return false;
        last = m[7];
    }
    return true;
}

static IFA_TEXT bool ifl_bank_train(struct ifl_bank_train *b, uint32_t ri)
{
    return ifl_read_bank(&b->header, b->marker, IFL_GROUPS * IFL_MARKERS,
                         4 * (ifl_bank_end - ifl_bank_image), ri);
}

static IFA_TEXT bool ifh_capture_bank(struct ifh_cut *b, const struct ifh_live *t, bool quiet)
{
    /* The same read-only sampler as BLH1 runs after refresh resumes.
       It projects the measured edge independently of the IMEM return. */
    const unsigned bytes = 4 * (ifh_bank_end - ifh_bank_image);
    for (unsigned i = 0; i < bytes; i += 32)
        asm volatile ("cache 0x14,0(%0)" :: "r"(IFH_BANK_CODE + i) : "memory");
    b->begin = count_now();
    unsigned (*const sample)(uint32_t *, uint32_t *) = (void *)IFH_BANK_CODE;
    b->count = sample(b->marker[0], b->anchor);
    if (!ifa_check_bank(t, quiet, !quiet && t->base.train.steps >= t->fallback) ||
        b->begin - t->base.train.pause_end >= 8192 || b->count != IFH_MARKERS ||
        b->anchor[1] - b->anchor[0] > 128)
        return false;
    for (unsigned i = 0; i < IFH_MARKERS; ++i) {
        const uint32_t *const r = b->marker[i];
        const uint32_t start = b->begin;
        if (!(r[0] - start && r[0] - start < r[2] - start && r[2] - start < r[5] - start &&
              r[5] - start < r[7] - start && r[7] - start < b->anchor[3] - start) ||
            r[3] != r[2] + 1 || r[6] - r[5] - 1 > 1 ||
            ((r[1] ^ b->edge_ri) & ~DLH_RI_BANK) ||
            ((r[1] ^ r[4]) & ~DLH_RI_BANK) || ((r[1] ^ r[8]) & ~DLH_RI_BANK))
            return false;
    }
    return true;
}

static IFA_TEXT bool ifa_same_bus(const struct dlh_bus *before, const struct dlh_bus *after)
{
    return dlh_quiet(after) && before->si == after->si &&
        !((before->mi ^ after->mi) & MI_SI) && before->dram == after->dram &&
        before->mask == after->mask && before->sp_pc == after->sp_pc &&
        !((before->ri ^ after->ri) & ~DLH_RI_BANK);
}

static IFA_TEXT unsigned ifa_attempt(struct ifh_live *h, struct ifa_search *search, bool exact_history)
{
    const unsigned entry = h->position - DLH_CONTROL_HISTORY;
    const unsigned error = ((ifa_runner *)IFA_CODE)(&h->base, h->fixed_age,
        pxs_history[entry][exact_history ? 1 : 0], pxs_history[entry][1]);
    const struct dlh_live *const train = &h->base.train;
    const uint32_t *const last = train->guard[train->steps % DLH_GUARDS].close;
    search->attempt[search->count++] = (struct ifa_attempt){
        .steps = train->steps + 1, .error = error, .limit = h->limit, .sparse = h->sparse,
        .origin = train->origin, .last_guard = {last[0], last[1], last[2]},
        .last_bank = h->last_bank, .suffixes = h->suffixes, .no_bank = h->no_bank,
        .rejection = h->rejection, .rejected_guard = h->rejected_guard,
    };
    return error;
}

static IFA_TEXT unsigned ife_shift(unsigned position)
{
    /* Advancing 96 CPU clocks keeps the three-clock launch residue and
       moves the BANK phase by 48 Count (VR4300 UM §6.3.3). Only use a
       second age with two distinct adjacent eligible reply slots. */
    const int guard = (int)position - DLH_SLOT_ZERO;
    for (int shift = 1; shift <= 4; ++shift) {
        const int slot = guard + 1 + shift;
        if (pxs_next(slot) == slot && pxs_next(slot + 1) == slot + 1)
            return shift * (DLH_PERIOD / 2);
    }
    return 0;
}

static IFA_TEXT bool ifm_install_worker(unsigned arm)
{
    const uint32_t *const image = ifm_workers[arm != IFA_IMEM_SHAM];
    if (arm == IFA_CACHED_LW) {
        accu_install_code((void *)IFA_CACHED, image, sizeof ifm_workers[0]);
        return true;
    }
    volatile uint32_t *const imem = (void *)PFR_IMEM;
    for (unsigned i = 0; i < 8; ++i)
        imem[i] = image[i];
    fence();
    for (unsigned i = 0; i < 8; ++i)
        if (imem[i] != image[i])
            return false;
    return true;
}

static IFA_TEXT int ifm_guard_delay(const struct dlh_live *t, int lo, int hi)
{
    const uint32_t *const reference = t->guard[t->steps % DLH_GUARDS].close;
    const uint32_t open = t->sample[0].open[0];
    /* A guard close can itself be delayed by BANK. Find a recent
       reference that clears both ends of the independent bracket.
       The verified history spans whole serial words between guards. */
    for (unsigned i = 0; i != 4; ++i) {
        const uint32_t *const guard = t->guard[(t->steps - i) % DLH_GUARDS].close;
        int phase = (lo + (int32_t)(open - guard[0])) % IFH_PERIOD;
        if (phase < 0)
            phase += IFH_PERIOD;
        if (phase >= 112 && phase + hi - lo <= IFH_PERIOD - 112) {
            const int elapsed = puc_clocks(guard, reference);
            return elapsed - DLH_PERIOD * ((elapsed + DLH_PERIOD / 2) / DLH_PERIOD);
        }
    }
    return -1;
}

static IFA_TEXT unsigned ifm_grade(struct ifa_row *r, struct ifa_quiet_cut *q, unsigned cell)
{
    const unsigned pair = cell / 3;
    const struct ifa_live *const t = &r->live;
    const struct dlh_sample *const first = &t->train.sample[0];
    const bool cached = r->arm == IFA_CACHED_LW;
    const unsigned dispatch = cached ? IFA_CACHED_DISPATCH : IFA_IMEM_DISPATCH + 2;
    const unsigned half = puc_half(first->open);
    const int entry_lo = 2 * (int32_t)(t->entry - first->open[0]) - (int)half;
    const int dependent_lo = 2 * (int32_t)(t->dependent - first->open[0]) - (int)half;
    const int returned = puc_clocks(first->open, first->close);
    const unsigned primary_age = 916 - ifm_cases[pair].slot + ifm_cases[pair].shift + (cached ? 87 : 0);
    const unsigned alternate = ifm_cases[pair].position == 75 && q->goal_lo < 0 ? 2 * ife_shift(75) : 0;
    q->qualified = 0;
    r->expected[0] = 0;

    if (r->position != ifm_cases[pair].position || r->reference_slot != ifm_cases[pair].slot ||
        (r->age != primary_age && r->age != primary_age + alternate) ||
        half != (ifm_cases[pair].half ^ cached) || r->phase % 3 != 1 ||
        entry_lo + 1 < (int)dispatch || dependent_lo + 1 < entry_lo + 3 ||
        dependent_lo >= returned)
        return DLH_PHASE;
    r->entry_age = r->age + dispatch; /* Nominal opening, before any SP fetch delay. */

    int bank_lo, bank_hi;
    if (!ifa_bank_window(t, q->edge_lo, q->edge_hi, q->edge_ri, &bank_lo, &bank_hi))
        return DLH_PHASE;
    const int midpoint = bank_lo + (bank_hi - bank_lo) / 2 - (int)((half + dispatch) / 2);
    if (midpoint >= q->goal_lo - 1 && midpoint <= q->goal_hi)
        q->qualified |= IFM_TARGET;

    const bool dry = r->arm == IFA_IMEM_SHAM;
    const int delay = ifm_guard_delay(&t->train, bank_lo, bank_hi);
    if (delay < 0 || delay % 3) {
        /* The absolute PFR1 tails were calibrated for the original
           three-clock residue. Keep other guard offsets observational. */
        q->qualified |= IFM_UNRESOLVED_GUARD;
        if (!dry)
            return 0;
    } else {
        q->qualified |= (unsigned)delay << IFM_GUARD_DELAY_SHIFT;
    }
    uint32_t quiet[DLH_READS];
    int quiet_close = r->entry_age + IFA_SHAM_TAIL;
    if (!dry) {
        ifa_close_vector(quiet, r->position, r->entry_age + delay, cached ? 2 : 59 + r->reference_slot / 2);
        quiet_close = (int)quiet[0] - delay;
    }
    /* Require clearance around the whole first path. Allow projection
       error and the 1-clock Count enclosure on each end. Later reads
       can encounter another horizontal opportunity. */
    if (bank_lo >= (quiet_close - (int)r->age + 1) / 2 + 112 && bank_hi <= IFH_PERIOD - 112) {
        q->qualified |= IFM_QUIET_FIRST;
        r->expected[0] = quiet_close;
        return entry_lo <= (int)dispatch && r->age + returned == r->expected[0] ? 0 : DLH_PATH;
    }

    if (dry)
        return 0;
    /* The first instruction stamps Count before the offer can issue.
       Its publication can be a clock late. Use the earliest possible
       stamp and a zero return tail for a lower bound independent of
       the PIF reply. A bracket straddling the cutoff permits both slots. */
    uint32_t earliest[DLH_READS];
    const unsigned age = r->age + (entry_lo - 1) + delay;
    ifa_close_vector(earliest, r->position, age, 0);
    r->expected[0] = earliest[0] - delay;
    return r->age + returned >= r->expected[0] ? 0 : DLH_PATH;
}

static IFA_TEXT void si_imem_admission(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const bool matched = profile == IFM_FORWARD || profile == IFM_REVERSE;
    const bool late_window = profile == IFL_ACTIVE_FORWARD || profile == IFL_ACTIVE_REVERSE;
    const bool horizontal = profile >= IFH_FORWARD;
    const bool early = profile >= IFE_FORWARD;
    const bool reverse = profile == IFA_REVERSE || profile == IFH_REVERSE || profile == IFE_REVERSE ||
                         profile == IFL_ACTIVE_REVERSE || profile == IFM_REVERSE;
    const unsigned visits = matched ? IFM_ROWS : early ? IFE_ROWS : horizontal ? IFH_ROWS : IFA_ROWS;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    volatile struct pfr_sp_save *const saved = pfr_saved_sp();
    saved->active = false;
    accu_on_cleanup(ifa_cleanup);
    struct ifa_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    struct ifa_live *const live = (void *)IFA_LIVE;
    struct ifh_live *const h = (void *)IFA_LIVE;
    struct ifh_cut *const cut = (void *)&p->rows[visits];
    struct ifa_quiet_cut *const quiet_cut = (void *)(p + 1);
    struct ifa_quiet_cut *const match_cut = (void *)cut;
    struct ifa_search *const search = matched ? (void *)(match_cut + visits) :
        horizontal ? (void *)(cut + visits) : (void *)(quiet_cut + visits);
    struct ifl_bank_train *const long_bank = (void *)(search + visits);
    struct ifm_bank_train *const match_bank = (void *)long_bank;
    const size_t packet_bytes = (uintptr_t)(matched ? (void *)(match_bank + visits) :
        (void *)(long_bank + (late_window ? visits : 0))) - (uintptr_t)p;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), packet_bytes);
    memset(p, 0, packet_bytes);
    p->magic = IFA_MAGIC;
    p->version = matched ? 14 : late_window ? 13 : early ? 12 : horizontal ? 11 : 10;
    p->profile = profile;
    p->stride = sizeof(struct ifa_row);
    const uint32_t start = count_now();
    struct accu_result refresh = {0};
    struct accu_refresh_edge edge;
    const uint32_t *const image = matched ? ifm_image : ifh_image;
    const size_t bytes = 4 * ((matched ? ifm_image_end : ifh_image_end) - image);
    const size_t bank_bytes = 4 * (ifh_bank_end - ifh_bank_image);
    const size_t long_bank_bytes = 4 * (ifl_bank_end - ifl_bank_image);
    const size_t match_bank_bytes = 4 * (ift_bank_end - ift_bank_image);
    const size_t witness_bytes = 4 * (si_parser_bridge_end - si_parser_bridge_image);
    if (bytes > IFA_CODE_BYTES || bank_bytes > 0x800 || long_bank_bytes > 0x800 || match_bank_bytes > 0x800 ||
        witness_bytes > PRB_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() ||
        !accu_refresh_begin_horizontal(&refresh, IFA_VI_H_TOTAL) ||
        !accu_refresh_rising_window(&refresh, true, &edge) || !accu_refresh_resume(&refresh)) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    p->htotal = *(volatile const uint32_t *)0xa440001cu;
    for (unsigned i = 0; i < WORDS; ++i)
        p->pif[0][i] = pif_ram[i];
    if (p->pif[0][WORDS - 1] & 0xff || p->htotal != IFA_VI_H_TOTAL) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    accu_install_code((void *)PRB_CODE, si_parser_bridge_image, witness_bytes);
    prb_group_witness(&p->witness);
    if (p->witness.flags || p->witness.status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    accu_install_code((void *)IFA_CODE, image, bytes);
    if (matched)
        accu_install_code((void *)IFL_BANK_CODE, ift_bank_image, match_bank_bytes);
    else if (late_window)
        accu_install_code((void *)IFL_BANK_CODE, ifl_bank_image, long_bank_bytes);
    else if (horizontal)
        accu_install_code((void *)IFH_BANK_CODE, ifh_bank_image, bank_bytes);
    accu_install_code((void *)IFA_DISPATCH, ifa_dispatch, 0x80);
    pfr_install(0, 9);
    const volatile uint32_t *const imem = (void *)PFR_IMEM;
    for (unsigned i = 0; i < 8; ++i)
        saved->words[1][i] = imem[i];
    saved->active = true;

    /* Aim the nearest edge across entry/LW, later fetches and a
       far quiet window. Crossing outcomes are retained at every
       admitted phase. The quiet window retains the absolute grade. */
    static const int goal[IFH_BUCKETS][2] = {{-45, -12}, {-12, 50}, {76, 196}};
    for (unsigned i = 0; i < visits; ++i) {
        const unsigned cell = reverse ? visits - 1 - i : i;
        struct ifa_row *const r = &p->rows[p->count++];
        const unsigned bucket = cell / 4;
        const unsigned pair = cell / 2;
        const bool quiet = matched ? ifm_cases[cell / 3].lower > 0 :
            early ? pair >= IFE_QUIET_PAIR : !horizontal || bucket == IFH_QUIET;
        if (matched) {
            /* Rotate the first arm across openings as well as reversing
               the overall traversal. All arms still share the same plan. */
            r->arm = (cell % 3 + cell / 3) % 3;
            r->position = ifm_cases[cell / 3].position;
        } else if (horizontal) {
            r->arm = IFA_IMEM_LW + (cell & 1);
            r->position = DLH_CONTROL_HISTORY + (late_window ? 1 : early ? pair % 2 : 0);
        } else {
            r->arm = cell % 3;
            r->position = DLH_CONTROL_HISTORY + cell / (3 * IFA_SWEEP);
            const unsigned step = cell / 3 % IFA_SWEEP;
            const unsigned first_cut = r->arm == IFA_CACHED_LW ? 994 : 909;
            const unsigned blocked = r->arm == IFA_CACHED_LW ? 1144 : 1060;
            r->age = step < IFA_FINE ? first_cut + step : blocked + (step - IFA_FINE) * 2 * DLH_PERIOD;
        }
        /* Reacquire the DPC origin on each visit's live Count axis. */
        struct prb_group *const witness = matched ? &match_cut[i].phase :
            horizontal ? &cut[i].phase : &quiet_cut[i].phase;
        prb_group_witness(witness);
        if (witness->flags || witness->status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) {
            p->flags |= r->flags = DLH_SETUP;
            break;
        }
        dlh_bus(&r->before);
        if (!dlh_quiet(&r->before) || (matched ? !ifm_install_worker(r->arm) :
            r->arm != IFA_CACHED_LW && !pfr_install(2, r->arm == IFA_IMEM_LW ? 9 : 8))) {
            p->flags |= r->flags = DLH_SETUP;
            break;
        }
        memset(h, 0, sizeof *h);
        h->position = r->position;
        if (matched) {
            const unsigned group = cell / 3;
            h->goal_lo = ifm_cases[group].lower;
            h->goal_hi = ifm_cases[group].upper;
            h->late = ifm_cases[group].shift;
            h->slot_mask = 1u << ifm_cases[group].slot;
            h->match_half = ifm_cases[group].half;
            h->limit = IFA_SPARSE_LIMIT;
            h->fallback = quiet ? h->limit : IFM_TARGET_LIMIT;
            if (!quiet && r->position == DLH_CONTROL_HISTORY)
                h->shift[0] = ife_shift(r->position);
        } else if (late_window) {
            /* Position 76 / 12a042a matches the earlier displaced shot.
               Retain both eligible reference slots and the unshifted
               boundary. Interleave a neighboring pre-BANK window. */
            const bool neighbor = pair % 2;
            h->goal_lo = quiet ? 76 : neighbor ? -20 : -4;
            h->goal_hi = quiet ? 196 : neighbor ? -6 : 13;
            h->limit = quiet ? IFH_GUARD_LIMIT : IFH_TRIAL_LIMIT;
            h->fallback = quiet ? h->limit : IFE_TARGET_LIMIT;
            h->slot_mask = (1u << 0) | (1u << 2);
            if (!quiet && pair >= 2)
                h->shift[1] = ife_shift(DLH_PRIMARY_HISTORY);
        } else if (early) {
            h->goal_lo = quiet ? 76 : -56;
            h->goal_hi = quiet ? 196 : -28;
            h->limit = quiet ? IFH_GUARD_LIMIT : IFH_TRIAL_LIMIT;
            h->fallback = quiet ? h->limit : IFE_TARGET_LIMIT;
            if (!quiet && pair >= 2)
                h->shift[r->position - DLH_CONTROL_HISTORY] = ife_shift(r->position);
        } else if (horizontal) {
            h->goal_lo = goal[bucket][0];
            h->goal_hi = goal[bucket][1];
            h->late = (cell & 2) ? 3 : 0;
            h->history76[0] = pxs_history[1][0];
            h->history76[1] = pxs_history[1][1];
            h->limit = quiet ? IFH_GUARD_LIMIT : IFH_TRIAL_LIMIT;
            h->fallback = quiet ? h->limit : IFH_TARGET_LIMIT;
        } else {
            h->fixed_age = r->age;
            h->limit = IFA_LIMIT;
            h->fallback = h->limit;
            if (!ifa_quiet_window(h, r)) {
                p->flags |= r->flags = DLH_SETUP;
                break;
            }
        }
        live->train.payload = p->pif[0][(DLH_PIF - 0xbfc007c0u) / 4];
        live->train.origin = witness->origin;
        live->worker = r->arm == IFA_CACHED_LW ? IFA_CACHED : PFR_IMEM;
        r->error = ifa_attempt(h, &search[i], late_window);
        if ((!horizontal || late_window || matched) && r->error == DLH_NO_HISTORY) {
            /* This error is returned before touching RI_REFRESH or
               dispatching the worker. Change the observation cadence
               and rebuild the entire guard history on a fresh axis. */
            dlh_bus(&r->after);
            if (!ifa_same_bus(&r->before, &r->after)) {
                p->flags |= r->flags = DLH_SETUP;
                break;
            }
            prb_group_witness(witness);
            if (witness->flags || witness->status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) {
                p->flags |= r->flags = DLH_SETUP;
                break;
            }
            const uint32_t worker = live->worker;
            memset(live, 0, sizeof *live);
            live->train.payload = p->pif[0][(DLH_PIF - 0xbfc007c0u) / 4];
            live->train.origin = witness->origin;
            live->worker = worker;
            h->edge_lo = h->edge_hi = h->edge_ri = 0;
            h->suffixes = h->no_bank = 0;
            h->rejection = h->rejected_guard = 0;
            if (!horizontal || matched) {
                h->sparse = 1;
                h->limit = IFA_SPARSE_LIMIT;
            }
            r->error = ifa_attempt(h, &search[i], late_window);
        }
        unsigned bank_flags = 0;
        bool score_timing = quiet;
        if (matched) {
            struct ifa_quiet_cut *const q = &match_cut[i];
            q->edge_lo = h->edge_lo;
            q->edge_hi = h->edge_hi;
            q->edge_ri = h->edge_ri;
            q->goal_lo = h->goal_lo;
            q->goal_hi = h->goal_hi;
            score_timing = false;
            if (!r->error) {
                r->age = h->age;
                r->position = h->position;
                if (!ifl_read_bank(&match_bank[i].header, match_bank[i].marker,
                                   IFL_TURN_GROUPS * IFL_MARKERS, match_bank_bytes, h->edge_ri) ||
                    match_bank[i].header.begin - live->train.pause_end >= 8192)
                    bank_flags |= IFA_INCOMPLETE;
            }
        } else if (horizontal) {
            ifh_keep_plan(&cut[i], h);
            if (r->error) {
                score_timing = false;
            } else {
                r->age = h->age;
                r->position = h->position;
                if (late_window) {
                    if (!ifl_bank_train(&long_bank[i], h->edge_ri))
                        bank_flags |= IFA_INCOMPLETE;
                    if (!ifa_check_bank(h, quiet, !quiet && h->base.train.steps >= h->fallback) ||
                        long_bank[i].header.begin - live->train.pause_end >= 8192)
                        bank_flags |= DLH_PHASE;
                } else if (!ifh_capture_bank(&cut[i], h, quiet)) {
                    bank_flags = DLH_PHASE;
                }
                if (early && !quiet && !ifa_check_bank(h, false, false))
                    bank_flags |= IFA_INCOMPLETE;
            }
        } else {
            struct ifa_quiet_cut *const q = &quiet_cut[i];
            q->edge_lo = h->edge_lo;
            q->edge_hi = h->edge_hi;
            q->edge_ri = h->edge_ri;
            q->goal_lo = h->goal_lo;
            q->goal_hi = h->goal_hi;
            score_timing = !r->error && ifa_check_bank(h, true, false);
            q->qualified = score_timing;
        }
        r->live = *live;
        dlh_bus(&r->after);
        r->flags = bank_flags | ifa_grade(r, witness, h->limit, score_timing);
        if (matched && !r->error && !(r->flags & (DLH_ACQUIRE | DLH_PHASE))) {
            r->flags |= ifm_grade(r, &match_cut[i], cell);
        } else if (early && !r->error && !(r->flags & (DLH_ACQUIRE | DLH_PHASE))) {
            const unsigned shift = r->age + r->reference_slot - 916;
            if (shift && shift != 2 * h->shift[r->position - DLH_CONTROL_HISTORY])
                r->flags |= DLH_PHASE;
        }
        if (!ifa_same_bus(&r->before, &r->after)) {
            p->flags |= r->flags |= DLH_SETUP;
            break;
        }
        p->flags |= r->flags;
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        p->pif[1][i] = pif_ram[i];
        if (p->pif[1][i] != p->pif[0][i])
            p->flags |= DLH_DATA_ERROR;
    }

finish:
    if (!ifa_restore_sp())
        p->flags |= DLH_SETUP;
    accu_refresh_cleanup(&refresh);
    if (refresh.kind == ACCU_DIFFERENT)
        p->flags |= DLH_SETUP;
    data_cache_hit_writeback_invalidate(h, sizeof *h);
    p->elapsed = count_now() - start;
    if (p->flags == IFA_INCOMPLETE)
        accu_observe(result, IFA_INCOMPLETE);
    else
        accu_exact(result, p->flags, 0);
    accu_probe_capture(SI_COMPLETION_OWNER, p, packet_bytes);
}

#undef IFA_TEXT
