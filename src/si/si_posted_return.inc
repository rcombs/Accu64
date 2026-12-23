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
    else if (scope == ACCU_SI_POSTED_RETURN_SCOPE)
        si_posted_return(result);
    else
        si_posted_phase_profiles(result);
}
