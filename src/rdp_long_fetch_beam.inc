#define FETCH_BEAM_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.5.rdp_fetch_beam")))

enum {
    FETCH_BEAM_MAGIC = 0x52464231, /* RFB1 */
    FETCH_PAUSE_MAGIC = 0x52464232, /* RFB2 */
    FETCH_BEAM_SCRATCH = 0x1000, FETCH_BEAM_TYPE_OFF = 4096,
    FETCH_BEAM_SWEEP_START = 32, FETCH_BEAM_SWEEP_STEP = 16, FETCH_BEAM_SWEEP_STEPS = 18,
    FETCH_BEAM_PHASES = FETCH_BEAM_SWEEP_STEPS + 2,
    FETCH_BEAM_LAUNCHES = 2, FETCH_BEAM_LAUNCH_SHIFT = 128,
    FETCH_BEAM_ROWS = STAGGER_VISITS * FETCH_BEAM_LAUNCHES * 2 * FETCH_BEAM_PHASES,
    FETCH_PAUSE_STEP = 2, FETCH_PAUSE_STEPS = 9, FETCH_PAUSE_LINES = 2,
    FETCH_PAUSE_CUTS = 3, FETCH_PAUSE_KEYS = FETCH_PAUSE_LINES * FETCH_PAUSE_STEPS * FETCH_PAUSE_CUTS,
    FETCH_PAUSE_ROWS = STAGGER_VISITS * FETCH_PAUSE_KEYS * 2,
    FETCH_BEAM_BAD_VIDEO = 64, FETCH_BEAM_BAD_SAMPLE = 128,
};

struct fetch_beam_cut {
    struct stagger_sample current, mi;
};

struct fetch_beam_row {
    uint32_t sequence, flags, visit, visible, launch, first;
    uint32_t video_lo, video_hi, off_line, restore_line, h_before, h_after, control, origin;
    uint32_t epoch, beam_lo, beam_before, beam_after;
    struct stagger_sample run, offer, echo;
    uint32_t dp_before, sp_before, mi_before, refresh_before, ai_before, pi_si_before;
    uint32_t end, current, status, mi, ack, sp, sp_pc, refresh, beam, command_hash, guard;
    struct fetch_beam_cut cuts[STAGGER_SLOTS];
};

struct fetch_beam_report {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t start, end, bytes, page, scan, code, cpu_tap, hash;
    uint32_t vi[VI_REGS];
    struct fetch_beam_row rows[FETCH_PAUSE_ROWS];
};

#define beam_fetch (*(struct fetch_beam_report *)(ACCU_SCRATCH(probe_packet) + FETCH_BEAM_SCRATCH))

_Static_assert(FETCH_BEAM_SCRATCH + sizeof beam_fetch <= R0E_PACKET_OFFSET &&
               offsetof(struct rdp_vi_wrap_report, trials) <= FETCH_BEAM_SCRATCH,
               "RFB1 report and inherited RSC1 work row must be disjoint");
_Static_assert(sizeof(struct fetch_beam_cut) == 24 &&
               offsetof(struct fetch_beam_report, rows) == 112 &&
               sizeof(struct fetch_beam_row) == 560, "RFB1 packet layout");

extern const uint32_t accu_rdp_stagger_end_age[], accu_rdp_stagger_first_cut[];
extern const uint32_t accu_rdp_stagger_prev_line[], accu_rdp_stagger_line[];

FETCH_BEAM_CODE static bool fetch_beam_install(unsigned launch, unsigned first, unsigned line)
{
    uint32_t image[ACCU_rdp_0e_code_BYTES / 4];
    const size_t bytes = 4 * (accu_rdp_stagger_cpu_end - accu_rdp_stagger_cpu);
    const struct { const uint32_t *slot; uint16_t old, value; } patches[] = {
        {accu_rdp_stagger_end_age, STAGGER_END_AGE, launch},
        {accu_rdp_stagger_first_cut, STAGGER_FIRST_CUT, first},
        {accu_rdp_stagger_prev_line, STAGGER_LINE - 2, line - 2},
        {accu_rdp_stagger_line, STAGGER_LINE, line},
    };
    if (bytes > sizeof image)
        return false;
    memcpy(image, accu_rdp_stagger_cpu, bytes);
    for (unsigned i = 0; i < sizeof patches / sizeof *patches; ++i) {
        const size_t word = patches[i].slot - accu_rdp_stagger_cpu;
        if (word >= bytes / 4 || (image[word] & 0xffffu) != patches[i].old)
            return false;
        image[word] = (image[word] & 0xffff0000u) | patches[i].value;
    }
    accu_install_code(ACCU_SCRATCH(rdp_0e_code), image, bytes);
    return true;
}

