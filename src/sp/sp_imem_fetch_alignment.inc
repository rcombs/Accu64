enum {
    IFG_ID = 2539, IFG_MAGIC = 0x49464c31, /* IFL1 */
    IFG_PADS = 6, IFG_PROFILES = 8, IFG_COMPACT = 10, IFG_SHIFTS = 2, IFG_WIDTHS = 2,
    IFG_LOCAL_WORDS = SOC_ROWS * 16 / 4,
    IFG_BAD_MATCH = 128, IFG_BAD_POLLS = 256,
};
enum { IFG_CORE, IFG_LATE, IFG_EARLY };

struct ifg_image {
    const uint32_t *start, *end, *offer, *poll, *loop;
};
#define IFG_SYMBOLS(name) \
    extern const uint32_t name[], name##_end[], name##_offer[], name##_poll[], name##_loop[]
IFG_SYMBOLS(accu_ifg_core);
IFG_SYMBOLS(accu_ifg_late);
IFG_SYMBOLS(accu_ifg_early);
#undef IFG_SYMBOLS
#define IFG_IMAGE(name) {name, name##_end, name##_offer, name##_poll, name##_loop}
static const struct ifg_image ifg_images[] = {
    IFG_IMAGE(accu_ifg_core), IFG_IMAGE(accu_ifg_late), IFG_IMAGE(accu_ifg_early),
};
#undef IFG_IMAGE

struct ifg_row {
    uint32_t order, phase, bank, width, shift, padding, style, flags;
    uint32_t edge[2], ri[2], release[2], opening[3], count;
    struct soc_stamp hit;
    uint32_t last_idle, polls, marker, mi, ack, pc, status, mem, dram, rd, wr, errors, hash;
    uint32_t cause_slip[2];
};
struct ifg_packet {
    uint32_t magic, version, argument, stride, count, expected, flags, elapsed;
    uint32_t source, local, rows_per_dma, mask, initial_ri, video[4];
    uint32_t cpu_release, cpu_cause, rsp_entry, rsp_offer, rsp_poll, first_slot, period;
    struct ifg_row rows[SOC_ORDERS * SOC_PHASES * IFG_WIDTHS * IFG_PROFILES * IFG_SHIFTS * SOC_BANKS];
};

#define IFG_PACKET (*(struct ifg_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct ifg_row) == 144 && offsetof(struct ifg_packet, rows) == 96 &&
               sizeof(struct ifg_packet) <= ACCU_probe_packet_BYTES,
               "IFL1 packet layout");
_Static_assert(SOC_ROWS * 16 < SOC_PRIME_LOCAL &&
               SOC_LOCAL + IFG_LOCAL_WORDS * 4 + SOC_GUARD_WORDS * 4 < SOC_BANK_BYTES,
               "IFL1 16-byte rows fit the same primed page and guarded SP bank");

static void ifg_restore(void)
{
    soc_restore_devices(IFG_PACKET.mask);
}

static void ifg_capture(struct accu_result *r)
{
    (void)r;
    struct ifg_packet *const p = &IFG_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(IFG_ID, p, offsetof(struct ifg_packet, rows) + p->count * sizeof p->rows[0]);
}

static unsigned ifg_pc(const struct ifg_image *image, const uint32_t *word, unsigned shift)
{
    return SOC_RSP_PC + shift + ((uintptr_t)word - (uintptr_t)image->start);
}

static unsigned ifg_descriptor(const struct ifg_row *r)
{
    return ((SOC_ROWS - 1) << 12) | (r->width - 1);
}

static uint32_t ifg_instruction(const struct ifg_image *image, const uint32_t *word, unsigned padding)
{
    const uint32_t instruction = *word;
    if (word == image->loop)
        return (instruction & 0xffff0000u) | ((instruction - padding) & 0xffff);
    return instruction;
}

