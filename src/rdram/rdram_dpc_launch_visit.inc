/* Shared DLX1 launch and retirement, with one RSP sample selected before launch. */
    struct lx_row *const out = &lx.rows[lx.completed++];
    const uint32_t pages[] = {ARENA, RHG_NEAR};
    const bool inc = family == LX_INC;
    const unsigned probe = observer < 2 ? swap ^ observer : swap;
    const uint32_t source = pages[swap] + SP_OFFSET;
    const uint32_t list = pages[swap ^ 1] + DP_OFFSET;
    const uint32_t target = pages[probe] + CPU_OFFSET;
    const uint32_t owner = inc && background ? pages[swap] : 0;
    const uint32_t address = inc ? 0xa4100008u : 0xa410000cu;
    *out = (struct lx_row){
        .family = family, .visit = visit, .swap = swap, .background = background,
        .gate = gate, .mode = mode, .observer = observer, .probe = probe,
        .source = source, .follower = list, .owner = owner, .target = target,
    };
    struct incumbent_row r = {.kind = owner ? INC_ON_SP : INC_NONE, .owner = owner, .source = source,
                              .list = list, .swap = swap, .delay = 28,
                              .tap = inc && observer >= 2 ? (observer == 2 ? 4 : 20) : 0};
    struct dip_row work = {.key = {.visit = visit, .swap = swap, .live = background, .probe = probe,
                                   .delay = 28, .gate = gate,
#ifdef LX_ADDRESS_SCOPE
                                   .cut = cut, .observer = DIP_LOCAL_STATUS,
#else
                                   .cut = 4, .observer = observer < 2 ? DIP_PAGE :
                                               observer == 2 ? DIP_LOCAL_STATUS : DIP_LOCAL_TAG,
#endif
    }};

    sp[4] = SP_WSTATUS_SET_HALT | SP_CLEAR_SIGNAL | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    REG(0xa4080000u) = 0;
    REG(0xa0000000u | source) = RHG_TAG_HIGH | swap;
    REG(0xa0000000u | (pages[swap] + DIP_SHAM_OFFSET)) = OLD;
    if (inc)
        inc_stage_rsp(&r);
    else {
        if (!dip_prime_sp()) {
            lx.flags |= out->flags = BAD_SETUP;
            return;
        }
        dip_stage_rsp(&work.key, source);
#ifdef LX_ADDRESS_SCOPE
        /* Choose one RSP COP0 register at the DLX1 slot-9 instruction. */
        if (observer != LA_STATUS)
            imem[accu_first_rsp_read - accu_first_rsp] = inc_rsp_mfc(8, observer == LA_START ? 8 : 9);
#endif
    }
    lx_read_slot(mode & 1);
    dp[0] = INC_OLD_LIST;
    fence();
    dp[1] = INC_OLD_LIST;
    fence();
    const uint32_t begin = TICKS_READ();
    while (dp[2] != INC_OLD_LIST && TICKS_READ() - begin < TIMEOUT) {}
    if (dp[2] != INC_OLD_LIST || dp[3] & DPC_BUSY_MASK || *mi & (MI_SP | MI_DP)) {
        lx.flags |= out->flags = BAD_SETUP;
        return;
    }
    dp[0] = INC_OLD_LIST;
    fence();
    if (!dip_beam(&work)) {
        lx.flags |= out->flags = BAD_BEAM;
        return;
    }
    vi[0] = 0;
    fence();
    work.ri_before = REG(RI_REFRESH);
    const struct lx_plan plan = {
        .base = {
            .base = {.mode = RHG_PENDING_DP, .end = list + 8, .target = 0xa0000000u | target,
                     .prime = 0xa0000000u | RHG_CLEAN_PRIME, .age = INC_AGE, .checkpoint = gate},
            .owner_sp = !!owner, .owner_end = !inc && background ? INC_OLD_LIST + INC_OLD_BYTES : INC_OLD_LIST,
            .next_start = list,
        },
        .address = address, .wait = mode & 2 ? LX_ANCHOR : 0,
    };
    memset(&LX_RECORD, 0, sizeof LX_RECORD);
    void *const code = ACCU_SCRATCH(grant_inc_code);
    const size_t bytes = 4 * ((accu_row_inc_end - accu_row_cpu) + (accu_lx_cpu_end - accu_lx_cpu));
    typedef void (*worker_fn)(const struct lx_plan *, struct lx_clock *, const void *, const void *);
    ((worker_fn)code)(&plan, &LX_RECORD, code, (uint8_t *)code + bytes);
    lx_record(out, &work);

    if (!(mode & 1) ? out->read_value != address :
        inc ? out->read_value != INC_OLD_LIST : (out->read_value & DPC_BUSY_MASK) != 0x400)
        out->flags |= BAD_DP;
    if (inc) {
        r.flags = out->flags;
        r.ri_before = work.ri_before;
        inc_finish(&r);
        out->flags = r.flags;
        out->local_slot = r.tap ? r.tap + 5 : 0;
        out->local_status = r.tap_dp;
        out->local_current = r.tap_current;
        out->local_end = r.tap_end;
        out->local_before_end = r.pre_end;
        out->local_sp = r.tap_sp;
        out->local_value = r.follower;
        out->queue = r.queue_at_offer;
        out->sp_status = r.sp_status;
        out->sp_dram = r.sp_dram;
        out->sp_len = r.sp_len;
        out->dp_status = r.dp_status;
        out->dp_current = r.dp_current;
        out->dp_end = r.dp_end;
        out->mi = r.mi;
        out->ack = r.ack;
        out->tag_hi = r.tag_hi;
        out->tag_lo = r.tag_lo;
        out->ri_after = r.ri_after;
        out->errors = r.errors;
        out->fullsync = r.fullsync;
        out->irq = r.irq;
    } else {
        work.flags = out->flags;
        dip_finish(&work, list, source);
        out->flags = work.flags;
#ifdef LX_ADDRESS_SCOPE
        out->local_slot = cut + 5;
#else
        out->local_slot = observer >= 2 ? 9 : 0;
#endif
        out->local_value = work.local_value;
        out->local_status = observer == 2 ? work.local_value : 0;
#ifdef LX_ADDRESS_SCOPE
        const bool early = gate == LA_PRE_START_GATE, settled = gate == LA_SETTLED_GATE;
        const uint32_t prior_end = background ? INC_OLD_LIST + INC_OLD_BYTES : INC_OLD_LIST;
        const uint32_t value = work.local_value;
        if (observer == LA_START) {
            if ((value != INC_OLD_LIST && value != list) || (early && value != INC_OLD_LIST) ||
                (settled && value != list))
                out->flags |= LA_BAD_OBSERVATION;
        } else if (observer == LA_END) {
            if ((value != prior_end && value != list + 8) || (early && value != prior_end) ||
                (settled && value != list + 8))
                out->flags |= LA_BAD_OBSERVATION;
        } else if ((early || settled) && (value & 0x400)) {
            out->flags |= LA_BAD_OBSERVATION;
        }
        out->local_end = observer == LA_END ? value : 0;
#endif
        out->sp_status = work.sp_status;
        out->sp_dram = work.sp_dram;
        out->sp_len = work.sp_len;
        out->dp_status = work.dp_status;
        out->dp_current = work.dp_current;
        out->dp_end = work.dp_end;
        out->mi = work.mi;
        out->ack = work.ack;
        out->tag_hi = work.tag_hi;
        out->tag_lo = work.tag_lo;
        out->source_word = work.source_word;
        out->sham_word = work.sham_word;
        out->ri_after = work.ri_after;
        out->errors = work.errors;
        out->fullsync = work.fullsync;
        out->irq = work.irq;
    }
    vi[0] = lx.control;
    fence();
    lx.flags |= out->flags;
