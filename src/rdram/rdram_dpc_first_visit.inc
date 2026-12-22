/* Shared DSV visitor body. The legacy instance keeps its literal page setup. */
    struct ds_row *const row = &ds.rows[ds.completed];
    struct cross_row *const r = &row->cross;
    r->sequence = ++ds.completed;
    key.live = (clients & DS_SP_ONLY) ? CROSS_PARKED : CROSS_EMPTY;
    r->key = key;
    row->kind = kind;
    row->clients = clients;
    row->direction = direction;
    row->initial = direction ? DS_COLOR_B : DS_COLOR_A;
    row->offered = direction ? DS_COLOR_A : DS_COLOR_B;
    if (kind == DS_LITERAL)
        row->offered = DIP_REWRITE | key.swap;
    const uint32_t pages[] = {ARENA, RHG_NEAR};
#ifdef DSV_HANDOFF
    const uint32_t source_page = pages[detail & DH_SHARED ? !key.swap : key.swap];
    const uint32_t source = source_page + SP_OFFSET, list = pages[!key.swap] + DP_OFFSET;
    const uint32_t sham = source_page + DIP_SHAM_OFFSET;
#else
    const uint32_t source = pages[key.swap] + SP_OFFSET, list = pages[!key.swap] + DP_OFFSET;
    const uint32_t sham = pages[key.swap] + DIP_SHAM_OFFSET;
#endif
    const bool parked = cross_parked(&key);
    struct dip_row work = {.key = key};
#ifdef DSV_EMPTY_PHASE
    struct es_clock measured = {0};
#define clock measured.base
#else
    struct cross_clock clock = {0};
#endif

    uint32_t clear_signals = SP_CLEAR_SIGNAL;
#if defined(DSV_HANDOFF) || defined(DSV_RETIRE) || defined(DSV_INTERLOCK)
    clear_signals |= SP_WSTATUS_CLEAR_SIG3;
#endif
    sp[4] = SP_WSTATUS_SET_HALT | clear_signals | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    REG(0xa4080000u) = 0;
    REG(0xa0000000u | source) = RHG_TAG_HIGH | key.swap;
#if defined(DSV_HANDOFF) || defined(DSV_RETIRE) || defined(DSV_INTERLOCK)
    /* The tag follows the descriptor when the source moves to the DPC page. */
    REG(0xa0000000u | (source + 4)) = RHG_TAG_LOW | key.swap;
#endif
    REG(0xa0000000u | sham) = OLD;
#ifdef DSV_APERTURE
    if (kind == DS_STORE_SHAM && (detail & DA_SHAM)) {
        REG(0xa0000000u | (DA_SHAM_WORD - 4)) = OLD;
        REG(0xa0000000u | DA_SHAM_WORD) = OLD;
        REG(0xa0000000u | (DA_SHAM_WORD + 4)) = OLD;
    }
#endif
    ds_stage_commands(list, row);
    if (!dip_prime_sp()) {
        ds.flags |= r->flags = BAD_SETUP;
        return;
    }
#if defined(DSV_INTERLOCK)
    il_stage_rsp(&key, source, detail);
#elif defined(DSV_RETIRE)
    rt_stage_rsp(&key, source, detail);
#elif defined(DSV_HANDOFF)
    if (detail & DH_SP_CLOCK) {
        struct dip_key rsp_key = key;
        rsp_key.observer = DIP_LOCAL_TAG;
        rsp_key.cut = DH_CLOCK_SLOT - 5;
#ifdef DSV_ELIGIBILITY
        if (detail & EL_LOCAL_EARLY)
            rsp_key.cut = EL_FIRST_LOCAL_SLOT - 5;
#endif
#ifdef DSV_SP_CURSOR
        if (direction) {
            rsp_key.observer = DIP_LOCAL_DRAM;
            rsp_key.cut = direction <= 2 ? 2 : direction - 5;
        }
#endif
        dip_stage_rsp(&rsp_key, source);
#ifdef DSV_SP_CURSOR
        if (direction && (detail & EC_DRY))
            imem[accu_first_rsp_read - accu_first_rsp] = *accu_first_rsp_read;
#endif
        /* In a separate visit, assert SIG3 just before the local sample.
           The original SIG2 slot still follows it. */
        imem[15] = 0x3c120001u; /* lui r18,1 (SET_SIG3). */
        imem[accu_first_rsp_before - accu_first_rsp] = 0x40922000u; /* mtc0 r18,SP_STATUS */
#ifdef DSV_SP_CURSOR
        if (direction && direction <= 2)
            ec_stage_early_rsp(direction, detail & EC_DRY);
#endif
    } else {
        imem[15] = accu_first_rsp[15];
        dip_stage_rsp(&key, source);
    }
#else
    dip_stage_rsp(&key, source);
#endif
    if (clients & DS_DP_ONLY)
        imem[accu_first_rsp_offer - accu_first_rsp] = 0;
    else
        imem[accu_first_rsp_offer - accu_first_rsp] = *accu_first_rsp_offer;
