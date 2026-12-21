#define POSTED_LATE(name) __attribute__((noinline, section(".text.accu64.after_timing.si_posted_read." #name)))

enum {
    POSTED_WRITE_ONLY,
    POSTED_WORD, POSTED_NEIGHBOR, POSTED_STATUS,
    POSTED_IDLE_WORD, POSTED_IDLE_NEIGHBOR, POSTED_IDLE_STATUS,
    POSTED_READ_MODES = POSTED_IDLE_STATUS,
    POSTED_LATE_COUNT = 4096,
};
static const uint32_t posted_delays[] __attribute__((section(".rodata.accu64.after_timing.si_posted_read"))) = {
    0, 512, 896, 1152, 1536, POSTED_LATE_COUNT,
};
enum {
    POSTED_ARMS = 1 + POSTED_READ_MODES * (sizeof posted_delays / sizeof *posted_delays),
    POSTED_TRIALS = 2 * POSTED_ARMS,
};

struct posted_access {
    uint32_t offer_lo, offer_hi, accept_status, accept_hi;
    uint32_t pre_lo, pre_status, pre_mi, read_lo, value, read_hi;
    uint32_t post_status, post_mi, post_hi;
};

struct posted_trial {
    uint32_t mode, delay, failed;
    struct posted_access access;
    struct owner_sample initial, tail;
    struct owner_operation write;
    uint32_t words[2], late_irqs;
};

struct posted_packet {
    uint32_t magic, version, ready, completed, failed, tv;
    struct posted_trial trial[POSTED_TRIALS];
};

_Static_assert(sizeof(struct posted_access) == SI_POSTED_ACCESS_BYTES &&
               offsetof(struct posted_access, accept_hi) == SI_POSTED_ACCEPT_HI &&
               offsetof(struct posted_access, read_lo) == SI_POSTED_READ_LO &&
               offsetof(struct posted_access, read_hi) == SI_POSTED_READ_HI &&
               offsetof(struct posted_access, post_hi) == SI_POSTED_POST_HI &&
               sizeof(struct posted_trial) == 212 &&
               sizeof(struct posted_packet) <= ACCU_probe_packet_BYTES,
               "Posted SI read packet and assembly offsets");

extern void accu_si_posted_read_access(volatile struct posted_access *, volatile const uint32_t *,
                                       uint32_t, bool);

static POSTED_LATE(tail) void posted_read_tail(volatile struct posted_trial *r)
{
    const uint32_t origin = r->access.offer_lo;
    const uint32_t start = count_now() - origin;
    do {
        r->tail = owner_sample(origin);
        if (r->tail.mi & MI_SI) {
            ++r->late_irqs;
            acknowledge();
        }
    } while (r->tail.hi - start < WINDOW_COUNT);
    if (r->late_irqs || (r->tail.status & (SI_BUSY | SI_INTERRUPT)) || (r->tail.mi & MI_SI))
        r->failed |= OWNER_TAIL;
}

