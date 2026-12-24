enum {
    RSL_ID = 2859, RSL_MAGIC = 0x52534c31, /* RSL1 */
    RSL_STORE_FIRST = 0, RSL_STORE_SECOND = 2, RSL_STORE_SPACED = 4, RSL_STORE_ADJACENT = 5,
    RSL_LOAD = 6, RSL_CONSUMER, RSL_TAIL, RSL_CLOSE,
    RSL_SEED = 0x74e09162, RSL_INPUT = 0x4152c3d7, RSL_MI_VERSION = 0x02020102,
    RSL_GUARD_BYTES = 16, RSL_SINK_BYTES = 16 + 2 * RSL_GUARD_BYTES,
};
enum { RSL_DRY, RSL_PI, RSL_VI, RSL_MI, RSL_TARGETS };
enum { RSL_NONE, RSL_ADJACENT, RSL_SPACED, RSL_PREDECESSORS };
enum { RSL_INDEPENDENT, RSL_DEPENDENT, RSL_USES };
enum { RSL_SHAPES = RSL_PREDECESSORS * RSL_USES, RSL_ROWS = RSL_TARGETS * RSL_SHAPES * PHASES };

struct rsl_row {
    uint32_t target, predecessor, use, phase, flags, cycles, load_slot_phase,
             before, after, pi_before, pi_after, ri_before, ri_after;
    struct bracket refresh;
    uint32_t stamps[6], value, tags[2], ram[4], guards[8];
};

struct rsl_packet {
    uint32_t magic, version, stride, parameter, count, expected, flags, origin,
             load_pc, elapsed, vi_control, h_start, v_start, ri_restored;
    struct rsl_row rows[RSL_ROWS];
};

#define RSL_PACKET (*(struct rsl_packet *)ACCU_SCRATCH(probe_packet))

static const uintptr_t rsl_target[RSL_TARGETS] = {
    [RSL_PI] = 0xa4600010, [RSL_VI] = 0xa4400000, [RSL_MI] = 0xa4300004,
};

_Static_assert(sizeof(struct rsl_row) == 144 && offsetof(struct rsl_packet, rows) == 56 &&
               sizeof RSL_PACKET <= ACCU_probe_packet_BYTES && RSL_CLOSE + AKR_CLOSE_WORDS <= AKR_SLOTS,
               "RSL1 wire and installed body layout");
_Static_assert(PAR_LIVE + AKR_WORK_BYTES <= AKR_RAM - RSL_GUARD_BYTES &&
               AKR_RAM + 16 + RSL_GUARD_BYTES <= AKR_STACK - 64,
               "RSL1 guards and sink fit between the worker and fixed stack");

static void rsl_install(bool dry, unsigned predecessor, unsigned use)
{
    uint32_t image[PAR_CODE_MAX / sizeof(uint32_t)];
    const size_t bytes = sizeof(uint32_t) * (akr_end - akr_image);
    memcpy(image, akr_image, bytes);
    uint32_t *const body = image + (akr_body - akr_image);

    /* VR4300 UM §§4.6.5 and 4.6.7. Separate the first two stores so
       successive cached stores cannot shift the nominal load slot.
       Move only the last store or replace it with a same-slot NOP. */
    body[RSL_STORE_FIRST] = akr_ops[AKR_SW_FIRST];
    body[RSL_STORE_SECOND] = akr_ops[AKR_SW_SECOND];
    if (predecessor != RSL_NONE)
        body[predecessor == RSL_ADJACENT ? RSL_STORE_ADJACENT : RSL_STORE_SPACED] = akr_ops[AKR_SW_THIRD];
    if (!dry)
        body[RSL_LOAD] = load(5, 2, 0); /* lw v0,0(a1); the same PC and opcode for PI, VI and MI */
    body[RSL_CONSUMER] = akr_ops[use == RSL_DEPENDENT ? AKR_DEP_SW : AKR_INDEP_SW];
    body[RSL_TAIL] = akr_ops[AKR_ORI];
    memcpy(body + RSL_CLOSE, akr_closer, AKR_CLOSE_WORDS * sizeof(*body));
    accu_install_code((void *)PAR_CODE, image, bytes);
}

static void rsl_clear_sink(void)
{
    data_cache_hit_writeback_invalidate((void *)(AKR_RAM - RSL_GUARD_BYTES), RSL_SINK_BYTES);
    volatile uint32_t *const ram = UncachedAddr((void *)(AKR_RAM - RSL_GUARD_BYTES));
    for (unsigned i = 0; i < 12; ++i)
        ram[i] = i < 4 || i >= 8 ? GUARD : RSL_SEED;
    dma_barrier();
}

