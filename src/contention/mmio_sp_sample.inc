/* PSS1 compares a programmed SP_STATUS marker aperture with a single
 * CPU load's reply. A separate running-VI arm supplies a line clock. */
enum { PSM_ID = 2688, PSM_MAGIC = 0x50535331 }; /* PSS1 */
enum { PSM_NO_MARK, PSM_SET, PSM_INERT };
enum {
    PSM_FIRST_MARK = 136, PSM_LAST_MARK = 157, PSM_FIRST_SHIFT = -4, PSM_SHIFTS = 8,
    PSM_VI_MIN = 2760, PSM_VI_MAX = 2886, PSM_VI_STEP = 2,
    PSM_VI_CONTROL = 0x13016, PSM_VI_EMPTY = 0x03ff0000,
    PSM_BAD_MARK = 128, PSM_BAD_VI = 256, PSM_BAD_PHASE = 512,
    PSM_INERT_SLOTS = 3, PSM_DRY_LAST_SET = 150,
};
static const uint8_t psm_taps[] = {16, 17, 18, 19, 22};
static const int8_t psm_vi_shifts[] = {-4, -1, 3};
static const int8_t psm_default_shifts[] = {-4, -1, 0, 3};
static const int8_t psm_live_edge_shift[] = {0, 1, 2, 3, 2, 2, 2, -1};
_Static_assert(PSP_COUNT(psm_live_edge_shift) == PSM_SHIFTS, "One SIG0 cutoff per launch shift");

struct psm_row {
    struct psc_row psc;
    uint32_t beam_ref, marker, slot, start_status, beam_after, start_cursor;
};
struct psm_packet {
    uint32_t magic, version, stride, count, flags, profile, missing, elapsed;
    uint32_t pc, entry, offer_slot, source, marker_first, marker_last, vi_min, vi_max, vi_step;
    uint32_t epoch, phase_origin, pi_clocks[3];
    struct psm_row rows[];
};

#define PSM_PACKET (*(struct psm_packet *)ACCU_SCRATCH(probe_packet))

enum {
    PSM_MARK_PAIRS = PSP_COUNT(psp_phases) * PSM_SHIFTS *
                    (PSM_LAST_MARK - PSM_FIRST_MARK + 1 + PSM_INERT_SLOTS + 1),
    PSM_TAP_PAIRS = PSM_SHIFTS * PSP_COUNT(psm_taps) * 3,
    PSM_VI_PAIRS = PSP_COUNT(psm_vi_shifts) * ((PSM_VI_MAX - PSM_VI_MIN) / PSM_VI_STEP + 1),
    PSM_MAX_ROWS = 2 * (PSM_MARK_PAIRS + PSM_TAP_PAIRS + PSM_VI_PAIRS),
};
_Static_assert(offsetof(struct psm_row, beam_ref) == PSV_REF_LINE && sizeof(struct psm_row) == 176 &&
               sizeof(struct psm_packet) == 88 &&
               sizeof(struct psm_packet) + PSM_MAX_ROWS * sizeof(struct psm_row) <= ACCU_probe_packet_BYTES,
               "PSS1 CPU sampler and diagnostic packet");

extern const uint32_t accu_psr_preload[];
extern const uint32_t accu_psv_image[], accu_psv_image_end[], accu_psv_access[];
extern const uint32_t accu_psc_release_phase[], accu_psv_release_phase[];
static void psm_stage(const struct psm_row *r, uint32_t source)
{
    psc_stage(&r->psc, source);
    const unsigned offer = (int)(accu_psr_offer - accu_psr_worker) + r->psc.shift;
    const unsigned preload = accu_psr_preload - accu_psr_worker;
    volatile uint32_t *const worker = imem + RSP_ENTRY / 4;

    /* Both operands are ready before the runway. RD_LEN and STATUS
       replace independent NOPs, preserving the launch and export PCs.
       RSP Programmer's Guide, chapter 4, SP_STATUS and DMA_LENGTH. */
    worker[offer - 2] = 0;
    worker[preload] = 0x34080007u; /* ori r8,zero,7 */
    worker[preload + 1] = 0x34090000u | (r->marker == PSM_SET ? SP_WSTATUS_SET_SIG0 : 0);
    if (r->marker)
        worker[r->slot] = 0x40892000u; /* mtc0 r9,SP_STATUS */
    sp[4] = SP_WSTATUS_CLEAR_SIG0;
    dma_barrier();
}

