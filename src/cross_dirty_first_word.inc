enum {
    XFU_ID = 2441, XFU_MAGIC = 0x58465531, /* XFU1 */
    XFU_GAP = 4, XFU_CASES = XFU_BASE - XFU_ALU + 2,
    XFU_VISITS = XFU_CASES * PHASES * PASSES,
};

static void xfu_install(const struct plan *p)
{
    install(p);
    if (p->stimulus != QUIET) {
        const uint32_t successor[][3] = {
            {0x02801821}, /* addu v1,s4,zero, independent expected word */
            {0x00401821}, /* addu v1,v0,zero, loaded word */
            {0x8e430004}, /* lw v1,4(s2) */
            {0x8e430008}, /* lw v1,8(s2) */
            {0x3283000c, 0x00731821, 0x8c630000}, /* Expected word supplies address bits. */
            {0x3043000c, 0x00731821, 0x8c630000}, /* Loaded word supplies the same bits. */
        };
        accu_install_code((void *)(uintptr_t)(PC(xds_store) + 4 * (2 + XFU_GAP)),
                          successor[p->stimulus - XFU_ALU], sizeof successor[0]);
    }
    /* The two ALU treatments track the alternating expected B word.
       The other successors use an invariant seed. The XOR witness is
       at the same PC in every iteration, outside the refill runway. */
    const bool alu = p->stimulus == XFU_ALU || p->stimulus == XFU_USE;
    const uint32_t verify = alu ? 0x0074c826u : *xds_verify;
    const uint32_t expected = xds_successor_value(p, 0);
    const uint32_t words[] = {0x3c090000u | (expected >> 16), 0x35290000u | (expected & 0xffff)};
    accu_install_code((void *)(uintptr_t)PC(xds_verify), &verify, sizeof verify);
    accu_install_code((void *)(uintptr_t)PC(xds_expect), words, sizeof words);
}

static void xfu_capture(struct accu_result *result)
{
    (void)result;
    REPORT.elapsed = TICKS_READ() - REPORT.elapsed;
    accu_probe_capture(XFU_ID, &REPORT, offsetof(struct packet, rows) + REPORT.done * sizeof(struct row));
}

static bool xfu_score(void)
{
    static const struct band absolute[XFU_CASES] = {
        {1513, 1515}, {1489, 1491}, {1501, 1502}, {1513, 1515},
        {1513, 1515}, {1501, 1502}, {1501, 1502},
    };
    static const unsigned peer[XFU_CASES] = {0, 0, 1, 0, 0, 0, 5};
    static const struct band signed_delta[XFU_CASES] = {
        {0, 0}, {-24, -24}, {10, 12}, {0, 0}, {0, 0}, {-14, -12}, {0, 0},
    };
    bool matched = true;
    const unsigned stride = XFU_CASES * PHASES;
    for (unsigned cell = 0; cell < XFU_CASES; ++cell) {
        struct accu_result clocks[SAMPLES], delta[SAMPLES];
        unsigned n = 0, visits = 0, phases = 0;
        for (unsigned pass = 0; pass < PASSES; ++pass)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                const unsigned slot = cell * PHASES + phase;
                const unsigned control = peer[cell] * PHASES + phase;
                const struct row *a = &REPORT.rows[pass * stride + (pass ? stride - 1 - slot : slot)];
                const struct row *b = &REPORT.rows[pass * stride + (pass ? stride - 1 - control : control)];
                const struct work *x = &a->live, *y = &b->live;
                accu_timing(&clocks[pass * PHASES + phase], a->clocks, absolute[cell].lo, absolute[cell].hi);
                if (x->stamps[2] - x->edge[1] <= y->stamps[2] - y->edge[0] &&
                    y->stamps[2] - y->edge[1] <= x->stamps[2] - x->edge[0]) {
                    visits |= 1u << pass;
                    phases |= 1u << phase;
                    accu_timing(&delta[n++], (int32_t)a->clocks - (int32_t)b->clocks,
                                signed_delta[cell].lo, signed_delta[cell].hi);
                }
            }
        accu_timing_require(clocks, SAMPLES, 6);
        if (cell) {
            if (n < SAMPLES / 2 || visits != (1u << PASSES) - 1 || !(phases & (phases - 1))) {
                matched = false;
            } else {
                accu_timing_require(delta, n, (3 * n + 3) / 4);
            }
        }
    }
    return matched;
}

static void cross_dirty_first_word(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&REPORT, 0, offsetof(struct packet, rows));
    REPORT.magic = XFU_MAGIC;
    REPORT.version = 1;
    REPORT.stride = sizeof(struct row);
    REPORT.count = XFU_VISITS;
    REPORT.elapsed = start;
    REPORT.code = XDS_CODE;
    REPORT.store = PC(xds_store);
    REPORT.hit = XDS_HIT;
    REPORT.a = XDS_A;
    REPORT.b[1] = XDS_B_FAR;
    REPORT.origin = TICKS_READ();
    accu_after_cleanup(xfu_capture);
    if (xds_end - xds_image > XDS_CODE_MAX / 4 || accu_refresh_devices_busy() || !configure_video(REPORT.video)) {
        REPORT.flags = BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)XDS_CODE, xds_image, 4 * (xds_end - xds_image));
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < XFU_CASES * PHASES; ++i) {
            const unsigned slot = pass ? XFU_CASES * PHASES - 1 - i : i;
            const unsigned cell = slot / PHASES;
            const struct plan p = {TRAIN, XFU_GAP, true, cell ? XFU_ALU + cell - 1 : QUIET};
            if (i % PHASES == 0)
                xfu_install(&p);
            struct row *const r = &REPORT.rows[REPORT.done++];
            *r = (struct row){.pass = pass, .form = TRAIN, .gap = XFU_GAP, .dirty = true,
                              .stimulus = p.stimulus, .place = 1, .live.phase = slot % PHASES};
            sample(r, &p, XDS_B_FAR);
            REPORT.flags |= r->flags;
            if (r->flags & (BAD_BEAM | BAD_DEVICE))
                goto done;
        }
done:
    REPORT.h_after = vi[9];
    REPORT.ri_after = *ri;
    REPORT.busy_after = accu_refresh_devices_busy();
    if (REPORT.h_after || REPORT.busy_after)
        REPORT.flags |= BAD_DEVICE;
    if (!REPORT.flags && REPORT.done == XFU_VISITS && !xfu_score())
        REPORT.flags |= BAD_BEAM;
    if (REPORT.flags)
        accu_exact(result, REPORT.flags, 0);
    else
        accu_exact(result, REPORT.done, REPORT.count);
}
