#include "si_serial_poll_turn.h"
#include "rdram/ri_collision_layout.h"

enum {
    SPT_MAGIC = 0x53505431, /* SPT1 */
    SPT_SHAM = 0, SPT_INDEPENDENT, SPT_ADJACENT, SPT_SEPARATED, SPT_TRAINS,
    SPT_ARM_QUIET = SPT_TRAINS, SPT_ARM_RECENT_EARLY, SPT_ARM_RECENT_LATE,
    SPT_VISITS = 2, SPT_TRAIN_CELLS = 2 * 2 * SPT_TRAINS,
    SPT_CELLS = SPT_TRAIN_CELLS + 3,
    SPT_ROWS = SPT_VISITS * SFE_PHASES * SPT_CELLS,
    SPT_BAD_DIRECT_STATUS = 128,
    SPT_DIRECT_STATUS = 0xb93,
};
struct spt_sample {
    uint32_t pc, origin, payload, edge[2], ri[2], guard[3], guard_value;
    uint32_t offer[3], store_close, pre[3], stamps[6], post[3], mi[3];
    uint32_t values[4], poll_stamps[3], returned, done, edge_seen;
};
struct spt_row {
    uint32_t visit, phase, place, posted, arm, flags, clocks;
    struct spt_sample s;
    uint32_t word, restored, restored_mi;
};
struct spt_packet {
    uint32_t magic, version, expected, count, flags, stride;
    uint32_t origin, original, guard, status, vi[2], worker, imem;
    struct spt_row row[SPT_ROWS];
};
extern const uint32_t spt_image[], spt_end[], spt_store[];
extern const uint32_t spt_idle[], spt_independent[], spt_adjacent[], spt_separated[];
extern const uint32_t spt_poll_body[], spt_poll_end[];
typedef void spt_worker(volatile struct spt_sample *, unsigned);

_Static_assert(offsetof(struct spt_sample, guard) == SPT_GUARD &&
               offsetof(struct spt_sample, offer) == SPT_OFFER &&
               offsetof(struct spt_sample, stamps) == SPT_STAMPS &&
               offsetof(struct spt_sample, values) == SPT_VALUES &&
               offsetof(struct spt_sample, done) == SPT_DONE &&
               sizeof(struct spt_sample) == SPT_TRACE_BYTES &&
               sizeof(struct spt_row) == 200 && offsetof(struct spt_packet, row) == 56 &&
               sizeof(struct sfo_packet) + sizeof(struct sfe_packet) + sizeof(struct spt_packet) +
                   sizeof(struct sfe_sp_save) <= ACCU_probe_packet_BYTES &&
               (SPT_IMEM & 0xfff) + SPT_POLL_WORDS * 4 <= 0x1000,
               "SPT1 live trace, packet and halted IMEM bounds");

static size_t spt_bytes(const volatile struct spt_packet *p)
{
    return offsetof(struct spt_packet, row) + p->count * sizeof p->row[0];
}

static void spt_capture(struct accu_result *result)
{
    (void)result;
    const uint8_t *const raw = ACCU_SCRATCH(probe_packet);
    const struct sfo_packet *const overlap = (const void *)raw;
    const size_t a = offsetof(struct sfo_packet, rows) + overlap->count * sizeof *overlap->rows;
    const struct sfe_packet *const fetch = (const void *)(raw + a);
    const size_t b = sfe_packet_bytes(fetch);
    const struct spt_packet *const poll = (const void *)(raw + a + b);
    accu_probe_capture(SSF_ID, raw, a + b + spt_bytes(poll));
}