static POSTED_LATE(measure) void posted_read_trial(volatile struct posted_trial *r,
                                                  unsigned mode, uint32_t delay)
{
    const bool write = mode < POSTED_IDLE_WORD;
    const unsigned target = write ? mode : mode - POSTED_STATUS;
    volatile const uint32_t *const address = target == POSTED_WORD ? pif_ram :
        target == POSTED_NEIGHBOR ? pif_ram + 1 :
        target == POSTED_STATUS ? si + SI_STATUS : NULL;
    volatile struct si_scratch *const work = uncached_scratch();
    r->mode = mode;
    r->delay = delay;
    for (unsigned i = 0; i < WORDS; ++i)
        work->packet[i] = i == 1 ? SI_POSTED_GUARD : packet_word(i);
    if (!upload_packet()) {
        r->failed = OWNER_SETUP;
        return;
    }
    r->initial = owner_sample(count_now());
    if ((r->initial.status & (SI_BUSY | SI_INTERRUPT)) || (r->initial.mi & MI_SI)) {
        r->failed = OWNER_SETUP;
        return;
    }

    accu_si_posted_read_access(&r->access, address, delay, write);
    volatile const struct posted_access *const a = &r->access;
    if (write ? !(a->accept_status & 2u) : (a->accept_status & SI_BUSY))
        r->failed |= OWNER_DIRECT;
    if (address) {
        const uint32_t offset = a->read_lo - a->offer_hi;
        if ((!accu_timing_at_most(a->offer_hi - a->offer_lo, 128) ||
             !accu_timing_at_most(a->accept_hi - a->offer_hi, 128) || !accu_timing_at_least(offset, delay) ||
             !accu_timing_at_most(offset - delay, 160) || !accu_timing_at_most(a->read_hi - a->read_lo, WINDOW_COUNT) ||
             !accu_timing_at_most(a->post_hi - a->read_hi, 128)))
            r->failed |= OWNER_TIMING;
        const uint32_t expect = target == POSTED_WORD ? (write ? SI_POSTED_TAG : packet_word(0)) : SI_POSTED_GUARD;
        if (target != POSTED_STATUS && a->value != expect)
            r->failed |= OWNER_WORDS;
        if (write && target != POSTED_STATUS &&
            ((a->post_status & SI_BUSY) || !(a->post_mi & MI_SI)))
            r->failed |= OWNER_DIRECT;
        if (!write && ((a->pre_status | a->post_status) & (SI_BUSY | SI_INTERRUPT) ||
                       (a->pre_mi | a->post_mi) & MI_SI ||
                       (target == POSTED_STATUS && (a->value & (SI_BUSY | SI_INTERRUPT)))))
            r->failed |= OWNER_DIRECT;
    }

    if (write) {
        /* Latest raw assertion and idle are polled before the ACK.
         * The write-only arm has no measured load before this poll. */
        struct owner_operation op = {.hi = a->offer_hi - a->offer_lo};
        if (!address) {
            const struct owner_sample witness = {
                a->pre_lo - a->offer_lo, a->post_hi - a->offer_lo,
                a->pre_status, a->pre_mi,
            };
            owner_observe(&op, witness);
        }
        const bool complete = owner_wait(&op, a->offer_lo);
        r->write = op;
        if (!complete) {
            r->failed |= OWNER_DIRECT;
            return;
        }
    }

    posted_read_tail(r);
    if (r->tail.status & SI_BUSY)
        return;
    r->words[0] = pif_ram[0];
    r->words[1] = pif_ram[1];
    if (r->words[0] != (write ? SI_POSTED_TAG : packet_word(0)) || r->words[1] != SI_POSTED_GUARD)
        r->failed |= OWNER_WORDS;
    for (unsigned i = 2; i < WORDS; ++i)
        if (pif_ram[i] != packet_word(i))
            r->failed |= OWNER_WORDS;
}

static POSTED_LATE(grade) unsigned posted_read_timing(volatile const struct posted_trial *r)
{
    const volatile struct posted_access *const a = &r->access;
    if (r->mode == POSTED_WRITE_ONLY) {
        const unsigned lower = r->write.hi + SI_POSTED_IRQ_MIN;
        const unsigned upper = r->write.lo + 1920;
        for (unsigned edge = OWNER_IDLE; edge <= OWNER_IRQ; ++edge)
            if (r->write.edge[edge].lo < lower || r->write.edge[edge].hi > upper)
                return OWNER_TIMING;
        return 0;
    }

    const uint32_t latency = a->read_hi - a->read_lo;
    if (r->mode == POSTED_STATUS || r->mode == POSTED_IDLE_STATUS)
        return latency >= 8 && latency <= 32 ? 0 : OWNER_TIMING;
    if (r->mode >= POSTED_IDLE_WORD)
        return latency >= 900 && latency <= (r->delay ? 1280u : 1856u) ? 0 : OWNER_TIMING;
    return 0;
}

