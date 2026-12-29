#define DLH_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.460.si_direct_lw_history")))

enum {
    DLH_MAGIC = 0x444c4831, DLH_PHASES = 3, DLH_ROWS = 6 * DLH_PHASES,
    DLH_SETUP = 1, DLH_ACQUIRE = 2, DLH_DATA_ERROR = 4,
    DLH_PHASE = 8, DLH_PATH = 16,
    DLH_SLOT_ZERO = 79, DLH_PRIMARY_HISTORY = 76, DLH_CONTROL_HISTORY = 75,
    /* SPP1 late read's lower aperture in CPU clocks from its first tap. */
    DLH_APERTURE = 1960, DLH_SERVICE = 30,
};

struct dlh_sample {
    uint32_t open[3], close[3], data, reserved;
};

struct dlh_guard {
    uint32_t close[3], data;
};

struct dlh_live {
    uint32_t payload, steps, history, ri_before, ri_paused, pause_start, pause_end, origin;
    struct dlh_guard guard[DLH_GUARDS];
    struct dlh_sample sample[DLH_READS];
};

struct dlh_bus {
    uint32_t si, mi, dram, mask, ri, busy, sp_pc;
};

struct dlh_row {
    uint32_t position, step, age, error, flags, offer, phase, phase_requested;
    struct dlh_bus before, after;
    struct dlh_live live;
    uint32_t expected[DLH_READS], observed[DLH_READS];
};

struct dlh_packet {
    uint32_t magic, version, profile, stride, count, flags, pc, elapsed;
    uint32_t pif[2][WORDS];
    struct prb_group witness;
    struct dlh_row rows[DLH_ROWS];
};

_Static_assert(offsetof(struct dlh_live, payload) == DLH_PAYLOAD &&
               offsetof(struct dlh_live, guard) == DLH_GUARD_RING &&
               offsetof(struct dlh_live, pause_end) == DLH_PAUSE_END &&
               offsetof(struct dlh_live, sample) == DLH_VISITS &&
               offsetof(struct dlh_sample, close) == DLH_CLOSE &&
               offsetof(struct dlh_sample, data) == DLH_DATA &&
               sizeof(struct dlh_sample) == DLH_VISIT_BYTES &&
               sizeof(struct dlh_live) == DLH_LIVE_BYTES &&
               sizeof(struct dlh_packet) <= DLH_LIVE - (ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET) &&
               DLH_LIVE + DLH_LIVE_BYTES <= DLH_CODE &&
               DLH_CODE + DLH_CODE_BYTES <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET + ACCU_probe_packet_BYTES &&
               (DLH_LIVE & 15) == 0 && DLH_LIVE_BYTES <= 8192 &&
               (DLH_CODE & 31) == 0 && DLH_CODE_BYTES <= 16384,
               "DLH1 packet and fixed cache regions");

extern const uint32_t dlh_image[], dlh_lw[], dlh_end[];
typedef unsigned dlh_runner(struct dlh_live *, unsigned, uint32_t, uint32_t);

static DLH_TEXT void dlh_bus(struct dlh_bus *b)
{
    b->si = si[SI_STATUS];
    b->mi = *mi_irq;
    b->dram = si[SI_DRAM];
    b->mask = *mi_mask;
    b->ri = *(volatile const uint32_t *)DLH_RI;
    b->busy = accu_refresh_devices_busy();
    b->sp_pc = *(volatile const uint32_t *)0xa4080000u;
}

static DLH_TEXT bool dlh_quiet(const struct dlh_bus *b)
{
    return !b->busy && !(b->si & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) &&
           !(b->mi & MI_SI) && (b->ri & DLH_RI_ENABLE);
}