static bool ifg_prime(unsigned bank, unsigned descriptor, unsigned entry)
{
    for (unsigned b = 0; b < SOC_BANKS; ++b) {
        const unsigned start = (b * SOC_BANK_BYTES + SOC_LOCAL) / 4 - SOC_GUARD_WORDS;
        for (unsigned i = 0; i < IFG_LOCAL_WORDS + 2 * SOC_GUARD_WORDS; ++i)
            soc_local[start + i] = SOC_GUARD;
    }
    soc_local[SOC_PRIME_LOCAL / 4 - 1] = soc_local[SOC_PRIME_LOCAL / 4 + 2] = SOC_GUARD;
    soc_local[SOC_IN_DRAM / 4] = SOC_SOURCE;
    soc_local[SOC_IN_LOCAL / 4] = SOC_LOCAL + bank * SOC_BANK_BYTES;
    soc_local[SOC_IN_LENGTH / 4] = descriptor;
    soc_local[SOC_OUT_POLLS / 4] = 0;
    soc_local[SOC_OUT_DONE / 4] = 0;
    *soc_pc = entry;

    /* The uncached load in the CPU sampler opens this same page
       again after the rising BANK witness. */
    soc_sp[SOC_MEM] = SOC_PRIME_LOCAL;
    soc_sp[SOC_DRAM] = SOC_SOURCE + SOC_PRIME_LOCAL;
    soc_sp[SOC_RD_LEN] = 7;
    sync_bus();
    return soc_drain() && !(*soc_mi & SOC_MI_SP);
}

static bool ifg_stage(const struct ifg_row *r, const struct ifg_image *image)
{
    const unsigned code_end = ifg_pc(image, image->end, r->shift);
    if (code_end + 4 >= SOC_LOCAL - SOC_GUARD_WORDS * 4)
        return false;

    soc_sp[SOC_SP_STATUS] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                           SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    const unsigned entry = SOC_RSP_PC + r->shift;
    for (const uint32_t *word = image->start; word < image->end; ++word)
        soc_local[(SOC_BANK_BYTES + ifg_pc(image, word, r->shift)) / 4] =
            ifg_instruction(image, word, r->padding);
    soc_local[(SOC_BANK_BYTES + entry - 4) / 4] = SOC_GUARD;
    soc_local[(SOC_BANK_BYTES + code_end) / 4] = SOC_GUARD;
    return ifg_prime(r->bank, ifg_descriptor(r), entry);
}

static unsigned ifg_payload(unsigned bank, unsigned words, uint32_t *witness)
{
    uint32_t hash = 2166136261u;
    unsigned errors = 0;
    for (unsigned b = 0; b < SOC_BANKS; ++b) {
        const unsigned dst = (b * SOC_BANK_BYTES + SOC_LOCAL) / 4;
        for (int i = -SOC_GUARD_WORDS; i < IFG_LOCAL_WORDS + SOC_GUARD_WORDS; ++i) {
            const bool written = b == bank && i >= 0 && (unsigned)i < words;
            const uint32_t actual = soc_local[dst + i];
            errors += actual != (written ? soc_word(i) : SOC_GUARD);
            hash = (hash ^ actual) * 16777619u;
        }
    }
    *witness = hash;
    errors += soc_local[SOC_PRIME_LOCAL / 4] != soc_word(SOC_PRIME_LOCAL / 4);
    errors += soc_local[SOC_PRIME_LOCAL / 4 + 1] != soc_word(SOC_PRIME_LOCAL / 4 + 1);
    errors += soc_local[SOC_PRIME_LOCAL / 4 - 1] != SOC_GUARD;
    errors += soc_local[SOC_PRIME_LOCAL / 4 + 2] != SOC_GUARD;
    return errors;
}

static void ifg_data(struct ifg_row *r, const struct ifg_image *image)
{
    r->errors = ifg_payload(r->bank, SOC_ROWS * r->width / 4, &r->hash);
    for (const uint32_t *word = image->start; word < image->end; ++word)
        r->errors += soc_local[(SOC_BANK_BYTES + ifg_pc(image, word, r->shift)) / 4] !=
                     ifg_instruction(image, word, r->padding);
    r->errors += soc_local[(SOC_BANK_BYTES + SOC_RSP_PC + r->shift - 4) / 4] != SOC_GUARD;
    r->errors += soc_local[(SOC_BANK_BYTES + ifg_pc(image, image->end, r->shift)) / 4] != SOC_GUARD;
    r->errors += soc_local[SOC_IN_DRAM / 4] != SOC_SOURCE;
    r->errors += soc_local[SOC_IN_LOCAL / 4] != SOC_LOCAL + r->bank * SOC_BANK_BYTES;
    r->errors += soc_local[SOC_IN_LENGTH / 4] != ifg_descriptor(r);
    if (r->errors)
        r->flags |= SOC_BAD_DATA;
}