static unsigned psm_measure(struct psm_row *r, const struct psm_packet *p,
                            unsigned phase, uint32_t target)
{
    typedef unsigned sampler(struct psm_row *, void *);
    struct psc_row *const q = &r->psc;
    uint32_t *const code = (void *)ACCU_SCRATCH(dcr_code);
    const bool video = q->probe == PSC_VI;
    q->cpu.target = target;
    q->cpu.si_target = (uintptr_t)(code + (accu_psc_pad_end - accu_psc_image - PSC_CPU_PAD));
    q->source_ptr = (uintptr_t)BUFFER;
    q->gate = PSR_GATE;

    psm_stage(r, p->source);
    r->start_status = sp[4];
    /* A parked descriptor retains the previous published DMA cursor. */
    r->start_cursor = sp[1];

    /* A Count lap adds two CPU clocks to the phase label. Leave room for
       both bounded edge waits, followed by the sampler and its IRQ witness. */
    uint32_t now;
    do {
        now = TICKS_READ();
    } while (now >= UINT32_MAX - (PSP_EDGE_LIMIT + 200000u + PSP_DONE_AGE));
    const bool lap = now < p->epoch;
    const unsigned selected = (phase + 6u - 2u * lap) % 6u;
    const uint32_t instruction = 0x34070000u | selected; /* ORI a3, zero, phase. */
    const ptrdiff_t slot = video ? accu_psv_release_phase - accu_psv_image :
                                  accu_psc_release_phase - accu_psc_image;
    accu_install_code(code + slot, &instruction, sizeof instruction);
    if (((sampler *)code)(r, code))
        return PSC_BAD_SETUP;
    if (video)
        r->beam_after = vi[4];
    unsigned flags = psc_inspect_at_phase(q, p->source, (3 + selected) % 6);
    if ((q->cpu.access.lo < p->epoch) != lap)
        flags |= PSC_BAD_MATCH;
    if (!q->active && q->cursor != r->start_cursor)
        flags |= PSC_BAD_PAYLOAD;
    if ((q->cpu.cause_before | q->cpu.cause_after) & PSP_IP2)
        flags |= PSC_BAD_REGISTER;
    return flags;
}

static unsigned psm_phase_reference(struct psm_packet *p)
{
    /* At the fixed sampler PC, quiet PI_STATUS returns take 26, 27, 26
       CPU clocks around the three even release phases. The long reply
       uniquely labels the phase independently of the SP transfer. */
    static const uint8_t pi_clocks[] = {26, 27, 26};
    unsigned possible = 7;
    for (unsigned i = 0; i < PSP_COUNT(pi_clocks); ++i) {
        struct psm_row r = {.psc = {.probe = PSC_DPC, .cpu.phase = psp_phases[1]}};
        const unsigned flags = psm_measure(&r, p, 2 * i, 0xa4600010u);
        p->pi_clocks[i] = r.psc.clocks;
        if (flags || (r.psc.cpu.value & 3u))
            return 3;
        unsigned supported = 0;
        for (unsigned origin = 0; origin < PSP_COUNT(pi_clocks); ++origin)
            supported |= (unsigned)(r.psc.clocks == pi_clocks[(i + origin) % 3]) << origin;
        possible &= supported;
    }
    if (!possible || (possible & (possible - 1)))
        return 3;
    return __builtin_ctz(possible);
}

