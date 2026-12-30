#include "ifetch_sp_incoming_layout.h"

/* Cross the CPU's executing SP memory against the data bank. Only
   the prepared pointer changes for data placement. SW and LW each
   replace one independent ALU in the same straight instruction image. */
enum {
    SIP_IMEM_FORWARD = 0x12c, SIP_IMEM_REVERSE, SIP_DMEM_FORWARD, SIP_DMEM_REVERSE,
    SIP_PAUSE_IMEM_FORWARD, SIP_PAUSE_IMEM_REVERSE, SIP_PAUSE_DMEM_FORWARD, SIP_PAUSE_DMEM_REVERSE,
    SIP_ARMS = 4, SIP_ROTATIONS = 2, SIP_BANKS = 2,
    SIP_QUIET_DISTANCE = 5700,
};
static const int8_t sip_edges[] = {-3, -2, -1, 0, 1, 2, 7, 8, 9, 12, 13, 14, 15, 16};
static const int8_t sip_paused_edges[] = {-2, -1, 0, 1, 13, 14, 15};
enum {
    SIP_GROUP = SIP_BANKS * SIP_ROTATIONS * SIP_ARMS,
    SIP_VISITS = SIP_GROUP * (2 * sizeof sip_edges + SCR_PHASES),
    SIP_PAUSED_TREATMENTS = SIP_BANKS * SIP_ROTATIONS * (2 + 2 * 2),
    SIP_PAUSED_VISITS = SIP_PAUSED_TREATMENTS * (sizeof sip_paused_edges + SCR_PHASES),
};
struct sip_row {
    struct spp_row sample;
    uint8_t arm, rotation, data_bank, gap;
};
struct sip_packet {
    struct spa_header header;
    struct spa_clock clock;
    uint32_t pc, expected;
    struct sip_row rows[SIP_VISITS];
};

#define SIP_PACKET (*(struct sip_packet *)ACCU_SCRATCH(probe_packet))
#define SIP_FIT (*(struct local_fit *)(&SIP_PACKET + 1))
#define SIP_WORK (*(struct spa_visit *)(&SIP_FIT + 1))

extern const uint32_t sip_body[], sip_body_end[], sip_operations[], scr_absolute_operand[];

_Static_assert(sizeof SIP_PACKET <= 0x40000 && sizeof SIP_PACKET + sizeof SIP_FIT + sizeof SIP_WORK <= ACCU_probe_packet_BYTES &&
               SIP_VISITS >= SIP_PAUSED_VISITS && sizeof(struct sip_row) == 376 &&
               SIP_IMEM_FORWARD == SML_ROT_ENDS_REVERSE + 1 &&
               SIP_DEST + 8 < SIP_SOURCE - 4 && SIP_SOURCE + 8 < (SCR_DMEM & 0xfff) &&
               (SCR_DMEM & 0xfff) + SIP_WORDS * 4 <= 0x1000 && SIP_STORE + 3 < SIP_AFTER,
               "SIP1 guarded data pairs and identical executable apertures");

static void sip_coordinates(struct sip_row *row, struct spa_visit *r, unsigned cell, bool paused)
{
    const unsigned count = paused ? SIP_PAUSED_TREATMENTS : SIP_GROUP;
    unsigned treatment = cell % count;
    cell /= count;
    row->gap = 1;
    if (paused) {
        row->data_bank = treatment / (SIP_ROTATIONS * 6);
        treatment %= SIP_ROTATIONS * 6;
        row->rotation = treatment / 6;
        treatment %= 6;
        row->arm = treatment < 2 ? treatment : 2 + (treatment - 2) / 2;
        row->gap += treatment >= 2 && (treatment & 1);
    } else {
        row->data_bank = treatment / (SIP_ROTATIONS * SIP_ARMS);
        row->rotation = treatment / SIP_ARMS % SIP_ROTATIONS;
        row->arm = treatment % SIP_ARMS;
    }
    const unsigned active = paused ? sizeof sip_paused_edges : 2 * sizeof sip_edges;
    r->automatic = !paused;
    if (cell >= active) {
        r->slot = UINT32_MAX;
        r->phase = cell - active;
        return;
    }
    const int relative = paused ? sip_paused_edges[cell] : sip_edges[cell / 2];
    r->slot = 20 * (SIP_STORE + row->rotation - SML_PREFIX) + relative;
    /* Reuse the source comparisons' phase at -1 and +14. The enabled
       sweeps visit both Count halves of each chosen RCP residue. */
    const unsigned residue = relative < 0 ? 1 : 2;
    r->phase = residue + (paused ? 3 * (relative < 0) : 3 * (cell & 1));
}

static uintptr_t sip_data(const struct sip_row *row)
{
    return 0xa4000000u + 0x1000 * row->data_bank;
}

