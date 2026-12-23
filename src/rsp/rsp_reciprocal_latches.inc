/* RSL1 compares one CPU-to-RSP sample with reciprocal RSP-to-CPU
 * markers at the same two RSP instruction slots. */
enum { RSL_ID = 2690, RSL_MAGIC = 0x52534c31 }; /* RSL1 */
enum { RSL_IN_STATUS, RSL_IN_DMEM, RSL_OUT_STATUS, RSL_OUT_CAUSE, RSL_PORTS };
enum { RSL_TIMED, RSL_QUIET, RSL_CONTROL };
enum {
    RSL_FIRST_SLOT = 78, RSL_SPAN = 64, RSL_CLOCK_SPAN = 96,
    RSL_IN_FIRST = 102, RSL_IN_LAST = 135, RSL_OUT_FIRST = 107, RSL_OUT_LAST = 149,
    RSL_SOURCE = 0x360, RSL_RESULT = 0x368, RSL_NEW = 0x4b7d, RSL_IP2 = 0x400,
    RSL_CPU_ORIGIN = 76, RSL_NOMINAL = 164, RSL_COMMAND = 3,
    RSL_EXPORT = 3 + 3 * (SAMPLES - 1),
    RSL_ROWS = PHASES * 2 * (2 * (RSL_IN_LAST - RSL_IN_FIRST + 3) +
                            2 * (RSL_OUT_LAST - RSL_OUT_FIRST + 3)),
};
struct rsl_live { struct mis_clock clock; uint32_t origin; };
struct rsl_row {
    uint32_t phase, slot, port, control, age, flags;
    uint32_t rsp, word, status, irq, cause, guard[3];
    struct mis_clock clock;
};
struct rsl_packet {
    uint32_t magic, version, stride, count, expected, flags, profile, elapsed;
    uint32_t origin, code, launch, access, imem, source, result, base_slot;
    struct rsl_row rows[];
};
#define RSL_LIVE (*(struct rsl_live *)ACCU_SCRATCH(cop1_zero_live))
#define RSL_PACKET (*(struct rsl_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct rsl_live, origin) == RSL_CPU_ORIGIN &&
               sizeof RSL_LIVE <= ACCU_cop1_zero_live_BYTES &&
               sizeof(struct rsl_row) == 132 && sizeof RSL_PACKET + RSL_ROWS * sizeof(struct rsl_row) <= ACCU_probe_packet_BYTES &&
               offsetof(struct rsl_packet, rows) == 64 &&
               RSL_FIRST_SLOT + RSL_SPAN + 2 < RSL_EXPORT && RSL_SOURCE > PSO_BEGIN,
               "RSL1 copied worker and raw record placement");

extern const uint32_t pso_s2_setup[], pso_gate_end[], reciprocal_gate[], reciprocal_gate_end[];
static volatile uint32_t *const rsl_mask = (void *)0xa430000cu;
static uint32_t rsl_saved_mask;

static bool rsl_incoming(const struct rsl_row *r)
{
    return r->port <= RSL_IN_DMEM;
}

static bool rsl_interrupt(const struct rsl_row *r)
{
    return (r->port == RSL_OUT_CAUSE) != (r->control == RSL_CONTROL);
}