static POSTED_LATE(pairs) unsigned posted_read_pairs(volatile struct posted_packet *p)
{
    /* Batch history shifts the absolute return window. Score the added
       latency against the idle read in the same visit and at the same
       planned offset, keeping the actual issue brackets in both rows. */
    static const int minimum[] __attribute__((section(".rodata.accu64.after_timing.si_posted_read"))) = {
        1200, 1200, 800, 600, 300,
    };
    _Static_assert(sizeof minimum / sizeof *minimum + 1 == sizeof posted_delays / sizeof *posted_delays,
                   "Posted read thresholds and apertures");
    unsigned failed = 0;
    for (unsigned visit = 0; visit < 2; ++visit) {
        volatile struct posted_trial *const base = &p->trial[visit ? POSTED_TRIALS - 1 : 0];
        const int step = visit ? -1 : 1;
        for (unsigned i = 0; i < sizeof posted_delays / sizeof *posted_delays; ++i)
            for (int word = 0; word < 2; ++word) {
                const int index = 1 + (int)i * POSTED_READ_MODES + word;
                volatile struct posted_trial *const active = base + step * index;
                volatile const struct posted_trial *const idle = active + step * POSTED_STATUS;
                if ((active->failed | idle->failed) & (OWNER_SETUP | OWNER_DIRECT))
                    continue;
                const int32_t excess = (int32_t)(active->access.read_hi - active->access.read_lo) -
                                       (int32_t)(idle->access.read_hi - idle->access.read_lo);
                if (posted_delays[i] == POSTED_LATE_COUNT ? excess < -192 || excess > 192 : excess < minimum[i]) {
                    active->failed |= OWNER_TIMING;
                    failed |= OWNER_TIMING;
                }
            }
    }
    return failed;
}

static POSTED_LATE(run) void si_posted_read(struct accu_result *result)
{
    if (!claim_si(result))
        return;
    volatile struct posted_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof(*p));
    memset((void *)p, 0, sizeof(*p));
    p->magic = 0x53495052; /* SIPR */
    p->version = 1;
    p->tv = get_tv_type();
    for (unsigned i = 0; i < POSTED_TRIALS; ++i) {
        const unsigned arm = i < POSTED_ARMS ? i : POSTED_TRIALS - 1 - i;
        const unsigned mode = arm ? POSTED_WORD + (arm - 1) % POSTED_READ_MODES : POSTED_WRITE_ONLY;
        const uint32_t delay = arm ? posted_delays[(arm - 1) / POSTED_READ_MODES] : 0;
        volatile struct posted_trial *const r = &p->trial[i];
        posted_read_trial(r, mode, delay);
        if (p->tv == TV_NTSC && !(r->failed & (OWNER_SETUP | OWNER_DIRECT)))
            r->failed |= posted_read_timing(r);
        p->failed |= r->failed;
        ++p->completed;
        if ((r->failed & OWNER_SETUP) || (mode < POSTED_IDLE_WORD && !r->write.edge[OWNER_ACK].hi))
            break;
    }

    if (p->tv == TV_NTSC && p->completed == POSTED_TRIALS)
        p->failed |= posted_read_pairs(p);

    volatile const uint32_t *const saved = uncached_scratch()->saved;
    if (!wait_idle() || !accu_si_restore_idle_packet(saved)) {
        p->failed |= OWNER_WR64B;
    } else {
        for (unsigned i = 0; i < WORDS; ++i)
            if (pif_ram[i] != saved[i])
                p->failed |= OWNER_WR64B;
        if (!(p->failed & OWNER_WR64B))
            changed_packet = false;
    }
    fence();
    p->ready = 1;
    fence();
    accu_probe_capture(SI_COMPLETION_OWNER, ACCU_SCRATCH(probe_packet), sizeof(*p));
    accu_exact_scored(result, p->failed, OWNER_TIMING);
}

#undef POSTED_LATE