static void sip_stage(const struct sip_packet *p, const struct sip_row *row, uint32_t *image)
{
    memcpy(image, sip_body, SIP_WORDS * 4);
    const unsigned store = SIP_STORE + row->rotation;
    if (row->arm & SMT_STORES)
        image[store] = sip_operations[0];
    if (row->arm & SMT_LOADS)
        image[store + row->gap] = sip_operations[1];
    for (unsigned i = 0; i < SIP_WORDS; ++i)
        ((volatile uint32_t *)(uintptr_t)p->pc)[i] = image[i];
    const uintptr_t base = sip_data(row);
    for (unsigned i = 0; i < 3; ++i) {
        ((volatile uint32_t *)(base + SIP_DEST - 4))[i] = scs_word(i);
        ((volatile uint32_t *)(base + SIP_SOURCE - 4))[i] = scs_word(4 + i);
    }
    SCR_LIVE.sample.early = base;
    __asm__ volatile("sync" ::: "memory");
}

static void sip_verify(const struct sip_packet *p, struct sip_row *row, struct spa_visit *r, const uint32_t *image)
{
    const uintptr_t base = sip_data(row);
    for (unsigned i = 0; i < SIP_WORDS; ++i)
        if (((volatile const uint32_t *)(uintptr_t)p->pc)[i] != image[i])
            r->flags |= SCR_BAD_CODE;
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t written = ((volatile const uint32_t *)(base + SIP_DEST - 4))[i];
        const uint32_t source = ((volatile const uint32_t *)(base + SIP_SOURCE - 4))[i];
        if (written != (i == 1 && (row->arm & SMT_STORES) ? SCR_PRIME_WORD : scs_word(i)) ||
            source != scs_word(4 + i))
            r->flags |= SCR_BAD_WORD;
        if (i == 1) {
            row->sample.words[0] = written;
            row->sample.words[1] = source;
        }
    }
    /* The absolute entry uses its own guard bracket. The copied caller
       exports the LW register and the prepared pointer in its spare words. */
    row->sample.words[2] = r->s.edge[0];
    row->sample.words[3] = r->s.ri[0];
    if (r->s.edge[0] != (row->arm & SMT_LOADS ? scs_word(5) : SIP_SENTINEL) ||
        r->s.edge[1] != r->target || r->s.ri[0] != base)
        r->flags |= SCR_BAD_WORD;
}

static void sip_classify(struct spa_visit *r, const struct spa_clock *g, const struct local_bound *edge, int64_t rate)
{
    if (!spa_enclose(r, g, edge, rate, 1))
        return;
    const int32_t first = 4 * (int32_t)(r->s.seed - r->s.open[2]);
    const int32_t last = 4 * (int32_t)(r->s.early - r->s.open[2]);
    const bool quiet = r->slot == UINT32_MAX;
    if (quiet ? r->edge[0] <= 2 * (int32_t)r->clocks + 8 :
                r->edge[0] <= first + 8 || r->edge[1] >= last - 8) {
        r->flags |= LOCAL_BAD_FIT;
        return;
    }
    r->classification = quiet ? SPA_QUIET_CLASS : SPA_CROSSING_CLASS;
}

static unsigned sip_quiet_cost(const struct sip_row *row)
{
    /* SPL1's single independent LW costs 27 clocks. The quiet SW
       costs in SPM1 are three to DMEM and nine to IMEM. The adjacent
       mixed DMEM pair has a further three-clock cost. */
    const unsigned store = row->arm & SMT_STORES ? (row->data_bank ? 9 : 3) : 0;
    const unsigned load = row->arm & SMT_LOADS ? 27 : 0;
    return store + load + (row->arm == (SMT_STORES | SMT_LOADS) && !row->data_bank && row->gap == 1 ? 3 : 0);
}

static bool sip_adjacent_dmem_phase(const struct sip_row *row, const struct spa_visit *r)
{
    return r->phase % 3 == 1 && row->arm == (SMT_STORES | SMT_LOADS) && !row->data_bank && row->gap == 1;
}

static unsigned sip_slot_costs(const struct sip_row *row, const struct spa_visit *r, int slot)
{
    if (!row->arm)
        return 1u << (smt_exposed((slot % 20 + 20) % 20) ? 3 : 0);
    if (row->arm == SMT_LOADS)
        return 1u << smt_tight_excess(slot + 40 - 20 * row->gap, SMT_LOADS, row->gap);
    if (slot == -1 && sip_adjacent_dmem_phase(row, r))
        return 1u << 3;
    if (r->phase % 3 == 2 && slot == 0) {
        /* The exact opening splits by data target in both executing
           images. Moving the LW off the adjacent slot restores the
           single-SW bank ordering in the paused controls. */
        const bool adjacent = row->arm == (SMT_STORES | SMT_LOADS) && row->gap == 1;
        const bool double_wait = row->data_bank == adjacent;
        return 1u << (double_wait ? 6 : 3);
    }
    if (r->automatic && r->phase % 3 == 2 && slot == 14)
        return 1u << (row->data_bank ? 3 : 0);
    /* The paired arm can encounter two three-clock waits at one
       opportunity. A straddle admits the union of the touched slots. */
    return (1u << 0) | (1u << 3) | (1u << 6);
}