static bool ifg_apertures(struct ifg_row *r)
{
    const struct soc_work *const w = &SOC_WORK;
    memcpy(r->edge, w->edge, sizeof r->edge);
    memcpy(r->release, w->release, sizeof r->release);
    memcpy(r->opening, w->opening, sizeof r->opening);
    r->ri[0] = w->ri;
    r->ri[1] = w->ri_close;
    r->count = w->count;

    const unsigned half = w->opening[1] - w->opening[0] - 1;
    const unsigned age = w->release[0] - w->edge[1];
    if ((w->ri & (SOC_RI_ENABLE | SOC_RI_BANK)) != (SOC_RI_ENABLE | SOC_RI_BANK) ||
        w->ri != w->ri_close || w->edge[1] - w->edge[0] > 60 ||
        age < SOC_AGE + 44 || age > SOC_AGE + 70 || half > 1 ||
        2 * (w->opening[2] % 3) + half != r->phase || w->opening[2] - w->opening[0] != 4 ||
        w->release[1] - w->release[0] > 12 || w->prime != soc_word(SOC_PRIME_LOCAL / 4))
        r->flags |= SOC_BAD_PHASE;
    if (!w->count || w->count > SOC_SLOTS) {
        r->flags |= SOC_BAD_IRQ;
        return false;
    }

    r->hit = w->slot[w->count - 1].cause;
    r->cause_slip[0] = UINT32_MAX;
    for (unsigned i = 0; i < w->count; ++i) {
        const struct soc_slot *const s = &w->slot[i];
        const unsigned gate = SOC_FIRST + i * SOC_PERIOD;
        const unsigned tap_age = s->tap.lo - w->release[0] - gate;
        const unsigned cause_age = s->cause.lo - w->release[0] - gate;
        if (tap_age > 10 || s->tap.value || s->tap.hi - s->tap.lo > 6 ||
            cause_age < SOC_CAUSE_OFFSET || cause_age > SOC_CAUSE_OFFSET + 10 ||
            s->cause.hi - s->cause.lo > 6 ||
            ((s->cause.value & SOC_IP2) && i + 1 != w->count))
            r->flags |= SOC_BAD_OBSERVER;
        if (cause_age < r->cause_slip[0])
            r->cause_slip[0] = cause_age;
        if (cause_age > r->cause_slip[1])
            r->cause_slip[1] = cause_age;
    }
    if (w->count > 1)
        r->last_idle = w->slot[w->count - 2].cause.lo;
    if (w->count < 2 || (w->initial & SOC_IP2) || !(r->hit.value & SOC_IP2) ||
        r->hit.hi - r->edge[0] >= 2400)
        r->flags |= SOC_BAD_IRQ;
    return (r->hit.value & SOC_IP2) != 0;
}

static void ifg_measure(struct ifg_row *r)
{
    const struct ifg_image *const image = &ifg_images[r->style];
    if (!ifg_stage(r, image)) {
        r->flags |= SOC_BAD_SETUP;
        return;
    }

    const struct soc_plan plan = {r->phase, 0, 0, 0xa0000000u | (SOC_SOURCE + SOC_PRIME_LOCAL)};
    memset(&SOC_WORK, 0, sizeof SOC_WORK);
    void *const entry = ACCU_SCRATCH(grant_release_code);
    ((void (*)(struct soc_work *, const struct soc_plan *, void *))entry)(&SOC_WORK, &plan, entry);
    if (!ifg_apertures(r))
        soc_sp[SOC_SP_STATUS] = SP_WSTATUS_SET_HALT;
    if (!soc_drain()) {
        r->flags |= SOC_BAD_FINAL;
        return;
    }
    r->pc = *soc_pc;
    r->mi = *soc_mi;
    r->status = soc_sp[SOC_SP_STATUS];
    r->mem = soc_sp[SOC_MEM];
    r->dram = soc_sp[SOC_DRAM];
    r->rd = soc_sp[SOC_RD_LEN];
    r->wr = soc_sp[SOC_WR_LEN];
    if (soc_sp[SOC_BUSY] || soc_sp[SOC_FULL])
        r->flags |= SOC_BAD_FINAL;
    soc_sp[SOC_SP_STATUS] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->ack = *soc_mi;
    r->polls = soc_local[SOC_OUT_POLLS / 4];
    r->marker = soc_local[SOC_OUT_DONE / 4];
    if (!(r->mi & SOC_MI_SP) || (r->ack & SOC_MI_SP))
        r->flags |= SOC_BAD_IRQ;
    const unsigned bytes = SOC_ROWS * r->width;
    if ((r->status & (SOC_STOPPED | SOC_DMA)) != SOC_STOPPED ||
        r->pc != ifg_pc(image, image->end, r->shift) - 4 ||
        r->polls <= 1 || r->polls > SOC_MAX_POLLS || r->marker != SOC_DONE ||
        r->mem != SOC_LOCAL + r->bank * SOC_BANK_BYTES + bytes || r->dram != SOC_SOURCE + bytes ||
        r->rd != 0xff8 || r->wr != 0xff8)
        r->flags |= SOC_BAD_FINAL;
    ifg_data(r, image);
}

