enum {
    PSA_SCOPE = 5, PSA_REVERSE = 6, PSA_MAGIC = 0x50534131, /* PSA1 */
    PSA_ORIGIN = 0x1a0000, PSA_SWEEP_DELAY = 24, PSA_LEAD = PSA_SWEEP_DELAY / 4,
    PSA_FINE = PSA_SWEEP_DELAY / 2 + 2, PSA_COARSE = PSA_SWEEP_DELAY / 4 + 2,
    PSA_PREFIXES = 4, PSA_PLANS = PSA_FINE + (PSA_PREFIXES - 1) * PSA_COARSE,
    PSA_CROSS = PDV_WINDOWS * PDV_DELIVERY_MODES,
    PSA_CELLS = PSA_CROSS * PSA_PLANS + 2 * PSA_PREFIXES,
};
static const uint8_t psa_buffers[PSA_PREFIXES] = {1, 13, 14, 32};

struct psa_row {
    struct pdv_row base;
    struct pdt_bank_trace bank;
    uint32_t buffers, delay;
    int32_t lead;
};

struct psa_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride, elapsed;
    struct pdt_fixture fixture;
    struct accu_result grade;
    uint32_t origin, screen_hash;
    struct psa_row rows[PDV_VISITS * PSA_CELLS];
};

_Static_assert(sizeof(struct psa_row) == 812 && offsetof(struct psa_packet, rows) == 172 &&
               sizeof(struct psa_packet) + 64 <= ACCU_probe_packet_BYTES, "PSA1 wire layout");
_Static_assert(PSA_ORIGIN >= (ACCU_SCRATCH_BASE & 0x1fffffffu) &&
               PSA_ORIGIN + PDV_SCREEN_BYTES <= (PDT_HANDLER & 0x1fffffffu) &&
               (PSA_ORIGIN >> 20) == (PDT_DEST >> 20) && PSA_ORIGIN % 64 == 0,
               "Original PDT1 framebuffer and PI destination");

extern const uint32_t pdt_issue[], pdt_restart[], psa_restart_return[], psa_end[], psa_prefill[];

static PDT_CODE bool psa_install(void)
{
    const uint32_t start = pdt_pc(pdt_compare_end), end = pdt_pc(psa_end);
    if (end - PDT_RUNNER > PDT_RUN_BYTES || !pdv_compare_image())
        return false;
    accu_install_code((void *)start, pdt_compare_end, end - start);
    accu_install_code((void *)pdt_pc(pdt_runner_prefill), psa_prefill, sizeof(uint32_t));
    const uint32_t two = (*pdt_chunk_limit & 0xffff0000u) | 2u;
    accu_install_code((void *)pdt_pc(pdt_chunk_limit), &two, sizeof two);
    pdp_install();
    return true;
}

static PDT_CODE void psa_select(struct psa_row *r, unsigned visit, unsigned cell)
{
    r->base.train.visit = visit;
    const unsigned plan = cell / PSA_CROSS;
    if (plan >= PSA_PLANS) {
        /* Empty V advances the first vector and natural restart.
           Compensate only after return to overlap the active offers. */
        const unsigned control = cell - PSA_PLANS * PSA_CROSS;
        r->base.window = 1;
        r->base.train.mode = PDT_I_CONFLICT;
        r->buffers = psa_buffers[control / 2];
        r->lead = -PSA_LEAD;
        r->delay = PSA_MAX_DELAY - PSA_SWEEP_DELAY * (1 - control % 2);
        return;
    }
    r->base.train.mode = (cell & 1) ? PDT_WARM : PDT_I_CONFLICT;
    r->base.window = (cell / PDV_DELIVERY_MODES) % PDV_WINDOWS;
    const bool fine = plan < PSA_FINE;
    const unsigned slot = fine ? plan : (plan - PSA_FINE) % PSA_COARSE;
    r->buffers = psa_buffers[fine ? 0 : 1 + (plan - PSA_FINE) / PSA_COARSE];
    /* Keep a nominal launch and direct restart for every prefix. Advance
       the first gate six Count in the sweep, then vary only warmed
       restart padding across 0–24 CPU cycles within that series. */
    r->lead = slot ? -PSA_LEAD : 0;
    r->delay = slot ? (slot - 1) * (fine ? 2 : 4) : 0;
}

static PDT_CODE void psa_measure(const struct pdt_fixture *f, struct psa_row *r)
{
    struct pdv_row *const b = &r->base;
    if (!pdv_window_at(b, true, PSA_ORIGIN)) {
        b->train.flags |= BAD_SETUP;
        return;
    }

    const uint32_t opening = *pdt_compare_open + r->lead;
    const uint32_t restart_pc = pdt_pc(pdt_restart);
    const uint32_t target = r->delay ? pdt_pc(psa_restart_return) - 4 * (r->delay - 2) : pdt_pc(pdt_issue);
    const uint32_t displacement = (uint32_t)((int32_t)(target - restart_pc - 4) / 4);
    const uint32_t restart = (*pdt_restart & 0xffff0000u) | (displacement & 0xffffu);
    accu_install_code((void *)pdt_pc(pdt_open_wait), &opening, sizeof opening);
    accu_install_code((void *)restart_pc, &restart, sizeof restart);

    const unsigned lengths[PDT_CHUNKS] = {4096, r->buffers * PDP_BUFFER};
    vi[3] = PIG_LINE;
    vi[4] = 0;
    sync_bus();
    pdt_measure_train(f, &b->train, 2, lengths, true, &r->bank, PDT_OPEN, PDT_OPEN + 192, PIG_LINE);
    vi[3] = f->vi[3];
    vi[4] = 0;
    sync_bus();
    if (b->train.time.edge.hi - b->train.time.edge.lo > 16)
        b->train.flags |= BAD_BEAM;
    b->origin_after = vi[1];
    b->vertical_after = vi[10];
    if (b->origin_after != b->origin_before || b->vertical_after != b->vertical_before)
        b->train.flags |= BAD_SETUP;
}

