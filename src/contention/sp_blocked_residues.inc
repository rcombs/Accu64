/* Keep the SBR1 RSP image, release phase and CPU LW PC fixed. Each advance
   enters the same cached NOP runway one CPU clock later. A second length
   moves the autonomous tail while preserving the RDRAM row and run-up. */
struct srs_range { uint8_t first, last; };

static const struct srs_range srs_close_ages[] = {
    {156, 169}, {144, 157}, {165, 178}, {201, 214},
};

/* BEGIN SRS1 SCORE */
static const uint8_t srs_release_slots[] = {0, 96, 110, 140};
static const uint8_t srs_quiet_slots[3][3] = {{70, 71, 72}, {71, 72, 72}, {71, 71, 72}};

static unsigned srs_return(const struct visit *v, unsigned age)
{
    static const uint8_t quiet[] = {33, 34, 33};
    static const uint8_t first_wait[] = {96, 95, 95};
    static const uint8_t short_close[] = {179, 178, 178};
    static const uint8_t length_delay[] = {0, 0, 21, 66};
    static const uint8_t onset[3][3] = {{0, 1, 3}, {1, 3, 3}, {2, 2, 3}};
    const unsigned phase = v->phase % 3;
    const unsigned floor = quiet[(phase + age) % 3];
    if (!v->length || age < first_wait[phase])
        return floor;
    /* short_close uses the LW issue plus the measured window. The raw
       dependent close is three clocks earlier, at the first closing tap. */
    const unsigned extra = age >= 98 && age <= 100 ? onset[phase][age - 98] : 0;
    const int held = (int)(short_close[phase] + length_delay[v->length] + extra) - (int)age;
    return held > (int)floor ? (unsigned)held : floor;
}

static unsigned srs_progress(const struct row *sham, const struct row *load, unsigned age)
{
    const struct visit *const v = &load->visit;
    const unsigned slot = v->slot, phase = v->phase % 3;
    const unsigned edge = srs_release_slots[v->length];
    unsigned base = SBR_TAIL - SBR_CLOCK_SLOT, extra = 0;
    if (v->probe == NO_PROBE) {
        extra = v->length && age <= 88 + (phase == 0);
    } else if (!v->length) {
        const unsigned first = srs_quiet_slots[phase][age - 110];
        extra = slot == first || slot == first + 2;
    } else {
        /* The alternating lost tick is present in the DMA-and-probe
           sham. The paired CPU request adds one tick at the release slot. */
        if (slot >= 73 && slot < edge) {
            const unsigned cadence = (slot - 73) % 19;
            base += cadence <= 16 && !(cadence & 1);
        }
        extra = slot == edge;
    }
    const unsigned quiet_ticks = (sham->dp_clock - sham->dp_reference) & 0xffffff;
    const unsigned load_ticks = (load->dp_clock - load->dp_reference) & 0xffffff;
    return quiet_ticks == base && load_ticks == quiet_ticks + extra ? 0 : BAD_PROGRESS;
}

static unsigned srs_grade_pair(const struct row *sham, const struct row *load)
{
    const struct visit *const a = &sham->visit, *const b = &load->visit;
    const struct rcs_clock *const x = &sham->clock, *const y = &load->clock;
    uint32_t sham_clocks, load_clocks;
    if (a->target != SHAM || b->target != DMEM || a->phase != b->phase || a->length != b->length ||
        a->advance != b->advance || a->probe != b->probe || a->slot != b->slot ||
        x->released - x->release[2] != y->released - y->release[2] ||
        ((x->ri[1] ^ y->ri[1]) & (BANK | REFRESH)) ||
        !accu_count_phase_cycles(x->access, &sham_clocks) || !accu_count_phase_cycles(y->access, &load_clocks))
        return BAD_PHASE;
    for (unsigned i = 0; i < 3; ++i)
        if (x->access[i] - x->release[2] != y->access[i] - y->release[2])
            return BAD_PHASE;
    const unsigned age = opening(y) + 3;
    const unsigned flags = load_clocks == srs_return(b, age) && sham_clocks == 5 ? 0 : BAD_TIMING;
    return flags | srs_progress(sham, load, age);
}
/* END SRS1 SCORE */