static bool psm_row(struct psm_packet *p, const struct psm_row *plan)
{
    struct psm_row *const r = &p->rows[p->count++];
    *r = *plan;
    struct psc_row *const q = &r->psc;
    const uint32_t target = q->probe == PSC_STATUS ? 0xa4040010u : q->probe == PSC_VI ? 0xa4400010u : 0;
    const unsigned phase = (6u - 2u * p->phase_origin) % 6u;
    q->flags = psm_measure(r, p, phase, target);
    if (q->flags & PSC_BAD_SETUP) {
        p->flags |= q->flags;
        return false;
    }

    const uint32_t stable = SP_STATUS_INTERRUPT_ON_BREAK | SP_STATUS_SSTEP | (0xfeu << 7);
    if ((r->start_status & SP_STATUS_SIG0) ||
        !!(q->status & SP_STATUS_SIG0) != (r->marker == PSM_SET))
        q->flags |= PSM_BAD_MARK;
    if (q->probe == PSC_STATUS) {
        const uint32_t invalid = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_FULL |
                                 (!q->active ? SP_STATUS_DMA_BUSY : 0);
        if ((q->cpu.value & invalid) || ((q->cpu.value ^ r->start_status) & stable) ||
            !!(q->cpu.value & SP_STATUS_DMA_BUSY) != q->active)
            q->flags |= PSC_BAD_REGISTER;
        if ((q->cpu.value & SP_STATUS_SIG0) && r->marker != PSM_SET)
            q->flags |= PSM_BAD_MARK;
        if (r->marker == PSM_SET) {
            /* Measured last-visible markers. This grades the programmed
               aperture, which includes propagation of the marker itself. */
            const unsigned last = PSM_DRY_LAST_SET + (q->active ? psm_live_edge_shift[q->shift - PSM_FIRST_SHIFT] : 0);
            if (!!(q->cpu.value & SP_STATUS_SIG0) != (r->slot <= last))
                q->flags |= PSM_BAD_MARK;
        }
    }
    if (q->tap && ((!q->active && q->observed != NEW_TAG) ||
                   (q->active && q->slot == 22 && q->observed != source_word(0)) ||
                   (q->active && !r->marker && q->slot == 16 && q->observed != NEW_TAG)))
        q->flags |= PSC_BAD_TAP;
    if (q->probe == PSC_VI) {
        const struct aperture edge = q->cpu.si_offer;
        const unsigned age = q->cpu.release.lo - edge.hi;
        const uint32_t next = r->beam_ref + 2;
        if (edge.hi - edge.lo > 96 || age < q->cpu.phase || age > q->cpu.phase + 96 ||
            r->beam_ref < 32 || r->beam_ref >= 488 ||
            (q->cpu.value != r->beam_ref && q->cpu.value != next) || r->beam_after != next)
            q->flags |= PSM_BAD_VI;
        if ((q->cpu.phase == PSM_VI_MIN && q->cpu.value != r->beam_ref) ||
            (q->cpu.phase == PSM_VI_MAX && q->cpu.value != next))
            q->flags |= PSM_BAD_VI;
    }
    p->flags |= q->flags;
    return !(q->flags & PSC_BAD_SETUP);
}

static bool psm_pair(struct psm_packet *p, int shift, unsigned marker, unsigned slot,
                     unsigned phase, unsigned probe, unsigned tap)
{
    const unsigned offer = (int)p->offer_slot + shift;
    if (marker && (slot == offer || (tap && slot == offer + tap))) {
        ++p->missing;
        return true;
    }
    const bool reverse = p->profile == 2;
    for (unsigned i = 0; i < 2; ++i) {
        const struct psm_row r = {
            .psc = {.cpu.phase = phase, .probe = probe, .shift = shift,
                    .active = i ^ reverse, .tap = tap ? PSC_HEAD : PSC_NO_TAP, .slot = tap},
            .marker = marker, .slot = slot,
        };
        if (!psm_row(p, &r))
            return false;
    }
    if (probe != PSC_VI && !psc_matched(&p->rows[p->count - 2].psc, &p->rows[p->count - 1].psc))
        p->flags |= PSC_BAD_MATCH;
    return true;
}

static unsigned psm_order(const struct psm_packet *p, unsigned i, unsigned count)
{
    return p->profile == 2 ? count - 1 - i : i;
}