static struct soc_band ifg_irq(const struct ifg_row *r)
{
    return (struct soc_band){r->last_idle - r->release[1], r->hit.hi - r->release[0]};
}

static void ifg_compare(struct ifg_packet *p, const struct ifg_row *a, const struct ifg_row *b)
{
    if (!b) {
        p->flags |= IFG_BAD_MATCH;
        return;
    }
    if ((a->flags | b->flags) & ~(IFG_BAD_POLLS | SOC_BAD_TIMING))
        return;
    if (a->ri[0] != b->ri[0] ||
        a->release[0] - a->edge[1] > b->release[1] - b->edge[0] ||
        b->release[0] - b->edge[1] > a->release[1] - a->edge[0] ||
        a->cause_slip[0] > b->cause_slip[1] || b->cause_slip[0] > a->cause_slip[1]) {
        p->flags |= IFG_BAD_MATCH;
        return;
    }
    const struct soc_band x = ifg_irq(a), y = ifg_irq(b);
    if (!accu_timing_overlaps(x.lo - y.hi, x.hi - y.lo, -16, 20))
        p->flags |= SOC_BAD_TIMING;
}

static unsigned ifg_profile(const struct ifg_row *r)
{
    return r->style == IFG_CORE ? r->padding : IFG_PADS + r->style - IFG_LATE;
}

static void ifg_grade(struct ifg_packet *p)
{
    /* Qualify the exact RSP poll count in each local-bank geometry. Time
       bounds separately describe the 64-Count CPU observation aperture. */
    static const unsigned polls[IFG_WIDTHS][IFG_PROFILES][SOC_BANKS] = {
        {{131, 126}, {118, 111}, {98, 98}, {98, 98}, {90, 86}, {85, 79}, {118, 111}, {147, 137}},
        {{131, 115}, {118,  99}, {98, 98}, {98, 98}, {90, 79}, {85, 74}, {118,  99}, {147, 126}},
    };
    const unsigned arms = p->expected / (SOC_PHASES * SOC_ORDERS);
    for (unsigned start = 0; start < p->count; start += arms) {
        struct ifg_row *const group = &p->rows[start];
        const struct ifg_row *at[IFG_WIDTHS][IFG_PROFILES][IFG_SHIFTS][SOC_BANKS] = {0};
        for (unsigned i = 0; i < arms; ++i) {
            struct ifg_row *const row = &group[i];
            const unsigned w = row->width / 8 - 1, layout = ifg_profile(row);
            at[w][layout][row->shift / 4][row->bank] = row;
            if (row->flags)
                continue;
            if (row->polls != polls[w][layout][row->bank])
                row->flags |= IFG_BAD_POLLS;
            const struct soc_band irq = ifg_irq(row);
            if (!accu_timing_overlaps(irq.lo, irq.hi, 888, 929))
                row->flags |= SOC_BAD_TIMING;
            p->flags |= row->flags;
        }
        for (unsigned i = 0; i < arms; ++i) {
            const struct ifg_row *const row = &group[i];
            const unsigned w = row->width / 8 - 1, layout = ifg_profile(row), shift = row->shift / 4;
            if (shift)
                ifg_compare(p, row, at[w][layout][0][row->bank]);
            if (row->bank)
                ifg_compare(p, row, at[w][layout][shift][0]);
            if (w)
                ifg_compare(p, row, at[0][layout][shift][row->bank]);
            if (row->style == IFG_EARLY)
                ifg_compare(p, row, at[w][IFG_PADS][shift][row->bank]);
        }
    }
}