FETCH_BEAM_CODE static bool fetch_beam_video(struct fetch_beam_row *r)
{
    /* Clear inherited scanout requests in both arms during the prior vblank.
       Use Count while the pixel type is disabled because VI CURRENT can stop. */
    if (!wait_line(518))
        return false;
    r->video_lo = TICKS_READ();
    r->off_line = vi[4];
    vi[0] = VI_CONTROL & ~3u;
    vi[9] = r->visible ? H_VISIBLE : 0;
    sync_bus();
    wait_until(TICKS_READ(), FETCH_BEAM_TYPE_OFF);
    r->restore_line = vi[4];
    vi[0] = VI_CONTROL;
    sync_bus();
    r->video_hi = TICKS_READ();
    if (!wait_line(0))
        return false;
    r->h_before = vi[9];
    return true;
}

FETCH_BEAM_CODE static void fetch_beam_capture(struct fetch_beam_row *r, const struct stagger_row *source)
{
    const struct stagger_plan *p = &source->plan;
    r->epoch = p->epoch;
    r->beam_lo = p->beam_lo;
    r->beam_before = p->beam_before;
    r->beam_after = p->beam_after;
    r->run = p->run;
    r->offer = p->offer;
    r->echo = p->echo;
    r->dp_before = source->dp_before;
    r->sp_before = source->sp_before;
    r->mi_before = source->mi_before;
    r->refresh_before = source->refresh_before;
    r->ai_before = source->ai_before;
    r->pi_si_before = source->pi_si_before;
    r->end = source->end;
    r->current = source->current;
    r->status = source->status;
    r->mi = source->mi;
    r->ack = source->ack;
    r->sp = source->sp;
    r->sp_pc = source->sp_pc;
    r->refresh = source->refresh;
    r->beam = source->beam;
    r->command_hash = source->command_hash;
    r->guard = source->guard;
    for (unsigned i = 0; i < STAGGER_SLOTS; ++i) {
        r->cuts[i].current = p->cuts[i].current;
        r->cuts[i].mi = p->cuts[i].mi;
    }
}

FETCH_BEAM_CODE static unsigned fetch_beam_check(const struct fetch_beam_row *r, unsigned line)
{
    unsigned errors = 0;
    const uint32_t expected_h = r->visible ? H_VISIBLE : 0;
    const unsigned restore_line = r->restore_line & 0x3fe;
    if (r->h_before != expected_h || r->h_after != expected_h ||
        r->control != VI_CONTROL || r->origin != beam_fetch.scan ||
        (r->off_line & 0x3fe) != 518 || (restore_line >= 32 && restore_line < 518) ||
        r->video_hi - r->video_lo < FETCH_BEAM_TYPE_OFF ||
        (r->beam_before & 0x3fe) != line - 2 || (r->beam_after & 0x3fe) != line)
        errors |= FETCH_BEAM_BAD_VIDEO;
    if ((r->dp_before & (BUSY | FREEZE)) || (r->sp_before & 0xd) != 1 ||
        (r->mi_before & (MI_DP | 1)) || r->offer.value != r->end ||
        (int32_t)(r->offer.hi - r->offer.lo) < 0 ||
        (int32_t)(r->echo.lo - r->offer.hi) < 0 ||
        (int32_t)(r->echo.hi - r->echo.lo) < 0)
        errors |= FETCH_BEAM_BAD_SAMPLE;
    bool saw_irq = false;
    for (unsigned i = 0; i < STAGGER_SLOTS; ++i) {
        const struct fetch_beam_cut *c = &r->cuts[i];
        if ((int32_t)(c->current.hi - c->current.lo) < 0 ||
            (int32_t)(c->mi.lo - c->current.hi) < 0 ||
            (int32_t)(c->mi.hi - c->mi.lo) < 0 ||
            (saw_irq && !(c->mi.value & MI_DP)))
            errors |= FETCH_BEAM_BAD_SAMPLE;
        saw_irq |= (c->mi.value & MI_DP) != 0;
    }
    return errors;
}

struct fetch_beam_key {
    unsigned launch, first, line;
};

FETCH_BEAM_CODE static struct fetch_beam_key fetch_beam_key(unsigned key, bool pause)
{
    if (pause) {
        /* Observe the first pause, then the next parcel and the next
           candidate scanout burst. Every selected cut is the first LW. */
        const unsigned cuts[FETCH_PAUSE_CUTS] = {48, 64, 176};
        unsigned center = STAGGER_END_AGE + FETCH_BEAM_LAUNCH_SHIFT;
        unsigned step = key / FETCH_PAUSE_CUTS % FETCH_PAUSE_STEPS;
        return (struct fetch_beam_key){
            center - (FETCH_PAUSE_STEPS / 2) * FETCH_PAUSE_STEP + step * FETCH_PAUSE_STEP,
            cuts[key % FETCH_PAUSE_CUTS],
            STAGGER_LINE + 2 * (key / (FETCH_PAUSE_CUTS * FETCH_PAUSE_STEPS)),
        };
    }
    const unsigned phase = key % FETCH_BEAM_PHASES;
    return (struct fetch_beam_key){
        STAGGER_END_AGE + key / FETCH_BEAM_PHASES * FETCH_BEAM_LAUNCH_SHIFT,
        phase < FETCH_BEAM_SWEEP_STEPS
            ? FETCH_BEAM_SWEEP_START + phase * FETCH_BEAM_SWEEP_STEP
            : STAGGER_FIRST_CUT + (phase - FETCH_BEAM_SWEEP_STEPS + 2) * 64,
        STAGGER_LINE,
    };
}