static bool psm_status_visits(struct psm_packet *p)
{
    if (!p->profile) {
        for (unsigned i = 0; i < PSP_COUNT(psm_default_shifts); ++i) {
            const int shift = psm_default_shifts[i];
            if (!psm_pair(p, shift, PSM_NO_MARK, 0, psp_phases[1], PSC_STATUS, 0) ||
                !psm_pair(p, shift, PSM_SET, PSM_DRY_LAST_SET, psp_phases[1], PSC_STATUS, 0) ||
                !psm_pair(p, shift, PSM_SET, PSM_DRY_LAST_SET + 1, psp_phases[1], PSC_STATUS, 0) ||
                !psm_pair(p, shift, PSM_INERT, 153, psp_phases[1], PSC_STATUS, 0))
                return false;
        }
        /* Include the two decisive head controls. Put the live mark at
           offer - 2, the slot where the full CPU sweep sees interference. */
        return psm_pair(p, 0, PSM_NO_MARK, 0, psp_phases[1], PSC_DRY_A, 16) &&
               psm_pair(p, 0, PSM_SET, p->offer_slot - 2, psp_phases[1], PSC_DRY_A, 22);
    }

    for (unsigned i = 0; i < PSP_COUNT(psp_phases); ++i) {
        const unsigned phase = psp_phases[psm_order(p, i, PSP_COUNT(psp_phases))];
        for (unsigned j = 0; j < PSM_SHIFTS; ++j) {
            const int shift = (int)psm_order(p, j, PSM_SHIFTS) + PSM_FIRST_SHIFT;
            if (!psm_pair(p, shift, PSM_NO_MARK, 0, phase, PSC_STATUS, 0))
                return false;
            const unsigned slots = PSM_LAST_MARK - PSM_FIRST_MARK + 1;
            for (unsigned k = 0; k < slots; ++k)
                if (!psm_pair(p, shift, PSM_SET, PSM_FIRST_MARK + psm_order(p, k, slots), phase, PSC_STATUS, 0))
                    return false;
            const unsigned inert[] = {p->offer_slot + shift - 2, 150, 153};
            for (unsigned k = 0; k < PSM_INERT_SLOTS; ++k)
                if (!psm_pair(p, shift, PSM_INERT, inert[psm_order(p, k, PSM_INERT_SLOTS)], phase, PSC_STATUS, 0))
                    return false;
        }
    }
    for (unsigned i = 0; i < PSM_SHIFTS; ++i)
        for (unsigned j = 0; j < PSP_COUNT(psm_taps); ++j)
            for (unsigned k = 0; k < 3; ++k) {
                const int shift = (int)psm_order(p, i, PSM_SHIFTS) + PSM_FIRST_SHIFT;
                const unsigned tap = psm_taps[psm_order(p, j, PSP_COUNT(psm_taps))], marker = psm_order(p, k, 3);
                if (!psm_pair(p, shift, marker, marker ? p->offer_slot + shift - 2 : 0, psp_phases[1], PSC_DRY_A, tap))
                    return false;
            }
    return true;
}

static bool psm_vi_visits(struct psm_packet *p)
{
    accu_probe_park_ntsc_video();
    vi[2] = 320;
    vi[3] = 1023; /* Keep the line comparison outside the progressive field. */
    vi[4] = 0;
    if (!accu_vi_start_scanout(PSM_VI_CONTROL, 0, PSM_VI_EMPTY) ||
        4 * (accu_psv_image_end - accu_psv_image) > ACCU_dcr_code_BYTES ||
        accu_psv_access - accu_psv_image != accu_psc_access - accu_psc_image)
        return false;
    accu_install_code(ACCU_SCRATCH(dcr_code), accu_psv_image, 4 * (accu_psv_image_end - accu_psv_image));
    if (!p->profile)
        return psm_pair(p, -1, PSM_NO_MARK, 0, PSM_VI_MIN, PSC_VI, 0) &&
               psm_pair(p, -1, PSM_NO_MARK, 0, PSM_VI_MAX, PSC_VI, 0);
    const unsigned ages = (PSM_VI_MAX - PSM_VI_MIN) / PSM_VI_STEP + 1;
    for (unsigned i = 0; i < PSP_COUNT(psm_vi_shifts); ++i)
        for (unsigned j = 0; j < ages; ++j) {
            const int shift = psm_vi_shifts[psm_order(p, i, PSP_COUNT(psm_vi_shifts))];
            const unsigned age = PSM_VI_MIN + PSM_VI_STEP * psm_order(p, j, ages);
            if (!psm_pair(p, shift, PSM_NO_MARK, 0, age, PSC_VI, 0))
                return false;
        }
    return true;
}

