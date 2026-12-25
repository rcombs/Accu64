/* The version 1 access body and its packet rows also serve these later cuts. */
static const uint32_t posted_return_delays[]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.si_posted_return"))) = {
    1536, 1792, 2048, 2304, POSTED_LATE_COUNT,
};
static const uint8_t posted_return_modes[]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.si_posted_return"))) = {
    POSTED_WORD, POSTED_NEIGHBOR, POSTED_IDLE_WORD, POSTED_IDLE_NEIGHBOR,
};
enum {
    POSTED_RETURN_MODES = sizeof posted_return_modes / sizeof *posted_return_modes,
    POSTED_RETURN_ARMS = 1 + POSTED_RETURN_MODES * (sizeof posted_return_delays / sizeof *posted_return_delays),
    POSTED_RETURN_TRIALS = 2 * POSTED_RETURN_ARMS,
};
struct posted_return_packet {
    uint32_t magic, version, ready, completed, failed, tv;
    struct posted_trial trial[POSTED_RETURN_TRIALS];
};
_Static_assert(offsetof(struct posted_return_packet, trial) == offsetof(struct posted_packet, trial) &&
               sizeof(struct posted_return_packet) <= ACCU_probe_packet_BYTES, "Posted PIF return packet layout");

__attribute__((noinline, section(".text.accu64.after_scopes.final.3.si_posted_return")))
static void posted_return_grade(volatile struct posted_return_packet *p)
{
    /* A fixed closing PC makes successive read closes comparable. The
       observed PIF cadence comes from this boot's first idle control. */
    const uint32_t origin = p->trial[3].access.read_hi;
    for (unsigned i = 0; i < p->completed; ++i) {
        volatile struct posted_trial *const r = &p->trial[i];
        const volatile struct posted_access *const a = &r->access;
        if (r->mode == POSTED_WRITE_ONLY) {
            if (posted_read_timing(r))
                r->failed |= OWNER_TIMING;
        } else {
            /* The first two active rows precede this idle control.
               Use a signed delta so a Count wrap cannot add a residue. */
            const int32_t distance = (int32_t)(a->read_hi - origin);
            accu_timing_in_range(distance % SIR_PERIOD, 0, 0);
            if (r->delay == posted_return_delays[0] && r->mode < POSTED_IDLE_WORD) {
                if ((a->pre_status & SI_BUSY) || !(a->pre_mi & MI_SI))
                    r->failed |= OWNER_DIRECT;
                /* The preceding transfer history can shift the absolute
                   total by several periods. Compare each active read
                   to the same-address idle arm in its own visit. */
                const int step = i < POSTED_RETURN_ARMS ? 2 : -2;
                const volatile struct posted_access *const idle = &(r + step)->access;
                const int32_t excess = (int32_t)(a->read_hi - a->read_lo) -
                                       (int32_t)(idle->read_hi - idle->read_lo);
                accu_timing_at_least(excess, 192);
            }
        }
        p->failed |= r->failed;
    }
}

__attribute__((noinline, section(".text.accu64.after_scopes.final.3.si_posted_return")))
static void si_posted_return(struct accu_result *result)
{
    if (!claim_si(result))
        return;
    volatile struct posted_return_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof(*p));
    memset((void *)p, 0, sizeof(*p));
    p->magic = 0x53495052; /* SIPR */
    p->version = 5;
    p->tv = get_tv_type();
    for (unsigned i = 0; i < POSTED_RETURN_TRIALS; ++i) {
        const unsigned arm = i < POSTED_RETURN_ARMS ? i : POSTED_RETURN_TRIALS - 1 - i;
        const unsigned mode = arm ? posted_return_modes[(arm - 1) % POSTED_RETURN_MODES] : POSTED_WRITE_ONLY;
        const uint32_t delay = arm ? posted_return_delays[(arm - 1) / POSTED_RETURN_MODES] : 0;
        volatile struct posted_trial *const r = &p->trial[i];
        posted_read_trial(r, mode, delay);
        p->failed |= r->failed;
        ++p->completed;
        if ((r->failed & OWNER_SETUP) || (mode < POSTED_IDLE_WORD && !r->write.edge[OWNER_ACK].hi))
            break;
    }
    if (p->completed != POSTED_RETURN_TRIALS)
        p->failed |= OWNER_SETUP;
    if (p->tv == TV_NTSC && !p->failed)
        posted_return_grade(p);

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
    accu_exact(result, p->failed, 0);
}

__attribute__((noinline, section(".text.accu64.after_scopes.final.3.si_posted_scope_profiles")))
static void si_posted_scope_profiles(struct accu_result *result)
{
    const uint32_t scope = accu_test_argument();
    if (scope == ACCU_SI_IDLE_READ_SCOPE)
        si_idle_read_scope(result);
    else if (scope == SIC_SCOPE)
        sic_run(result, true);
    else if (scope == SIR_PAUSED_SCOPE || scope == SIR_ENABLED_SCOPE)
        si_read_recovery_scope(result, scope == SIR_ENABLED_SCOPE);
    else if (scope >= SIR_TRAIN_PAUSED && scope <= SIR_MIXED_ENABLED &&
             (scope - SIR_TRAIN_PAUSED) % 4 == 0)
        si_read_recovery_train(result, scope);
    else if (scope == ACCU_SI_POSTED_RETURN_SCOPE)
        si_posted_return(result);
    else if (scope == PWC_SCOPE)
        si_store_clock_scope(result);
    else if (scope == PUC_FORWARD || scope == PUC_REVERSE)
        si_upload_store_scope(result, scope);
    else if (scope == PUR_SCOPE)
        si_upload_read_scope(result);
    else if (scope == PFD_SCOPE)
        si_rd64_first_data_scope(result);
    else if (scope >= PRD_COMPACT && scope <= PRB_SCOPE && (scope - PRD_COMPACT) % 4 == 0)
        si_parser_rd64_scope(result, scope);
    else
        si_posted_phase_profiles(result);
}