FETCH_BEAM_CODE static void rdp_long_fetch_beam_scope(struct accu_result *result, bool pause)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result) || !accu_probe_claim_ai_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    const unsigned keys = pause ? FETCH_PAUSE_KEYS : FETCH_BEAM_PHASES * FETCH_BEAM_LAUNCHES;
    const unsigned rows = pause ? FETCH_PAUSE_ROWS : FETCH_BEAM_ROWS;
    const size_t bytes = offsetof(struct fetch_beam_report, rows) + rows * sizeof(struct fetch_beam_row);
    memset(&beam_fetch, 0, bytes);
    beam_fetch.magic = pause ? FETCH_PAUSE_MAGIC : FETCH_BEAM_MAGIC;
    beam_fetch.version = 1;
    beam_fetch.count = rows;
    beam_fetch.stride = sizeof(struct fetch_beam_row);
    beam_fetch.start = stagger_report.start = PhysicalAddr(arena.upper);
    beam_fetch.end = stagger_report.end = beam_fetch.start + STAGGER_BYTES;
    beam_fetch.bytes = STAGGER_BYTES;
    beam_fetch.page = beam_fetch.start + STAGGER_PAGE;
    report.scan = beam_fetch.scan = PhysicalAddr(arena.scan);
    beam_fetch.code = (uintptr_t)ACCU_SCRATCH(rdp_0e_code);
    beam_fetch.cpu_tap = beam_fetch.code + 4 * (accu_rdp_stagger_current - accu_rdp_stagger_cpu) + 4;
    disable_interrupts();
    if (beam_fetch.start & (STAGGER_PAGE - 1) || !prepare_ai() || !quiet() || !configure_video()) {
        beam_fetch.flags = STAGGER_BAD_SETUP;
        goto export;
    }
    for (unsigned i = 0; i < VI_REGS; ++i)
        beam_fetch.vi[i] = vi[i];
    arena.upper[STAGGER_BYTES / 4 - 2] = 0xe9000000;
    arena.upper[STAGGER_BYTES / 4] = STAGGER_GUARD;
    data_cache_hit_writeback(arena.upper, STAGGER_BYTES + 8);
    beam_fetch.hash = stagger_report.hash = hash(UncachedAddr(arena.upper), STAGGER_BYTES / 2);

    struct stagger_row *const work = &stagger_report.rows[0][0];
    memset(work, 0, sizeof *work);
    for (unsigned visit = 0; visit < STAGGER_VISITS; ++visit) {
        for (unsigned i = 0; i < keys; ++i) {
            const struct fetch_beam_key key = fetch_beam_key(visit ? keys - 1 - i : i, pause);
            if (!fetch_beam_install(key.launch, key.first, key.line)) {
                beam_fetch.flags |= STAGGER_BAD_SETUP;
                goto export;
            }
            for (unsigned j = 0; j < 2; ++j) {
                struct fetch_beam_row *const r = &beam_fetch.rows[beam_fetch.complete];
                r->visit = visit;
                r->visible = visit ^ j;
                r->launch = key.launch;
                r->first = key.first;
                if (!fetch_beam_video(r)) {
                    beam_fetch.flags |= FETCH_BEAM_BAD_VIDEO;
                    goto export;
                }
                const bool ran = stagger_trial(work);
                fetch_beam_capture(r, work);
                r->h_after = vi[9];
                r->control = vi[0];
                r->origin = vi[1];
                r->flags = work->flags | (ran ? 0 : STAGGER_BAD_SETUP) | fetch_beam_check(r, key.line);
                if (pause && ((int32_t)(r->offer.lo - r->epoch) < (int32_t)key.launch ||
                              (int32_t)(r->cuts[0].current.lo - r->echo.hi) < 0 ||
                              (int32_t)(r->cuts[0].current.lo - r->epoch) < (int32_t)(key.launch + key.first)))
                    r->flags |= FETCH_BEAM_BAD_SAMPLE;
                r->sequence = ++beam_fetch.complete;
                beam_fetch.flags |= r->flags;
                if (!ran)
                    goto export;
            }
        }
    }
export:
    enable_interrupts();
    data_cache_hit_writeback(&beam_fetch, bytes);
    accu_probe_capture(PROBE_ID, &beam_fetch, bytes);
    accu_exact(result, beam_fetch.flags, 0);
}