static void psm_score(const struct psm_packet *p)
{
    for (unsigned i = 0; i < p->count; i += 2) {
        const struct psm_row *const first = &p->rows[i], *const second = first + 1;
        const struct psm_row *const live = first->psc.active ? first : second;
        const struct psm_row *const dry = first->psc.active ? second : first;
        if (live->psc.probe != PSC_STATUS || live->psc.tap)
            continue;
        if (live->marker == PSM_NO_MARK) {
            const int delay = psc_reply_delay(live->psc.shift);
            accu_timing_in_range((int)live->psc.clocks - (int)dry->psc.clocks, delay, delay);
        }
    }
}

static void psm_capture(struct accu_result *result)
{
    (void)result;
    struct psm_packet *const p = &PSM_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(PSM_ID, p, sizeof *p + p->count * sizeof(struct psm_row));
}

static void psm_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (!accu_overlap_ai_claim(result))
        return;
    io_owned = false;
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!idle(pi + 4, 3) || !idle(si + 6, 3) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }

    struct psm_packet *const p = &PSM_PACKET;
    *p = (struct psm_packet){
        .magic = PSM_MAGIC, .version = 3, .stride = sizeof(struct psm_row), .profile = accu_test_argument(),
        .elapsed = TICKS_READ(), .entry = RSP_ENTRY, .source = PhysicalAddr(BUFFER),
        .pc = (uintptr_t)ACCU_SCRATCH(dcr_code) + 4 * (accu_psc_access - accu_psc_image),
        .offer_slot = accu_psr_offer - accu_psr_worker, .marker_first = PSM_FIRST_MARK, .marker_last = PSM_LAST_MARK,
        .vi_min = PSM_VI_MIN, .vi_max = PSM_VI_MAX, .vi_step = PSM_VI_STEP,
    };
    p->epoch = p->elapsed;
    p->phase_origin = 3;
    accu_after_cleanup(psm_capture);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    *(volatile uint32_t *)0xa430000cu = 0x556;
    if (!accu_probe_quiet_ntsc_video() || 4 * (accu_psc_image_end - accu_psc_image) > ACCU_dcr_code_BYTES)
        goto incomplete;
    uint32_t *const code = (void *)ACCU_SCRATCH(dcr_code);
    const size_t bytes = 4 * (accu_psc_image_end - accu_psc_image);
    accu_install_code(code, accu_psc_image, bytes);
    p->phase_origin = psm_phase_reference(p);
    if (p->phase_origin >= 3) {
        p->flags |= PSM_BAD_PHASE;
        goto incomplete;
    }
    if (p->profile == 2) {
        if (!psm_vi_visits(p) || !accu_probe_quiet_ntsc_video())
            goto incomplete;
        accu_install_code(code, accu_psc_image, bytes);
    }
    if (!psm_status_visits(p) || (p->profile != 2 && !psm_vi_visits(p)))
        goto incomplete;

    const unsigned planned = p->profile ? PSM_MAX_ROWS : 8 * PSP_COUNT(psm_default_shifts) + 8;
    if (p->count + 2 * p->missing != planned)
        goto incomplete;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        psm_score(p);
    return;
incomplete:
    p->flags |= PSC_BAD_SETUP;
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range psm_ranges[] = {{1, 2, 1, "Full marker and VI sweeps, forward or reverse"}};
static const struct accu_parameters psm_parameters = {.ranges = psm_ranges, .range_count = 1};
const struct accu_test_meta accu_psm_meta = {.parameters = &psm_parameters};

#undef PSM_PACKET