static DLH_TEXT const uint32_t *dlh_reference(const struct dlh_live *t, unsigned entry)
{
    if (t->steps < DLH_GUARDS - 1)
        return NULL;

    /* Rebuild the signature from the retained ring, oldest to newest. */
    uint32_t history = 0;
    const struct dlh_guard *previous = &t->guard[(t->steps + 1) % DLH_GUARDS];
    if (!puc_taps(previous->close) || previous->data != t->payload)
        return NULL;
    for (unsigned i = 2; i <= DLH_GUARDS; ++i) {
        const struct dlh_guard *const g = &t->guard[(t->steps + i) % DLH_GUARDS];
        const uint32_t ticks = g->close[0] - previous->close[0];
        const unsigned periods = (ticks + DLH_PERIOD / 4) / (DLH_PERIOD / 2);
        if (!puc_taps(g->close) || g->data != t->payload || periods < 31 || periods > 33 ||
            ticks - periods * (DLH_PERIOD / 2) + 2 > 4)
            return NULL;
        history = (history << (periods - 30)) | ((1u << (periods - 31)) - 1);
        previous = g;
    }
    if ((history & 0x0fffffff) != t->history ||
        (t->history != pxs_history[entry][0] && t->history != pxs_history[entry][1]))
        return NULL;

    return previous->close;
}

static DLH_TEXT unsigned dlh_grade(struct dlh_row *r, const struct prb_group *w)
{
    struct dlh_live *const t = &r->live;
    if (r->error == DLH_PAYLOAD_ERROR)
        return DLH_DATA_ERROR;
    if (r->error == DLH_OFF_GRID || r->error == DLH_NO_HISTORY)
        return DLH_ACQUIRE;
    if (r->error)
        return DLH_PHASE;
    if (t->steps >= DLH_LIMIT)
        return DLH_ACQUIRE;
    const uint32_t *const reference = dlh_reference(t, r->position - DLH_CONTROL_HISTORY);
    if (!reference)
        return DLH_ACQUIRE;
    const struct dlh_sample *const first = &t->sample[0];
    if (!puc_taps(first->open))
        return DLH_PHASE;
    const int age = puc_clocks(reference, first->open);
    r->phase = (2 * ((first->open[0] - w->origin) % 3) + puc_half(first->open) + 6) % 3;
    if (age < DLH_AGE || age > DLH_AGE + 4 * DLH_PERIOD + DLH_PHASES - 1)
        return DLH_PHASE;
    const unsigned aperture = (age + DLH_APERTURE) % DLH_PERIOD;
    const int advance = (age + DLH_APERTURE + DLH_PERIOD - 1) / DLH_PERIOD - DLH_SERVICE;
    r->offer = r->position + advance;
    unsigned flags = 0;
    if ((unsigned)age - r->age >= DLH_PHASES || advance != (int)r->step ||
        r->phase != r->phase_requested || aperture < 32 || aperture > 64 ||
        (t->ri_before ^ t->ri_paused) != DLH_RI_ENABLE ||
        first->open[0] - t->pause_start < 256 || t->pause_end - t->pause_start > 24000)
        flags |= DLH_PHASE;

    /* Resolve whole words from the original reference. The phase
       allowance is the same two-Count endpoint skew as PXS1, far
       smaller than a word. A later first admission shifts the start
       of one continuous recovery path, not a set of individual waits. */
    const int guard = (int)r->position - DLH_SLOT_ZERO;
    int next = pxs_next(guard + advance);
    const uint32_t *prior = reference;
    for (unsigned i = 0; i < DLH_READS; ++i) {
        const struct dlh_sample *const s = &t->sample[i];
        r->expected[i] = DLH_SERVICE * (i + 1) + next - guard;
        next = pxs_next(next + 1);
        if (s->data != t->payload)
            flags |= DLH_DATA_ERROR;
        if (!puc_taps(s->open) || !puc_taps(s->close)) {
            flags |= DLH_PHASE;
            continue;
        }
        const int gap = puc_clocks(prior, s->open);
        const int clocks = puc_clocks(reference, s->close);
        r->observed[i] = (clocks + DLH_PERIOD / 2) / DLH_PERIOD;
        const int residue = clocks - (int)r->observed[i] * DLH_PERIOD;
        if ((i && (gap < 8 || gap >= DLH_PERIOD)) || puc_clocks(s->open, s->close) < DLH_APERTURE ||
            residue < -4 || residue > 4)
            flags |= DLH_PHASE;
        if (r->observed[i] != r->expected[i])
            flags |= DLH_PATH;
        prior = s->close;
    }
    return flags;
}