static void spt_inspect(volatile struct spt_row *r, uint32_t error, uint32_t guard)
{
    const volatile struct spt_sample *const s = &r->s;
    const uint32_t watched = SI_BUSY | SI_ERROR | SI_INTERRUPT;
    const uint32_t active = (r->posted ? SI_BUSY : 0) | error;
    const bool loop = r->arm >= SPT_ARM_QUIET;
    uint32_t clocks;
    if (!s->done || !accu_count_phase_cycles(s->stamps, &clocks) ||
        2 * ((s->stamps[2] - s->origin) % 3) + s->stamps[1] - s->stamps[0] - 1 != r->phase) {
        r->flags |= SFE_BAD_PHASE;
        return;
    }
    r->clocks = clocks;
    const uint32_t projected = s->edge_seen ? 0 : 2 * RCS_PERIOD;
    if (s->edge[1] - s->edge[0] > 128 || s->offer[0] - s->edge[1] - projected < 128 ||
        s->mi[2] - s->edge[0] - projected > (loop ? 2900 : 1600) ||
        (!s->edge_seen && r->arm != SPT_ARM_QUIET) || s->ri[0] != s->ri[1] ||
        !(s->ri[0] & SSF_REFRESH) || (r->arm != SPT_ARM_QUIET && !(s->ri[0] & SSF_BANK)))
        r->flags |= SFE_BAD_RI;
    if ((s->pre[1] & watched) != active || s->post[0] - s->stamps[3] > 8)
        r->flags |= SFE_BAD_SI;
    if (loop) {
        const unsigned age = r->arm == SPT_ARM_QUIET ? SPT_QUIET_AGE : SPT_RECENT_AGE;
        const unsigned n = s->returned;
        if (s->guard_value != guard || s->offer[0] - s->guard[0] != age ||
            s->offer[1] - s->offer[0] != s->guard[1] - s->guard[0] ||
            s->guard[2] - s->guard[0] != 3 || s->offer[2] - s->offer[0] != 3)
            r->flags |= SFE_BAD_PHASE;
        if (n < 3 || n > SPT_POLLS || (s->post[1] & watched) != (error | SI_INTERRUPT)) {
            r->flags |= SFE_BAD_SI;
            return;
        }
        const uint32_t busy = s->values[(n & 1) ? 3 : 0], idle = s->values[(n & 1) ? 0 : 3];
        const uint32_t last = s->poll_stamps[(n - 2) % 3], first = s->poll_stamps[(n - 1) % 3];
        if ((busy & watched) != active || (idle & (SI_BUSY | SI_ERROR)) != error ||
            last - s->poll_stamps[(n - 3) % 3] - 1 > 160 || first - last - 1 > 160 ||
            s->stamps[3] - first > 64)
            r->flags |= SFE_BAD_SI;
    } else {
        if ((s->post[1] & watched) != active || (s->mi[1] & MI_SI))
            r->flags |= SFE_BAD_SI;
        if (r->arm == SPT_SHAM) {
            if (s->returned != SPT_TRAIN_WORDS)
                r->flags |= SFE_BAD_BODY;
        } else {
            uint32_t merged = 0;
            for (unsigned i = 0; i < 4; ++i) {
                if ((s->values[i] & watched) != active)
                    r->flags |= SFE_BAD_SI;
                if (r->posted && r->arm >= SPT_ADJACENT &&
                    s->values[i] != (SPT_DIRECT_STATUS | error))
                    r->flags |= SPT_BAD_DIRECT_STATUS;
                merged |= s->values[i];
            }
            if (s->returned != (r->arm == SPT_INDEPENDENT ? 0 : merged))
                r->flags |= SFE_BAD_BODY;
        }
    }
}

static void spt_retire(volatile struct spt_row *r, uint32_t original, uint32_t error)
{
    if (r->posted) {
        if (!wait_completion()) {
            r->flags |= SFE_BAD_SI;
            return;
        }
        acknowledge();
    }
    r->word = pif_ram[0];
    if (r->word != (r->posted ? r->s.payload : original))
        r->flags |= SFE_BAD_PACKET;
    if (r->posted) {
        *(volatile uint32_t *)pif_ram = original;
        fence();
        if (!ssf_retire(error)) {
            r->flags |= SFE_BAD_SI;
            return;
        }
    }
    r->restored = si[SI_STATUS];
    r->restored_mi = *mi_irq;
    if ((r->restored & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != error || (r->restored_mi & MI_SI))
        r->flags |= SFE_BAD_SI;
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif_ram[i] != uncached_scratch()->saved[i]) {
            r->flags |= SFE_BAD_PACKET;
            return;
        }
    changed_packet = false;
}