static void rsl_install_cpu(const struct rsl_row *r)
{
    uint32_t image[MIS_CODE_BYTES / 4] = {0};
    const unsigned site = pso_signal - pso_cpu, tail = site + 1 + MIS_PROBE_WORDS;
    const unsigned anchor = tail + (mis_tail_end - mis_tail);
    memcpy(image, pso_cpu, (site + 1) * sizeof *image);
    memcpy(image + (pso_hot - pso_cpu), reciprocal_gate, (reciprocal_gate_end - reciprocal_gate) * sizeof *image);
    memcpy(image + tail, mis_tail, (mis_tail_end - mis_tail) * sizeof *image);
    memcpy(image + anchor, mis_anchor, (mis_anchor_end - mis_anchor) * sizeof *image);
    image[pso_s2_setup - pso_cpu] = 0x8e120000u | RSL_CPU_ORIGIN; /* LW s2, origin(s0). */
    image[pso_warm_end - pso_cpu] = (*pso_warm_end & 0xffff0000u) | MIS_CODE_BYTES;
    image[pso_hot_branch - pso_cpu] = mis_jump(pso_hot_branch - pso_cpu, anchor);
    const unsigned back = anchor + (mis_anchor_jump - mis_anchor);
    image[back] = mis_jump(back, pso_hot - pso_cpu);

    /* MIS2's fixed runway branch changes one CPU clock per skipped word.
       The larger countdown keeps the late epoch within the same image. */
    const unsigned runway = pso_cpu_runway - pso_cpu;
    const int adjustment = (int)r->age - RSL_NOMINAL;
    const unsigned trips = adjustment > 20 ? 32 : 8;
    image[runway] = 0x24070000u | trips;
    image[runway + 1] = 0x24e7ffffu;
    image[runway + 2] = 0x14e0fffeu;
    image[runway + 4] = mis_jump(runway + 4, runway + (3 * trips + 3 - adjustment));
    image[site - 3] = 0x00001025u; /* OR v0,zero,zero, for the no-result arm. */
    image[site - 2] = 0x00002025u;
    image[site - 1] = 0x00003025u;
    switch (r->port) {
    case RSL_IN_STATUS: image[site] = r->control == RSL_TIMED ? *pso_signal : 0; break;
    case RSL_IN_DMEM:
        image[pso_signal_value - pso_cpu] = 0x34160000u | RSL_NEW; /* ORI s6,zero,new. */
        image[site] = r->control == RSL_TIMED ? 0xae760000u : 0; /* SW s6,0(s3). */
        break;
    case RSL_OUT_STATUS: image[site] = 0x8e620000u; break; /* LW v0,0(s3). */
    case RSL_OUT_CAUSE: image[site] = 0x40026800u; break;  /* MFC0 v0,Cause. */
    }
    if (!rsl_incoming(r))
        image[site + 1] = 0x00401025u; /* Consume the one timed observation. */
    image[site + 2] = mis_jump(site + 2, tail);
    image[site + 3] = 0x400f4800u; /* First closing Count stamp. */
    accu_install_code((void *)(uintptr_t)PSO_CODE, image, sizeof image);
}

static bool rsl_clock_valid(const struct rsl_row *r, uint32_t origin)
{
    const uint32_t *const s = r->clock.common.stamp;
    const unsigned first = s[1] - s[0] - 1, before = s[5] - s[4] - 1, after = s[8] - s[7] - 1;
    const int age = 2 * (int)(s[6] - s[2]) + (int)before - (int)first + 9;
    return first < 2 && before < 2 && after < 2 && s[2] - s[0] == 4 &&
           s[6] - s[4] == 4 && s[9] - s[7] == 4 &&
           2 * ((s[2] - origin) % 3) + first == r->phase &&
           age == (int)r->age && s[10] - s[2] >= PSO_WAIT && s[10] - s[2] <= PSO_WAIT + 16;
}