static PDT_CODE void psa_grade(struct accu_result *result, const struct psa_packet *p)
{
    /* Score separated endpoints of the observed second-vector service.
       Near the transition the VI brackets admit both outcomes. */
    static const struct pdt_band quiet[33] = {
        [1] = {1194, 1206}, [13] = {14854, 14894},
        [14] = {16038, 16078}, [32] = {36505, 36575},
    };
    static const struct pdt_band delayed[33] = {
        [1] = {1243, 1264}, [13] = {14917, 14945},
        [14] = {16139, 16167}, [32] = {36627, 36656},
    };
    static const struct pdt_band empty_delayed[33] = {
        [1] = {1225, 1245}, [13] = {14887, 14908},
        [14] = {16072, 16094}, [32] = {36540, 36569},
    };

    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct psa_row *const r = &p->rows[i];
        const struct pdt_arm *const a = &r->base.train;
        const struct pdt_live *const s = &a->time;
        const struct pdt_block *const first = &s->blocks[0], *const second = &s->blocks[1];
        const struct bracket resume = {first->resume, first->resume};
        ACCU_TIMING_WINDOW(pdt_subtract(first->issue, s->edge), (struct pdt_band){553 + r->lead, 595 + r->lead});
        ACCU_TIMING_WINDOW(pdt_arrival(first, false), (struct pdt_band){36505, 36638});
        const unsigned delay = r->delay / 2;
        ACCU_TIMING_WINDOW(pdt_subtract(second->issue, resume), (struct pdt_band){108 + delay, 116 + delay});
        const bool active_conflict = !r->base.window && a->mode == PDT_I_CONFLICT;
        const bool compensated = r->delay > PSA_SWEEP_DELAY;
        const bool late = r->delay == PSA_SWEEP_DELAY || r->delay == PSA_MAX_DELAY;
        const struct pdt_band service = pdt_arrival(second, false);
        if (compensated && late)
            ACCU_TIMING_WINDOW(service, empty_delayed[r->buffers]);
        else if (active_conflict && late)
            ACCU_TIMING_WINDOW(service, delayed[r->buffers]);
        else if (!active_conflict || !r->delay)
            ACCU_TIMING_WINDOW(service, quiet[r->buffers]);

        if (compensated || (active_conflict && (!r->delay || late))) {
            const int32_t end = late ? 12 : 0;
            ACCU_TIMING_WINDOW(pdt_subtract(second->issue, s->edge), (struct pdt_band){37540 + end, 37563 + end});
            ACCU_TIMING_WINDOW(pdt_subtract(second->issue, resume), (struct pdt_band){110 + delay, 114 + delay});
        }
        for (unsigned j = 0; j < 2; ++j) {
            const struct pdt_block *const b = &s->blocks[j];
            accu_timing_in_range(b->resume - b->eret, 2, 3);
        }
    }
    accu_timing_finish(result);
}

static PDT_CODE void psa_run(struct accu_result *result, unsigned profile)
{
    const uint32_t begin = TICKS_READ();
    struct psa_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct psa_packet){.magic = PSA_MAGIC, .version = 1, .profile = profile,
        .expected = PDV_VISITS * PSA_CELLS, .stride = sizeof(struct psa_row), .origin = PSA_ORIGIN};
    const size_t gate_bytes = (uintptr_t)pdv_gate_end - (uintptr_t)pdv_gate;
    if (!pdt_setup(&p->fixture) || gate_bytes > PDV_GATE_BYTES || !psa_install()) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code((void *)PDV_GATE, pdv_gate, gate_bytes);
        pdv_seed_screen(PSA_ORIGIN);
        for (unsigned i = 0; i < p->expected; ++i) {
            if ((pi[REG_STATUS] & 15) || (*mi & MI_PI)) {
                p->flags |= BAD_LATE_IRQ;
                break;
            }
            const unsigned visit = i / PSA_CELLS ^ (profile == PSA_REVERSE);
            const unsigned step = i % PSA_CELLS;
            struct psa_row *const r = &p->rows[p->complete++];
            psa_select(r, visit, visit ? PSA_CELLS - 1 - step : step);
            psa_measure(&p->fixture, r);
            p->flags |= r->base.train.flags;
        }
        if (!pdv_check_screen(PSA_ORIGIN, &p->screen_hash))
            p->flags |= BAD_DATA;
    }
    p->flags |= pdt_finish();
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    psa_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - begin;
    const size_t bytes = offsetof(struct psa_packet, rows) + p->complete * sizeof(struct psa_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(PDV_ID, p, bytes);
}