static void rsl_validate(struct rsl_row *r)
{
    const struct akr_work *const w = &AKR_LIVE;
    memcpy(r->stamps, w->stamp, sizeof r->stamps);
    memcpy(r->tags, w->tags, sizeof r->tags);
    r->value = w->value;

    const unsigned open = 2 * ((r->stamps[2] - RSL_PACKET.origin) % 3u) + r->stamps[1] - r->stamps[0] - 1;
    if (!accu_count_phase_cycles(r->stamps, &r->cycles) || open != r->phase)
        r->flags |= BAD_STAMP;
    /* Report the scheduled phase at the common LW PC. A possible stall
       before that LW is part of the elapsed span under investigation. */
    r->load_slot_phase = (open + 1 + RSL_LOAD) % PHASES;
    if (!akr_hot(r->tags[0]) || !akr_hot(r->tags[1]))
        r->flags |= AKR_BAD_TAG;
    if ((r->ri_before | r->ri_after) & AKR_RI_ENABLE || vi[0] || vi[9] ||
        vi[10] != 0x03ff0000 || accu_refresh_devices_busy())
        r->flags |= AKR_BAD_REFRESH;
    if (r->pi_before || r->pi_after || (*mi & MI_PI))
        r->flags |= BAD_IRQ;

    const uint32_t expected = r->target == RSL_DRY ? RSL_INPUT : r->target == RSL_MI ? RSL_MI_VERSION : 0;
    if (r->before != expected || r->after != expected || r->value != expected)
        r->flags |= BAD_VALUE;

    const uint32_t lanes[] = {
        r->stamps[0], r->stamps[1],
        r->predecessor == RSL_NONE ? RSL_SEED : r->stamps[2],
        r->use == RSL_DEPENDENT ? expected : RSL_INPUT,
    };
    const volatile uint32_t *const cached = (void *)AKR_RAM;
    const volatile uint32_t *const backing = UncachedAddr((void *)(AKR_RAM - RSL_GUARD_BYTES));
    for (unsigned i = 0; i < 4; ++i)
        r->ram[i] = cached[i];
    data_cache_hit_writeback((void *)AKR_RAM, 16);
    dma_barrier();
    for (unsigned i = 0; i < 4; ++i) {
        r->guards[i] = backing[i];
        r->guards[i + 4] = backing[i + 8];
        if (r->ram[i] != lanes[i] || backing[i + 4] != lanes[i] || r->guards[i] != GUARD || r->guards[i + 4] != GUARD)
            r->flags |= BAD_DATA;
    }
}

static bool rsl_sample(struct accu_result *result, struct rsl_row *r)
{
    const volatile uint32_t *const reg = (void *)rsl_target[r->target];
    rsl_clear_sink();
    r->before = r->target == RSL_DRY ? RSL_INPUT : *reg;
    r->pi_before = pi[REG_STATUS];
    AKR_LIVE = (struct akr_work){.origin = RSL_PACKET.origin, .phase = r->phase, .input = RSL_INPUT};

    struct accu_refresh_edge edge;
    if (!accu_refresh_window(result, false, &edge)) {
        r->flags |= AKR_BAD_REFRESH;
        return false;
    }
    r->ri_before = *ri;
    /* The existing AKR1 image leaves a1 intact. It fills its code,
       warms and tags the sink, gates the opening, and returns before
       the next C access to the trace. */
    ((void (*)(struct akr_work *, const volatile uint32_t *))PAR_CODE)(&AKR_LIVE, reg);
    r->ri_after = *ri;
    if (!accu_refresh_resume(result)) {
        r->flags |= AKR_BAD_REFRESH;
        return false;
    }
    r->refresh = (struct bracket){edge.lower, edge.upper};
    r->after = r->target == RSL_DRY ? RSL_INPUT : *reg;
    r->pi_after = pi[REG_STATUS];
    rsl_validate(r);
    return !r->flags;
}

static uint32_t rsl_expected(const struct rsl_row *r)
{
    if (r->target == RSL_DRY)
        return 10;
    const unsigned pre = r->predecessor == RSL_ADJACENT;
    const unsigned phase = (r->phase + pre) % 3;
    const unsigned idle = r->target == RSL_MI ? 21 - (phase == 1) : 31 + (phase == 0);
    return idle + pre + r->use;
}