static void rsl_visit(struct rsl_row *r, uint32_t origin, unsigned previous_slot)
{
    const bool incoming = rsl_incoming(r);
    const uint32_t command = rsl_interrupt(r) ? SP_WSTATUS_SET_INTR : SP_WSTATUS_SET_SIG0;
    volatile uint32_t *const worker = imem + PSO_IMEM / 4;
    *sp_status = STOP | SP_WSTATUS_CLEAR_INTR;
    *pc = PSO_IMEM;
    worker[previous_slot] = 0;
    worker[RSL_COMMAND] = incoming ? 0 : (0x34080000u | command); /* ORI r8,zero,command. */
    /* Identical issue PCs and an untouched register until the distant
       export. The RSP LW has at least one independent slot before use. */
    worker[r->slot] = incoming ? (r->port == RSL_IN_DMEM ? 0x8c080000u | RSL_SOURCE : 0x40082000u) :
                      (r->control == RSL_QUIET ? 0 : 0x40882000u);
    dmem[PSO_BEGIN / 4] = dmem[PSO_END / 4] = dmem[RSL_RESULT / 4] = SENTINEL;
    dmem[RSL_SOURCE / 4] = r->port == RSL_IN_DMEM && r->control == RSL_CONTROL ? RSL_NEW : SENTINEL;
    dmem[RSL_SOURCE / 4 - 1] = SENTINEL;
    dmem[RSL_SOURCE / 4 + 1] = ~SENTINEL;
    if (r->port == RSL_IN_STATUS && r->control == RSL_CONTROL)
        *sp_status = SP_WSTATUS_SET_SIG0;
    sync_bus();

    rsl_install_cpu(r);
    RSL_LIVE = (struct rsl_live){
        .clock.common = {.phase = r->phase, .ram = r->port == RSL_IN_DMEM ? 0xa4000000u | RSL_SOURCE : 0xa4040010u},
        .origin = origin,
    };
    const struct state before = state();
    if (!quiet(&before) || (before.sp & (CHECK_BITS & ~SIGNAL_BITS)) != SP_STATUS_HALTED ||
        sp[5] || sp[6] || (C0_CAUSE() & RSL_IP2)) {
        r->flags = BAD_SETUP;
        return;
    }

    /* The copied worker warms before taking the RI edge. No accessor
       or stack traffic runs between launch and the sole CPU operation. */
    ((void (*)(struct rsl_live *))(uintptr_t)PSO_CODE)(&RSL_LIVE);
    r->clock = RSL_LIVE.clock;
    struct state after = state();
    const bool interrupt = !incoming && r->control != RSL_QUIET && rsl_interrupt(r);
    const bool signal = r->port == RSL_IN_STATUS ? r->control != RSL_QUIET :
                        !incoming && !interrupt && r->control != RSL_QUIET;
    const uint32_t other = before.sp & (SIGNAL_BITS & ~SP_STATUS_SIG0);
    r->status = after.sp;
    r->irq = after.mi;
    r->cause = C0_CAUSE();
    after.mi &= ~1u;
    if (!quiet(&after) || sp[5] || sp[6])
        r->flags |= BAD_DEVICE;
    r->word = dmem[RSL_SOURCE / 4];
    r->rsp = dmem[RSL_RESULT / 4];
    r->guard[0] = dmem[RSL_SOURCE / 4 - 1];
    r->guard[1] = dmem[RSL_SOURCE / 4 + 1];
    r->guard[2] = dmem[PSO_END / 4];
    if ((r->status & CHECK_BITS) != (other | SP_STATUS_HALTED | SP_STATUS_BROKE | (signal ? SP_STATUS_SIG0 : 0)) ||
        r->irq != (before.mi | interrupt) || !!(r->cause & RSL_IP2) != interrupt ||
        dmem[PSO_BEGIN / 4] != PSO_BEGIN_WORD || r->guard[2] != PSO_END_WORD)
        r->flags |= BAD_COMPLETION;
    if (r->guard[0] != SENTINEL || r->guard[1] != ~SENTINEL ||
        r->word != (r->port == RSL_IN_DMEM && r->control != RSL_QUIET ? RSL_NEW : SENTINEL))
        r->flags |= BAD_DATA;

    const uint32_t *const edge = r->clock.ri_edge, *const s = r->clock.common.stamp;
    if (!rsl_clock_valid(r, origin) || edge[1] - edge[0] > ANCHOR_POLL_MAX ||
        s[2] - edge[1] < MIS_ANCHOR_SETTLE || s[2] - edge[1] > ANCHOR_MAX_AGE ||
        s[10] - edge[1] > REFRESH_WINDOW || after.ri != edge[2] ||
        ((before.ri ^ edge[2]) & ~MIS_RI_BANK))
        r->flags |= BAD_CLOCK;

    if (r->port == RSL_IN_DMEM) {
        if ((r->rsp != SENTINEL && r->rsp != RSL_NEW) ||
            (r->control != RSL_TIMED && r->rsp != r->word))
            r->flags |= BAD_SAMPLE;
    } else if (r->port == RSL_IN_STATUS) {
        if ((r->rsp & (CHECK_BITS & ~SP_STATUS_SIG0)) != other ||
            (r->control != RSL_TIMED && !!(r->rsp & SP_STATUS_SIG0) != signal))
            r->flags |= BAD_SAMPLE;
    } else if (r->rsp != command ||
               (r->port == RSL_OUT_STATUS && (r->clock.value & (CHECK_BITS & ~SP_STATUS_SIG0)) != other) ||
               (r->control != RSL_TIMED && (r->clock.value & (r->port == RSL_OUT_STATUS ? SP_STATUS_SIG0 : RSL_IP2)))) {
        r->flags |= BAD_SAMPLE;
    }
}

static void rsl_restore(void)
{
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    accu_probe_restore_sp_video();
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (rsl_saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *rsl_mask = mask;
    sync_bus();
}

/* Incoming rows use the last visible CPU store. Outgoing rows use the
   first CPU observation that sees the RSP command. Index by RCP phase. */
static unsigned rsl_boundary(unsigned port, unsigned phase)
{
    static const uint8_t early[RSL_PORTS][3] = {
        {121, 122, 121}, {118, 119, 118}, {123, 123, 122}, {142, 143, 142},
    };
    return early[port][phase % 3];
}

static void rsl_score(const struct rsl_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct rsl_row *const r = &p->rows[i];
        const uint32_t *const s = r->clock.common.stamp;
        const int close = 2 * (int)(s[7] - s[2]) + (int)(s[8] - s[7]) - (int)(s[1] - s[0]);
        const bool incoming = rsl_incoming(r);
        const int cost = incoming ? 3 : r->port == RSL_OUT_CAUSE ? 4 : 25 + ((r->phase + r->age) % 3 == 1);
        accu_timing_in_range(close - (int)r->age, cost, cost);
        if (r->control == RSL_TIMED) {
            const unsigned boundary = rsl_boundary(r->port, r->phase) +
                                      (r->slot == RSL_FIRST_SLOT ? 0 : RSL_CLOCK_SPAN);
            const bool visible = incoming ? r->age <= boundary : r->age >= boundary;
            /* A wrong sampled latch is a measured edge miss. Express its
               distance from the expected side of the edge in CPU clocks. */
            const bool saw = r->port == RSL_IN_DMEM ? r->rsp == RSL_NEW :
                             !!((incoming ? r->rsp : r->clock.value) &
                                (r->port == RSL_OUT_CAUSE ? RSL_IP2 : SP_STATUS_SIG0));
            const int relative = (int)r->age - (int)boundary;
            const int distance = incoming ? relative - 1 : relative;
            const int miss = visible == saw ? 0 : (distance < 0 ? distance : distance + 1);
            accu_timing_in_range(miss, 0, 0);
        }
    }
}