static void spt_visit(volatile struct spt_packet *p, unsigned visit, unsigned phase,
                      unsigned place, bool posted, unsigned arm)
{
    static const uint32_t *const trains[] = {spt_idle, spt_independent, spt_adjacent, spt_separated};
    const bool loop = arm >= SPT_ARM_QUIET;
    const unsigned words = loop ? SPT_POLL_WORDS : SPT_TRAIN_WORDS + 2;
    const uint32_t *const image = loop ? spt_poll_body : trains[arm];
    const uintptr_t pc = place == SFE_CACHED ? sfe_pc[SFE_CACHED] : SPT_IMEM;
    volatile struct spt_row *const r = &p->row[p->count++];
    *r = (struct spt_row){.visit = visit, .phase = phase, .place = place, .posted = posted, .arm = arm,
                         .s = {.pc = pc, .origin = p->origin, .payload = p->original ^ 0x572c903au}};
    ssf_patch((spt_store - spt_image) * 4, posted ? *spt_store : 0);
    if (place == SFE_CACHED) {
        accu_install_code((void *)pc, image, words * 4);
    } else {
        volatile uint32_t *const imem = (void *)pc;
        for (unsigned i = 0; i < words; ++i)
            imem[i] = image[i];
        fence();
    }
    changed_packet = posted;
    const unsigned control = phase | (loop ? SPT_LOOP : 0) |
                             (arm > SPT_ARM_QUIET ? SPT_RECENT : 0) |
                             (arm == SPT_ARM_RECENT_EARLY ? SPT_EARLY : 0);
    ((spt_worker *)ACCU_SCRATCH(ssf_code))(&r->s, control);
    const uint32_t error = p->status & SI_ERROR;
    spt_inspect(r, error, p->guard);
    spt_retire(r, p->original, error);
    const volatile uint32_t *const backing = UncachedAddr((void *)pc);
    for (unsigned i = 0; i < words; ++i)
        if (backing[i] != image[i])
            r->flags |= SFE_BAD_BODY;
}

/* Keep post-capture grading constants in the SI overlay. */
#define SPT_GRADE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.300.spt_grade")))

static bool spt_grade_trains(struct accu_result *result, const volatile struct spt_row *first,
                             int step, bool cached, unsigned phase)
{
    /* Compare idle and posted at the same realized CPU phase with
       intersecting RI ages. IMEM fetches hide the immediate consumer
       cost, while the same issue slots expose it in cached code.
       VR4300 UM §§4.6.5 and 12.5.4. */
    static const uint16_t imem_sham[] SPT_GRADE_DATA = {422, 421, 423};
    static const uint8_t cached_service[] SPT_GRADE_DATA = {84, 85, 84};
    static const uint8_t cached_interlock[] SPT_GRADE_DATA = {6, 5, 5};
    uint32_t latest = 0, earliest = UINT32_MAX;
    for (int i = 0; i < 2 * SPT_TRAINS; ++i) {
        const volatile struct spt_sample *const s = &first[i * step].s;
        const uint32_t lo = s->stamps[2] - s->edge[1], hi = s->stamps[2] - s->edge[0];
        latest = lo > latest ? lo : latest;
        earliest = hi < earliest ? hi : earliest;
    }
    if (latest > earliest) {
        accu_exact(result, SFE_BAD_RI, 0);
        return false;
    }

    const unsigned residue = phase % 3;
    const int sham = cached ? 17 : imem_sham[residue];
    const int service = cached ? cached_service[residue] : 84;
    const int extra = cached ? cached_interlock[residue] : 0;
    const volatile struct spt_row *const posted = first + SPT_TRAINS * step;
    accu_timing_check(result, first->clocks, sham, sham);
    accu_timing_check(result, posted->clocks, sham, sham);
    for (int arm = SPT_INDEPENDENT; arm < SPT_TRAINS; ++arm) {
        const int increment = service + (arm == SPT_ADJACENT ? extra : 0);
        const int idle_clocks = first[arm * step].clocks;
        const int posted_clocks = posted[arm * step].clocks;
        accu_timing_check(result, idle_clocks, sham + increment, sham + increment);
        accu_timing_check(result, posted_clocks, sham + increment, sham + increment);
        accu_timing_check(result, idle_clocks - (int)first->clocks, increment, increment);
        accu_timing_check(result, posted_clocks - (int)posted->clocks, increment, increment);
        accu_timing_check(result, posted_clocks - idle_clocks, 0, 0);
    }
    return true;
}