#ifdef DSV_ELIGIBILITY
#ifdef DSV_PRE_SIGNAL
    if (!el_stage_terminal(detail & ~PS_FAST)) {
#else
#ifdef DSV_SP_CURSOR
    const unsigned terminal_detail = detail & ~EC_DEPENDENT;
#else
    const unsigned terminal_detail = detail;
#endif
    if (!el_stage_terminal(terminal_detail)) {
#endif
        ds.flags |= r->flags = BAD_SETUP;
        return;
    }
#endif
    cross_stage_cpu(&key);
#ifdef DSV_INTERLOCK
    il_stage_cpu(detail);
#endif
#ifdef DSV_RETIRE
    if (detail != RETIRE_CPU) {
        uint32_t *const extra = (uint32_t *)ACCU_SCRATCH(grant_inc_code) + (accu_row_inc_end - accu_row_cpu);
        uint32_t *const tap = extra + (accu_cross_access - accu_cross_extra);
        *(volatile uint32_t *)UncachedAddr(tap) = 0;
        fence();
        inst_cache_hit_invalidate(tap, sizeof *tap);
    }
#endif
#ifdef DSV_APERTURE
    da_stage_cpu(detail);
#endif
#ifdef DSV_SP_CURSOR
    ec_stage_cpu(detail, direction);
#endif
#ifdef DSV_EMPTY_PHASE
    es_stage_cpu(offers);
#endif
#ifdef DSV_RELEASE_WINDOW
    const uint32_t *const gap_entry = er_stage_cpu(gap, treatment, observer);
    /* Same scalar setup and RD_LEN PC. The marker command also retains SIG0. */
    imem[4] = accu_first_rsp[4] | (observer == ER_CAUSE ? SP_WSTATUS_SET_INTR : 0);
    fence();
#endif
#ifdef DSV_PRE_SIGNAL
    ps_stage_cpu(detail);
#endif
    dp[0] = INC_OLD_LIST;
    fence();
    dp[1] = INC_OLD_LIST;
    fence();
    const uint32_t begin = TICKS_READ();
    while (dp[2] != INC_OLD_LIST && TICKS_READ() - begin < TIMEOUT) {}
    if (dp[2] != INC_OLD_LIST || dp[3] & DPC_BUSY_MASK || *mi & (MI_SP | MI_DP)) {
        ds.flags |= r->flags = BAD_SETUP;
        return;
    }
#ifdef DSV_EMPTY_PHASE
    observations->setup.lo = TICKS_READ();
    if (offers & ES_SETUP_START)
        dp[0] = INC_OLD_LIST;
    fence();
    observations->setup.hi = TICKS_READ();
    observations->setup_status = dp[3];
    if ((observations->setup_status & DPC_BUSY_MASK) != (offers & ES_SETUP_START ? 0x400u : 0)) {
        ds.flags |= r->flags = BAD_SETUP;
        return;
    }
#else
    if (!parked) {
        dp[0] = INC_OLD_LIST;
        fence();
    }
#endif
    if (!dip_beam(&work)) {
        ds.flags |= r->flags = BAD_BEAM;
        return;
    }
    vi[0] = 0;
    fence();
    work.ri_before = REG(RI_REFRESH);

    uint32_t address = 0xa4040010u;
#ifdef DSV_INTERLOCK
    if (detail->kind == IL_CPU_WORD)
        address = 0xa4000000u + PGO_SP_OWNER_DEST;
#endif
#ifdef DSV_HANDOFF
    if (detail & DH_CURRENT)
        address = 0xa4100008u;
#endif
    if (kind == DS_COMMAND)
        address = 0xa0000000u | (list + 4);
    else if (key.observer == DIP_SOURCE)
        address = 0xa0000000u | source;
    else if (key.observer == DIP_SHAM)
        address = 0xa0000000u | sham;
#ifdef DSV_APERTURE
    if (kind == DS_STORE_SHAM && (detail & DA_SHAM))
        address = 0xa0000000u | DA_SHAM_WORD;
#endif
#ifdef DSV_ELIGIBILITY
#ifdef DSV_SP_CURSOR
    const bool cpu_dram = (detail & EL_DRAM) && !direction;
#else
    const bool cpu_dram = detail & EL_DRAM;
#endif
    if (cpu_dram)
        address = 0xa4040004u;
    else if (detail & EL_DMEM)
        address = 0xa4000000u + PGO_SP_OWNER_DEST;
#endif
    row->store_address = dip_write(key.observer) ? address : 0;
    const struct dip_plan plan = {
        .base = {
            .base = {.mode = RHG_PENDING_DP, .end = parked ? INC_OLD_LIST : list + 8,
                     .target = 0xa0000000u | (pages[key.probe] + CPU_OFFSET),
                     .prime = 0xa0000000u | RHG_CLEAN_PRIME, .age = INC_AGE, .checkpoint = key.gate},
            .owner_end = INC_OLD_LIST, .next_start = list,
        },
        .address = address,
#ifdef DSV_RETIRE
        .cut = detail == RETIRE_CPU ? key.cut : rt_cpu_cuts[0],
#else
        .cut = key.observer >= DIP_CPU_STATUS ? key.cut : key.gate,
#endif
        .word = row->offered,
    };
    void *const code = ACCU_SCRATCH(grant_inc_code);
    const size_t bytes = 4 * ((accu_row_inc_end - accu_row_cpu) + (accu_cross_extra_end - accu_cross_extra)
#ifdef DSV_EMPTY_PHASE
                            + (accu_empty_drain_end - accu_empty_drain)
#endif
                            );
#ifdef DSV_RELEASE_WINDOW
    const struct er_plan launch = {.base = plan, .entry = gap_entry, .wait = ER_ANCHOR - gap / 2};
    typedef void (*worker_fn)(const struct er_plan *, struct cross_clock *, const void *, const void *);
    ((worker_fn)code)(&launch, &clock, code, (uint8_t *)code + bytes + 4 * (accu_er_cpu_end - accu_er_cpu));
#else
    typedef void (*worker_fn)(const struct dip_plan *, struct cross_clock *, const void *, const void *);
    ((worker_fn)code)(&plan, &clock, code, (uint8_t *)code + bytes);
#endif

#ifdef DSV_SP_CURSOR
    if (!direction && (detail & EC_DEPENDENT))
        clock.base.value ^= EC_CONSUME;
#endif
    const struct row_history_clock *const c = &clock.base.base.base;
    if (c->timeout || c->prime != (PRIME ^ PGO_CONSUME) || c->result != (DEMAND ^ PGO_CONSUME) ||
        (int32_t)(c->demand.lo - c->epoch) < INC_AGE ||
        (int32_t)(c->demand.lo - c->sp_done) < 0 || (int32_t)(c->demand.lo - c->dp_done) < 0 ||
        (int32_t)(clock.start.lo - c->epoch) < key.gate ||
        (int32_t)(clock.start.hi - clock.start.lo) < 0 ||
        (int32_t)(c->dp_offer - clock.start.hi) < 0 ||
        (int32_t)(clock.base.base.dp_offer_hi - c->dp_offer) < 0 ||
        (int32_t)(clock.base.tap.lo - c->epoch) < (int32_t)plan.cut ||
        (int32_t)(clock.base.tap.hi - clock.base.tap.lo) < 0 ||
#ifdef DSV_EMPTY_PHASE
        (int32_t)(measured.drain.lo - clock.base.tap.hi) < 0 ||
        (int32_t)(measured.drain.hi - measured.drain.lo) < 0 ||
        (int32_t)(clock.start.lo - measured.drain.hi) < 0)
#else
        (plan.cut < key.gate ? (int32_t)(clock.start.lo - clock.base.tap.hi) < 0 :
                               (int32_t)(clock.base.tap.lo - clock.base.base.dp_offer_hi) < 0))