static void ifg_test(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t *const source = accu_expansion_workspace(SOC_SOURCE, SOC_PAGE);
    if (!source) {
        accu_skip(r, ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    const uint32_t mask = soc_mi[1];
    if (!accu_probe_claim_sp_video(r))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct ifg_packet *const p = &IFG_PACKET;
    memset(p, 0, offsetof(struct ifg_packet, rows));
    p->magic = IFG_MAGIC;
    p->version = 1;
    p->argument = accu_test_argument();
    p->stride = sizeof(struct ifg_row);
    p->source = SOC_SOURCE;
    p->local = SOC_LOCAL;
    p->rows_per_dma = SOC_ROWS;
    p->mask = mask;
    p->elapsed = TICKS_READ();
    const unsigned profiles = p->argument ? IFG_WIDTHS * IFG_PROFILES : IFG_COMPACT;
    const unsigned arms = profiles * IFG_SHIFTS * SOC_BANKS;
    p->expected = SOC_ORDERS * SOC_PHASES * arms;
    accu_on_cleanup(ifg_restore);
    accu_after_cleanup(ifg_capture);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SOC_BAD_SETUP;
        goto done;
    }
    p->video[0] = soc_vi[0];
    p->video[1] = soc_vi[9];
    p->video[2] = soc_vi[10];
    p->video[3] = soc_vi[7];
    p->initial_ri = *soc_ri;
    if (p->video[0] || p->video[1] || p->video[2] != 0x03ff0000 ||
        p->video[3] != REFRESH_NTSC_TOTAL || !(p->initial_ri & SOC_RI_ENABLE)) {
        p->flags = SOC_BAD_SETUP;
        goto done;
    }
    soc_mi[1] = 0x555;
    soc_mi[1] = 2;
    for (unsigned i = 0; i < SOC_PAGE / 4; ++i)
        source[i] = soc_word(i);
    data_cache_hit_writeback_invalidate(source, SOC_PAGE);
    const uintptr_t entry = (uintptr_t)ACCU_SCRATCH(grant_release_code);
    accu_install_code((void *)entry, accu_soc_cpu, SOC_CODE_BYTES);
    accu_install_code((void *)(entry + ((uintptr_t)accu_soc_tap - (uintptr_t)accu_soc_cpu)), accu_soc_sham, 4);
    p->cpu_release = entry + ((uintptr_t)accu_soc_release - (uintptr_t)accu_soc_cpu);
    p->cpu_cause = entry + ((uintptr_t)accu_soc_cause - (uintptr_t)accu_soc_cpu);
    p->rsp_entry = SOC_RSP_PC;
    p->rsp_offer = ifg_pc(&ifg_images[IFG_CORE], accu_ifg_core_offer, 0);
    p->rsp_poll = ifg_pc(&ifg_images[IFG_CORE], accu_ifg_core_poll, 0);
    p->first_slot = SOC_FIRST;
    p->period = SOC_PERIOD;
    for (unsigned phase = 0; phase < SOC_PHASES; ++phase) {
        for (unsigned pass = 0; pass < SOC_ORDERS; ++pass) {
            const unsigned order = pass ^ (p->argument == 2);
            for (unsigned visit = 0; visit < arms; ++visit) {
                const unsigned cell = order ? arms - 1 - visit : visit;
                const unsigned group = cell / (SOC_BANKS * IFG_SHIFTS);
                const unsigned within = !p->argument && group == IFG_PROFILES + 1 ? 4 : group % IFG_PROFILES;
                struct ifg_row *const row = &p->rows[p->count++];
                *row = (struct ifg_row){
                    .order = order, .phase = 2 * (phase + 1), .bank = cell % SOC_BANKS,
                    .shift = cell / SOC_BANKS % IFG_SHIFTS * 4, .width = (group / IFG_PROFILES + 1) * 8,
                    .padding = within < IFG_PADS ? within : 0,
                    .style = within < IFG_PADS ? IFG_CORE : within - IFG_PADS + IFG_LATE,
                };
                ifg_measure(row);
                p->flags |= row->flags;
                if ((row->flags & SOC_BAD_SETUP) || (soc_sp[SOC_SP_STATUS] & SOC_DMA))
                    goto done;
            }
        }
    }
done:
    if (p->count != p->expected)
        p->flags |= SOC_BAD_SETUP;
    else
        ifg_grade(p);
    accu_exact_scored(r, p->flags, SOC_BAD_TIMING);
}

static const struct accu_parameter_range ifg_ranges[] = {
    {1, 1, 1, "Both source widths and all IMEM placements"},
    {2, 2, 1, "Both source widths and all IMEM placements, reverse first"},
};
static const struct accu_parameters ifg_parameters = {
    .ranges = ifg_ranges, .range_count = sizeof ifg_ranges / sizeof *ifg_ranges,
};
const struct accu_test_meta accu_meta_2539 = {.parameters = &ifg_parameters};

ACCU_TEST_TABLE(accu_sp_imem_fetch_alignment_tests) = {
    ACCU_EXPANSION_TEST(IFG_ID, "sp.imem-fetch-alignment (Count)", ifg_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2539),
    {0},
};