static DLH_TEXT void dlh_cleanup(void)
{
    struct accu_result refresh = {0};
    accu_refresh_fault();
    accu_refresh_cleanup(&refresh);
    accu_probe_restore_video();
}

static DLH_TEXT void si_direct_lw_history(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(dlh_cleanup);
    struct dlh_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    struct dlh_live *const live = (void *)DLH_LIVE;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset(p, 0, sizeof *p);
    p->magic = DLH_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof(struct dlh_row);
    p->pc = DLH_CODE + 4 * (dlh_lw - dlh_image);
    const uint32_t start = count_now();
    const size_t bytes = 4 * (dlh_end - dlh_image);
    const size_t witness_bytes = 4 * (si_parser_bridge_end - si_parser_bridge_image);
    struct accu_result refresh = {0};
    if (bytes > DLH_CODE_BYTES || witness_bytes > PRB_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(&refresh)) {
        p->flags = DLH_SETUP;
        goto finish;
    }

    for (unsigned i = 0; i < WORDS; ++i)
        p->pif[0][i] = pif_ram[i];
    if (p->pif[0][WORDS - 1] & 0xff) {
        p->flags = DLH_SETUP;
        goto finish;
    }

    accu_install_code((void *)PRB_CODE, si_parser_bridge_image, witness_bytes);
    prb_group_witness(&p->witness);
    if (p->witness.flags || p->witness.status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    accu_install_code((void *)DLH_CODE, dlh_image, bytes);

    for (unsigned i = 0; i < DLH_ROWS; ++i) {
        const unsigned cell = profile == DLH_REVERSE ? DLH_ROWS - 1 - i : i;
        struct dlh_row *const r = &p->rows[p->count++];
        const unsigned visit = cell / DLH_PHASES;
        r->position = visit == 0 ? DLH_CONTROL_HISTORY : DLH_PRIMARY_HISTORY;
        r->step = visit == 0 ? 1 : visit;
        r->age = DLH_AGE + (r->step - 1) * DLH_PERIOD;
        r->phase_requested = cell % DLH_PHASES;
        dlh_bus(&r->before);
        if (!dlh_quiet(&r->before)) {
            r->flags = DLH_SETUP;
            p->flags |= r->flags;
            break;
        }
        memset(live, 0, sizeof *live);
        live->payload = p->pif[0][(DLH_PIF - 0xbfc007c0u) / 4];
        live->origin = p->witness.origin;
        const unsigned entry = r->position - DLH_CONTROL_HISTORY;
        const unsigned gate = (r->phase_requested << 16) | r->age;
        r->error = ((dlh_runner *)DLH_CODE)(live, gate, pxs_history[entry][0], pxs_history[entry][1]);
        r->live = *live;
        dlh_bus(&r->after);
        r->flags = dlh_grade(r, &p->witness);
        if (!dlh_quiet(&r->after) || r->before.si != r->after.si ||
            ((r->before.mi ^ r->after.mi) & MI_SI) || r->before.dram != r->after.dram ||
            r->before.mask != r->after.mask || r->before.sp_pc != r->after.sp_pc ||
            ((r->before.ri ^ r->after.ri) & ~DLH_RI_BANK)) {
            r->flags |= DLH_SETUP;
            p->flags |= r->flags;
            break;
        }
        p->flags |= r->flags;
    }

    for (unsigned i = 0; i < WORDS; ++i) {
        p->pif[1][i] = pif_ram[i];
        if (p->pif[1][i] != p->pif[0][i])
            p->flags |= DLH_DATA_ERROR;
    }

finish:
    accu_refresh_cleanup(&refresh);
    if (refresh.kind == ACCU_DIFFERENT)
        p->flags |= DLH_SETUP;
    data_cache_hit_writeback_invalidate(live, sizeof *live);
    p->elapsed = count_now() - start;
    accu_exact(result, p->flags, 0);
    accu_probe_capture(SI_COMPLETION_OWNER, p,
                       offsetof(struct dlh_packet, rows) + p->count * sizeof(struct dlh_row));
}

#undef DLH_TEXT