#endif
        work.flags |= BAD_CLOCK;
#ifdef DSV_APERTURE
    if (kind == DS_STORE_SHAM && (detail & DA_SHAM))
        work.key.observer = DIP_CPU_TAG; /* Neither local backing word was the store target. */
#endif
    ds_finish(&work, row, list, source);
#ifdef DSV_APERTURE
    if (kind == DS_STORE_SHAM && (detail & DA_SHAM) &&
        (REG(0xa0000000u | (DA_SHAM_WORD - 4)) != OLD ||
         REG(0xa0000000u | DA_SHAM_WORD) != row->offered ||
         REG(0xa0000000u | (DA_SHAM_WORD + 4)) != OLD))
        work.flags |= BAD_DATA;
    if ((detail & (DH_CURRENT | DA_SHAM)) == (DH_CURRENT | DA_SHAM) &&
        clock.base.value != row->offered)
        work.flags |= BAD_DATA;
#endif
#ifdef DSV_HANDOFF
    if (detail & DH_SP_CLOCK) {
        const uint32_t mark = clock.base.value;
#ifdef DSV_SP_CURSOR
        if (direction) {
            if (detail & EC_DRY ? work.local_value != 0 :
                (work.local_value && !dip_address(work.local_value, source)))
                work.flags |= BAD_SP;
        } else
#endif
        if (work.local_value != OLD && work.local_value != (RHG_TAG_HIGH | key.swap))
            work.flags |= BAD_DATA;
        const unsigned bracket = SP_STATUS_SIG3 | SP_STATUS_SIG2;
        if (((mark & SP_STATUS_SIG2) && !(mark & SP_STATUS_SIG3)) ||
            ((mark & SP_STATUS_SIG3) && !(mark & SP_STATUS_SIG1)) ||
            (work.sp_status & bracket) != bracket)
            work.flags |= BAD_SP;
    }
#ifdef DSV_APERTURE
    if ((detail & (DH_CURRENT | DA_SHAM)) == DH_CURRENT &&
#else
    if ((detail & DH_CURRENT) &&
#endif
        clock.base.value != INC_OLD_LIST && clock.base.value != list && clock.base.value != list + 8)
        work.flags |= BAD_DP;
#endif
    cross_collect(r, &work, &clock);
#ifdef DSV_EMPTY_PHASE
    observations->early = r->owner;
    observations->drain = measured.drain;
#undef clock
#endif
    vi[0] = ds.control;
    fence();
    ds.flags |= r->flags;