static void sip_grade(const struct sip_row *row, struct spa_visit *r, const struct spa_clock *g, int64_t rate)
{
    const int bias = smt_launch_bias(r->phase);
    const int start = 89 + bias + (int)r->half;
    const int sham = 392 + 30 * SIP_TERMINAL + bias;
    const int elapsed = (int)r->clocks - sham;
    const int extra = elapsed - (int)sip_quiet_cost(row);
    const struct scr_sample *const s = &r->s;
    /* VR4300 UM §§4.6.5 and 6.3.3. The two boundary taps localize
       the data cost and delay in the same way as the short SMT1 check. */
    if (elapsed < 0 || s->late - s->open[2] != (unsigned)start / 2 ||
        s->seed - s->late != 15 * SIP_BEFORE ||
        s->early - s->open[2] != (unsigned)(start + 30 * SIP_AFTER + elapsed) / 2 ||
        r->terminal - s->early != 15 * (SIP_TERMINAL - SIP_AFTER) ||
        s->gpr - r->terminal != 150) {
        r->flags |= CBI_BAD_TIMING;
        return;
    }
    unsigned allowed = 1;
    if (r->classification == SPA_CROSSING_CLASS) {
        const int origin = 20 * (SIP_STORE + row->rotation - SML_PREFIX);
        int first = smt_edge_slot(r->edge[0] - 2 * bias) - origin;
        int last = smt_edge_slot(r->edge[1] - 2 * bias) - origin;
        if (first <= -1 && last >= -1 && sip_adjacent_dmem_phase(row, r)) {
            const int right = smt_slot_end(origin - 1, r->phase);
            /* The integer projection can include the preceding slot
               after rounding down. Test both outside half-spaces. */
            if ((first == -1 && last == -1) || smt_certify_edge(r, g, rate, right)) {
                first = last = -1;
                r->classification |= SMT_EXACT_SLOT;
            }
        }
        allowed = 0;
        for (int slot = first; slot <= last; ++slot)
            allowed |= sip_slot_costs(row, r, slot);
    }
    if (extra < 0 || extra > 6 || !(allowed & (1u << (unsigned)extra)))
        r->flags |= SPA_BAD_APERTURE;
}

static void sip_capture(struct accu_result *result)
{
    struct sip_packet *const p = &SIP_PACKET;
    if (p->clock.visits != p->expected)
        p->header.flags |= SCR_BAD_SETUP;
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct sip_packet, rows) + p->clock.visits * sizeof p->rows[0]);
}

static void sip_run(struct accu_result *result, unsigned profile)
{
    struct sip_packet *const p = &SIP_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    const unsigned route = profile - SIP_IMEM_FORWARD;
    const bool reverse = route & 1;
    const bool paused = route & 4;
    p->pc = route & 2 ? SCR_DMEM : SCR_IMEM;
    p->expected = paused ? SIP_PAUSED_VISITS : SIP_VISITS;
    p->header = (struct spa_header){.magic = 0x53495031, .version = 1, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, sip_capture))
        return;
    if ((unsigned)(sip_body_end - sip_body) != SIP_WORDS) {
        p->header.flags |= SCR_BAD_SETUP;
        return;
    }
    accu_install_code((void *)(SCR_RUNNER + 4 * (scr_absolute_operand - scr_runner)), &sip_operations[2], 4);
    struct spa_clock *const g = &p->clock;
    struct refresh_vi_horizontal saved;
    if (!spa_train_waveform(g, &SIP_FIT, &saved, REFRESH_NTSC_TOTAL)) {
        p->header.flags |= g->flags;
        return;
    }
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SIP_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < p->expected; ++i) {
        struct sip_row *const row = &p->rows[g->visits++];
        struct spa_visit *const r = &SIP_WORK;
        *r = (struct spa_visit){0};
        sip_coordinates(row, r, reverse ? p->expected - 1 - i : i, paused);
        uint32_t image[SIP_WORDS];
        sip_stage(p, row, image);
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            const bool ready = r->slot == UINT32_MAX ? spa_schedule(&plan, g, r, &edge, rate, SIP_QUIET_DISTANCE) :
                               smt_center_slot(&plan, g, &edge, rate, r->phase, r->slot);
            if (ready)
                spa_measure_at(r, g, &plan, p->pc);
            else
                r->flags |= SCR_BAD_PHASE;
        }
        if (r->s.done)
            sip_verify(p, row, r, image);
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!r->flags) {
                sip_classify(r, g, &edge, rate);
                if (!r->flags)
                    sip_grade(row, r, g, rate);
            }
        }
        spp_record(&row->sample, r);
        g->flags |= r->flags;
        if (!r->automatic && r->resume_hi)
            while (TICKS_READ() - r->resume_hi < TICKS_FROM_MS(45)) {}
        if (r->flags & ~(CBI_BAD_TIMING | SPA_BAD_APERTURE))
            break;
    }
    p->header.flags |= g->flags;
    refresh_vi_restore_horizontal(&saved);
}