static unsigned srs_index(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static bool srs_pair(struct packet *p, struct visit v, struct rsp_patches *previous, bool reverse)
{
    for (unsigned i = 0; i < 2; ++i) {
        v.target = i ^ reverse ? DMEM : SHAM;
        if (!take(p, v, previous))
            return false;
    }
    return true;
}

static void srs_no_probe(struct packet *p, bool reverse)
{
    struct rsp_patches previous = {0};
    for (unsigned ph = 0; ph < 6; ++ph) {
        for (unsigned le = 0; le < sizeof lengths / sizeof lengths[0]; ++le) {
            const unsigned length = srs_index(le, sizeof lengths / sizeof lengths[0], reverse);
            const struct srs_range ranges[] = {{88, 100}, {107, 116}, srs_close_ages[length]};
            for (unsigned g = 0; g < sizeof ranges / sizeof ranges[0]; ++g) {
                const struct srs_range r = ranges[srs_index(g, sizeof ranges / sizeof ranges[0], reverse)];
                for (unsigned i = 0; i <= r.last - r.first; ++i) {
                    const unsigned age = r.first + srs_index(i, r.last - r.first + 1, reverse);
                    const struct visit v = {
                        .length = length, .phase = srs_index(ph, 6, reverse), .advance = LOAD_AGE - age,
                    };
                    if (!srs_pair(p, v, &previous, reverse))
                        return;
                }
            }
        }
    }
}

static bool srs_probe_slots(struct packet *p, unsigned length, struct srs_range ages, struct srs_range slots,
                            struct rsp_patches *previous, bool reverse)
{
    for (unsigned ph = 0; ph < 3; ++ph) {
        for (unsigned a = 0; a <= ages.last - ages.first; ++a) {
            const unsigned age = ages.first + srs_index(a, ages.last - ages.first + 1, reverse);
            for (unsigned s = 0; s <= slots.last - slots.first; ++s) {
                const unsigned slot = slots.first + srs_index(s, slots.last - slots.first + 1, reverse);
                const struct visit v = {
                    .length = length, .probe = PUBLISH, .slot = slot, .phase = srs_index(ph, 3, reverse),
                    .advance = LOAD_AGE - age,
                };
                if (!srs_pair(p, v, previous, reverse))
                    return false;
            }
        }
    }
    return true;
}

static void srs_with_probe(struct packet *p, bool reverse)
{
    struct rsp_patches previous = {0};
    const struct srs_range ages = {110, 112};
    if (p->profile <= 4) {
        srs_probe_slots(p, 2, (struct srs_range){109, 113}, (struct srs_range){68, 120}, &previous, reverse);
    } else if (p->profile <= 6) {
        srs_probe_slots(p, 3, ages, (struct srs_range){65, 155}, &previous, reverse);
    } else {
        if (reverse && !srs_probe_slots(p, 0, ages, (struct srs_range){64, 80}, &previous, reverse))
            return;
        if (!srs_probe_slots(p, 1, ages, (struct srs_range){68, 108}, &previous, reverse))
            return;
        if (!reverse)
            srs_probe_slots(p, 0, ages, (struct srs_range){64, 80}, &previous, reverse);
    }
}

static void srs_compact(struct packet *p)
{
    static const uint8_t late_ages[][2] = {{0, 0}, {144, 151}, {165, 172}, {201, 214}};
    struct rsp_patches previous = {0};
    for (unsigned phase = 0; phase < 3; ++phase) {
        for (unsigned length = 0; length < sizeof lengths / sizeof lengths[0]; ++length) {
            struct visit v = {.phase = phase, .length = length};
            for (unsigned age = 110; age <= 112; ++age) {
                v.advance = LOAD_AGE - age;
                if (!srs_pair(p, v, &previous, false))
                    return;
                v.probe = PUBLISH;
                v.slot = length ? srs_release_slots[length] : srs_quiet_slots[phase][age - 110];
                if (!srs_pair(p, v, &previous, false))
                    return;
                v.probe = NO_PROBE;
                v.slot = 0;
            }
            v.advance = LOAD_AGE - INTERIOR_AGE;
            v.probe = PUBLISH;
            v.slot = length ? 79 : srs_quiet_slots[phase][1] + 1;
            if (!srs_pair(p, v, &previous, false))
                return;
            if (length) {
                v.slot = srs_release_slots[length] + 1;
                if (!srs_pair(p, v, &previous, false))
                    return;
                v.probe = NO_PROBE;
                v.slot = 0;
                const unsigned ages[] = {94, 96, 99, late_ages[length][0], late_ages[length][1]};
                for (unsigned i = 0; i < sizeof ages / sizeof ages[0]; ++i) {
                    v.advance = LOAD_AGE - ages[i];
                    if (!srs_pair(p, v, &previous, false))
                        return;
                }
            }
        }
    }
}

static void srs_record(struct accu_result *result)
{
    (void)result;
    const struct packet *const p = &PACKET;
    accu_probe_capture(SRS_ID, p, offsetof(struct packet, rows) + p->count * sizeof *p->rows);
}

static void test_sp_blocked_residues(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct packet *const p = &PACKET;
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = SRS_MAGIC;
    p->version = 4;
    p->stride = sizeof *p->rows;
    p->profile = accu_test_argument();
    static const uint16_t visits[] = {276, 1776, 1776, 1590, 1590, 1638, 1638, 1044, 1044};
    p->expected = visits[p->profile];
    p->source = SRS_DMA_SOURCE;
    p->dest = DMA_DEST;
    p->phase_pc = RCS_CPU + 4 * (rcs_cpu_release - rcs_cpu);
    p->load_pc = RCS_CPU + 4 * (rcs_cpu_load - rcs_cpu);
    p->imem = SBR_IMEM;
    p->dma_slot = SBR_DMA_SLOT;
    p->tail = SBR_TAIL;
    accu_after_cleanup(srs_record);

    const unsigned bytes = 4 * (rcs_cpu_end - rcs_cpu);
    if (!accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&p->origin) ||
        accu_refresh_devices_busy() || bytes > 0x800) {
        p->flags |= BAD_SETUP;
    } else {
        *mask = 0x5556;
        *sp_status = STAGE_SP;
        stage_words(p->source, SRS_DMA_MAX);
        accu_install_code((void *)RCS_CPU, rcs_cpu, bytes);
        const bool reverse = p->profile && !(p->profile & 1);
        if (!p->profile)
            srs_compact(p);
        else if (p->profile <= 2)
            srs_no_probe(p, reverse);
        else
            srs_with_probe(p, reverse);
    }
    p->elapsed = TICKS_READ() - start;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    /* Score after all acquisitions so comparing paired results cannot
       perturb another row's observation window. */
    for (unsigned i = 1; i < p->count; i += 2) {
        struct row *const load = &p->rows[i - (p->rows[i].visit.target == SHAM)];
        const struct row *const sham = &p->rows[i - (p->rows[i].visit.target == DMEM)];
        if (!(sham->flags | load->flags)) {
            load->flags = srs_grade_pair(sham, load);
            p->flags |= load->flags;
        }
    }
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range srs_ranges[] = {
    {1, 2, 1, "Consecutive CPU issue clocks with no RSP probe"},
    {3, 4, 1, "256-byte DMA and consecutive independent RSP END slots"},
    {5, 6, 1, "448-byte DMA and consecutive independent RSP END slots"},
    {7, 8, 1, "136-byte DMA and quiet positive collision controls"},
};
static const struct accu_parameters srs_params = {.ranges = srs_ranges, .range_count = sizeof srs_ranges / sizeof *srs_ranges};
const struct accu_test_meta accu_meta_4133 = {.parameters = &srs_params};