static void rsl_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    rsl_saved_mask = *rsl_mask;
    accu_on_cleanup(rsl_restore);
    *rsl_mask = 0x556; /* SP alone can assert the measured CPU IP2 line. */
    struct rsl_packet *const p = &RSL_PACKET;
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == 2;
    const uint32_t begin = TICKS_READ();
    *p = (struct rsl_packet){
        .magic = RSL_MAGIC, .version = 1, .stride = sizeof(struct rsl_row),
        .expected = profile ? RSL_ROWS : PHASES * 2 * RSL_PORTS * 4, .profile = profile,
        .code = PSO_CODE, .launch = PSO_CODE + 4 * (pso_release - pso_cpu),
        .access = PSO_CODE + 4 * (pso_signal - pso_cpu),
        .imem = PSO_IMEM, .source = RSL_SOURCE, .result = RSL_RESULT, .base_slot = RSL_FIRST_SLOT,
    };
    const size_t rsp_words = pso_rsp_end - pso_rsp;
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        reciprocal_gate_end - reciprocal_gate != pso_gate_end - pso_hot ||
        4 * (pso_signal - pso_cpu + 1 + MIS_PROBE_WORDS + (mis_tail_end - mis_tail) +
             (mis_anchor_end - mis_anchor)) > MIS_CODE_BYTES) {
        p->flags = BAD_SETUP;
    } else {
        vi[2] = PSO_WIDTH;
        volatile uint32_t *const worker = imem + PSO_IMEM / 4;
        for (unsigned i = 0; i < rsp_words; ++i)
            worker[i] = i < 3 || i >= 3 + 3 * SAMPLES ? pso_rsp[i] : 0;
        worker[RSL_EXPORT] = 0xac080000u | RSL_RESULT;
        sync_bus();
        unsigned previous = RSL_FIRST_SLOT;
        for (unsigned phase = 0; phase < PHASES && !(p->flags & BAD_SETUP); ++phase)
            for (unsigned epoch = 0; epoch < 2; ++epoch)
                for (unsigned port = 0; port < RSL_PORTS; ++port) {
                    const unsigned kind = reverse ? RSL_PORTS - 1 - port : port;
                    const unsigned lo = kind <= RSL_IN_DMEM ? RSL_IN_FIRST : RSL_OUT_FIRST;
                    const unsigned hi = kind <= RSL_IN_DMEM ? RSL_IN_LAST : RSL_OUT_LAST;
                    const unsigned launch = reverse ? PHASES - 1 - phase : phase;
                    const unsigned compact_lo = rsl_boundary(kind, launch) - (kind > RSL_IN_DMEM);
                    const unsigned steps = profile ? hi - lo + 1 : 2;
                    for (unsigned i = 0; i < steps + 2; ++i) {
                        const unsigned step = reverse ? steps + 1 - i : i;
                        const bool timed = step < steps;
                        const unsigned late = reverse ? 1 - epoch : epoch;
                        struct rsl_row *const r = &p->rows[p->count++];
                        *r = (struct rsl_row){
                            .phase = launch, .slot = RSL_FIRST_SLOT + late * RSL_SPAN,
                            .port = kind, .control = timed ? RSL_TIMED : step - steps + 1,
                            .age = (timed ? (profile ? lo : compact_lo) + step : hi) + late * RSL_CLOCK_SPAN,
                        };
                        rsl_visit(r, p->origin, previous);
                        previous = r->slot;
                        p->flags |= r->flags;
                    }
                }
    }
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - begin;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        rsl_score(p);
    accu_probe_capture(RSL_ID, p, sizeof *p + p->count * sizeof(struct rsl_row));
}

static const struct accu_parameter_range rsl_ranges[] = {{1, 2, 1, "Full latch sweep, forward or reverse"}};
static const struct accu_parameters rsl_parameters = {.ranges = rsl_ranges, .range_count = 1};
const struct accu_test_meta accu_rsl_meta = {.parameters = &rsl_parameters};

#undef RSL_LIVE
#undef RSL_PACKET
