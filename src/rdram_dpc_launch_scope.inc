/* Install and seed the same launch worker for both DPC scopes. */
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    memset(&lx, 0, sizeof lx);
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(grant_inc_code);
    lx.magic = LX_SCOPE_MAGIC;
    lx.version = 1;
    lx.count = LX_SCOPE_ROWS;
    lx.stride = sizeof(struct lx_row);
    lx.code = code;
    lx.read_pc = code + 4 * ((accu_row_inc_end - accu_row_cpu) + (accu_lx_access - accu_lx_cpu));
    lx.rsp_offer_pc = 4 * (accu_first_rsp_offer - accu_first_rsp);
    lx.demand_pc = code + 4 * (accu_row_cpu_load - accu_row_cpu);
    lx.line = LINE;
    lx.h = vi[9];
    lx.v = vi[10];
    lx.control = vi[0];
    lx.owner = INC_OLD_LIST;
    lx.owner_end = INC_OLD_LIST + INC_OLD_BYTES;
    lx.anchor = LX_ANCHOR;
    lx.delay = 28;
    if (!lx_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        lx.flags |= BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        dp[3] = 0x15;
        fence();
        for (unsigned p = 0; p < 2; ++p) {
            volatile uint32_t *const backing = (void *)(uintptr_t)(0xa0000000u | (ARENA + p * 0x800));
            for (unsigned i = 0; i < PGO_OWNER_LONG_BYTES / 4; ++i)
                backing[i] = block_word(i);
        }
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        REG(0xa0000000u | DIP_PRIMER) = PRIME;
        REG(0xa0000000u | (DIP_PRIMER + 4)) = OLD;
        for (unsigned i = 0; i < INC_OLD_BYTES / 4; ++i)
            REG((0xa0000000u | INC_OLD_LIST) + 4 * i) = 0;
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        fence();
        struct row settle;
        if (!align_beam(&settle))
            lx.flags |= BAD_BEAM;
        else
            LX_SCOPE_MATRIX();
    }
    if (lx.completed != lx.count)
        lx.flags |= BAD_SETUP;
    const uint32_t flags = lx.flags;
    void *const packet = ACCU_SCRATCH(probe_packet);
    const size_t size = offsetof(struct lx_report, rows) + LX_SCOPE_ROWS * sizeof(struct lx_row);
    memmove(packet, &lx, size);
    data_cache_hit_writeback(packet, size);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, packet, size);
    accu_exact(result, flags, 0);