static void rsl_score(struct accu_result *result, const struct rsl_packet *p)
{
    const struct rsl_row *cells[RSL_TARGETS][RSL_PREDECESSORS][RSL_USES][PHASES];
    for (unsigned i = 0; i < p->count; ++i) {
        const struct rsl_row *const r = &p->rows[i];
        const uint32_t clocks = rsl_expected(r);
        accu_timing_check(result, r->cycles, clocks, clocks);
        cells[r->target][r->predecessor][r->use][r->phase] = r;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct rsl_row *const r = &p->rows[i];
        if (r->predecessor != RSL_NONE) {
            /* Paired at the successor phase, the adjacent SW has a
               one-clock excess. The spaced SW matches the same phase. */
            const unsigned pre = r->target != RSL_DRY && r->predecessor == RSL_ADJACENT;
            const unsigned phase = (r->phase + pre) % PHASES;
            const uint32_t control = cells[r->target][RSL_NONE][r->use][phase]->cycles;
            accu_timing_check(result, (int32_t)r->cycles - (int32_t)control, pre, pre);
        }
        if (r->use == RSL_DEPENDENT) {
            const unsigned use = r->target != RSL_DRY;
            const uint32_t control = cells[r->target][r->predecessor][RSL_INDEPENDENT][r->phase]->cycles;
            accu_timing_check(result, (int32_t)r->cycles - (int32_t)control, use, use);
        }
    }
}

static void rsl_finish(struct accu_result *result)
{
    struct rsl_packet *const p = &RSL_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->ri_restored = *ri;
    if (!(p->ri_restored & AKR_RI_ENABLE))
        p->flags |= BAD_RESTORE;
    if (result->kind == ACCU_DIFFERENT && !p->flags) {
        p->flags |= AKR_BAD_REFRESH;
    } else if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->count, p->expected);
        if (p->flags)
            accu_exact(result, p->flags, 0);
        else if (p->count == p->expected)
            rsl_score(result, p);
    }
    accu_probe_capture(RSL_ID, p, offsetof(struct rsl_packet, rows) + p->count * sizeof(struct rsl_row));
}

static void pi_resident_store_read(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct rsl_packet *const p = &RSL_PACKET;
    memset(p, 0, offsetof(struct rsl_packet, rows));
    p->elapsed = TICKS_READ();
    p->magic = RSL_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct rsl_row);
    p->parameter = accu_test_argument();
    p->expected = RSL_ROWS;
    p->load_pc = PAR_CODE + AKR_BODY_PC + 4 * RSL_LOAD;
    accu_after_cleanup(rsl_finish);
    if (akr_end - akr_image > PAR_CODE_MAX / 4 || !accu_guard_rcp_origin(&p->origin) ||
        accu_refresh_devices_busy() || pi[REG_STATUS] || (*mi & MI_PI)) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->vi_control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    if (p->vi_control || p->h_start || p->v_start != 0x03ff0000 || !accu_refresh_begin(result)) {
        p->flags |= AKR_BAD_REFRESH;
        return;
    }

    const bool reverse = p->parameter == 2;
    for (unsigned i = 0; i < 2 * RSL_SHAPES; ++i) {
        const unsigned shape = reverse ? 2 * RSL_SHAPES - 1 - i : i;
        const bool dry = shape < RSL_SHAPES;
        const unsigned predecessor = shape % RSL_SHAPES / RSL_USES, use = shape % RSL_USES;
        rsl_install(dry, predecessor, use);
        const unsigned visits = (dry ? 1 : RSL_TARGETS - 1) * PHASES;
        for (unsigned j = 0; j < visits; ++j) {
            const unsigned slot = reverse ? visits - 1 - j : j;
            struct rsl_row *const r = &p->rows[p->count++];
            *r = (struct rsl_row){
                .target = dry ? RSL_DRY : RSL_PI + slot / PHASES,
                .predecessor = predecessor, .use = use, .phase = slot % PHASES,
            };
            const bool ok = rsl_sample(result, r);
            p->flags |= r->flags;
            if (!ok)
                return;
        }
    }
}

static const struct accu_parameter_range rsl_ranges[] = {{1, 2, 1, "Forward or reverse resident store sweep"}};
static const struct accu_parameters rsl_parameters = {.ranges = rsl_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2859 = {.parameters = &rsl_parameters};