static void spt_grade(struct accu_result *result, const volatile struct spt_packet *p)
{
    static const uint16_t quiet_clocks[] SPT_GRADE_DATA = {1613, 1612, 1614};
    static const unsigned polls[] = {11, 14, 13};
    static const unsigned idle_min[] = {1010, 1199, 1199};
    static const unsigned idle_max[] = {1022, 1212, 1212};
    for (unsigned i = 0; i < p->count; i += SPT_CELLS) {
        const volatile struct spt_row *const group = &p->row[i];
        const int step = group->visit ? -1 : 1;
        const volatile struct spt_row *const first = group + (group->visit ? SPT_CELLS - 1 : 0);
        if (!spt_grade_trains(result, first, step, false, first->phase) ||
            !spt_grade_trains(result, first + 2 * SPT_TRAINS * step, step, true, first->phase))
            return;
        const volatile struct spt_row *const quiet = first + SPT_TRAIN_CELLS * step;
        /* Each additional four-instruction poll costs 141 CPU clocks.
           The recent-read cuts differ by 72 Count, so their final
           polls observe nearly the same retirement aperture with
           separately exercised counts of 14 and 13. */
        for (unsigned arm = 0; arm < 3; ++arm) {
            const volatile struct spt_row *const r = quiet + (int)arm * step;
            const unsigned clocks = quiet_clocks[r->phase % 3] + (polls[arm] - polls[0]) * 141;
            const uint32_t idle = r->s.poll_stamps[(r->s.returned - 1) % 3] - r->s.offer[0];
            accu_timing_check(result, r->clocks, clocks, clocks);
            accu_timing_check(result, r->s.returned, polls[arm], polls[arm]);
            accu_timing_check(result, idle, idle_min[arm], idle_max[arm]);
            accu_timing_check(result, r->s.mi[1] & MI_SI, MI_SI, MI_SI);
        }
    }
}

#undef SPT_GRADE_DATA

static void spt_run(struct accu_result *result, volatile struct spt_packet *p,
                    uint32_t origin, uint32_t original, uint32_t status)
{
    data_cache_hit_writeback_invalidate(CachedAddr((const void *)p), sizeof *p);
    *p = (struct spt_packet){
        .magic = SPT_MAGIC, .version = 2, .expected = SPT_ROWS, .stride = sizeof p->row[0],
        .origin = origin, .original = original, .guard = uncached_scratch()->saved[1], .status = status,
        .vi = {refresh_read(0xa4400000), refresh_read(0xa4400024)}, .worker = SSF_CODE, .imem = SPT_IMEM,
    };
    const uint32_t sp = refresh_read(0xa4040010), pc = refresh_read(0xa4080000), irq = *mi_irq & 1u;
    if (!(sp & 1) || accu_refresh_devices_busy() || (spt_end - spt_image) * 4 > SFE_BODY_OFFSET ||
        spt_poll_end - spt_poll_body != SPT_POLL_WORDS) {
        p->flags = SFE_BAD_SETUP;
        goto finish;
    }
    volatile struct sfe_sp_save *const save = sfe_saved_sp();
    volatile const uint32_t *const imem = (void *)SPT_IMEM;
    for (unsigned i = 0; i < SPT_POLL_WORDS; ++i)
        save->words[1][i] = imem[i];
    save->count[0] = 0;
    save->count[1] = SPT_POLL_WORDS;
    save->active = true;
    accu_install_code(ACCU_SCRATCH(ssf_code), spt_image, (spt_end - spt_image) * 4);
    for (unsigned visit = 0; visit < SPT_VISITS && !changed_packet; ++visit)
        for (unsigned i = 0; i < SFE_PHASES * SPT_CELLS && !changed_packet; ++i) {
            const unsigned total = SFE_PHASES * SPT_CELLS;
            const unsigned k = visit ? total - 1 - i : i;
            const unsigned phase = k / SPT_CELLS, cell = k % SPT_CELLS;
            if (cell < SPT_TRAIN_CELLS) {
                const unsigned place = cell < 2 * SPT_TRAINS ? SFE_IMEM : SFE_CACHED;
                spt_visit(p, visit, phase, place, cell / SPT_TRAINS % 2, cell % SPT_TRAINS);
            } else {
                spt_visit(p, visit, phase, SFE_IMEM, true, SPT_ARM_QUIET + cell - SPT_TRAIN_CELLS);
            }
            if (refresh_read(0xa4040010) != sp || refresh_read(0xa4080000) != pc ||
                (*mi_irq & 1u) != irq || accu_refresh_devices_busy())
                p->row[p->count - 1].flags |= SFE_BAD_SP;
            p->flags |= p->row[p->count - 1].flags;
        }
    sfe_restore_sp();
finish:
    if (p->count != p->expected)
        p->flags |= SFE_BAD_SETUP;
    if (p->flags)
        accu_exact(result, p->flags, 0);
    else
        spt_grade(result, p);
}
