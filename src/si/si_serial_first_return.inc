/* Same opening and timestamp PCs as idle SPT1. Vary which of the
   four fixed issue slots contain an SI_STATUS LW. The returned
   words and every ALU instruction that remains are observable. */
enum {
    SIQ_ID = 4017, SIQ_MAGIC = 0x53495131, /* SIQ1 */
    SIQ_HOT = 0, SIQ_IMEM, SIQ_UNCACHED, SIQ_PLACES,
    SIQ_SHAM = 0, SIQ_FIRST, SIQ_TWO, SIQ_FOUR, SIQ_LAST, SIQ_TRAINS,
    SIQ_PI_SHAM = SIQ_TRAINS, SIQ_PI_READ, SIQ_DIVIDE, SIQ_DIVIDE_FORMS = 6,
    SIQ_CASES = SIQ_DIVIDE + SIQ_DIVIDE_FORMS,
    SIQ_CELLS = SIQ_CASES * SIQ_PLACES * SFE_PHASES,
    SIQ_GROUP = SIQ_CASES + 2 * SIQ_DIVIDE,
    SIQ_ROWS = 2 * SFE_PHASES * SIQ_GROUP,
    SIQ_WORDS = SPT_TRAIN_WORDS + 2,
    SIQ_LEDGER_OFFSET = 0x08a00,
    SIQ_BAD_TIMING = 128,
};
enum { SIQ_DIVIDE_SHAM, SIQ_DIVIDE_LOAD, SIQ_DIVIDE_TAP };

struct siq_row {
    uint32_t visit, phase, place, arm, flags, clocks;
    struct spt_sample sample;
};
struct siq_packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin;
    uint32_t status, mi, pi, vi[2], pc[SIQ_PLACES], worker;
    struct siq_row rows[SIQ_ROWS];
};

#define SIQ_LEDGER ((struct spt_sample *)(accu_scratch + SIQ_LEDGER_OFFSET))
extern const uint32_t siq_opcodes[];

_Static_assert(sizeof(struct siq_row) == 184 && offsetof(struct siq_packet, rows) == 68 &&
               sizeof(struct siq_packet) + sizeof(struct sfe_sp_save) <= ACCU_probe_packet_BYTES,
               "SIQ1 wire and original IMEM save");
_Static_assert(SIQ_LEDGER_OFFSET >= SSF_CODE_OFFSET + SSF_OVERLAP_CODE_BYTES &&
               (SIQ_LEDGER_OFFSET >> 11) == ((SSF_CODE_OFFSET + SFE_BODY_OFFSET) >> 11) &&
               SIQ_LEDGER_OFFSET + sizeof(struct spt_sample) <= SSF_CODE_OFFSET + 0x1000 &&
               (SPT_IMEM & 0xfff) + SIQ_WORDS * 4 <= 0x1000,
               "Distinct live lines with the ledger in the body RDRAM row");

static unsigned siq_image(uint32_t *body, unsigned arm)
{
    memcpy(body, spt_idle, SIQ_WORDS * 4);
    if (arm < SIQ_TRAINS) {
        static const uint8_t mask[] = {0, 1, 3, 15, 8};
        for (unsigned i = 0; i < 4; ++i)
            if (mask[arm] & (1u << i))
                body[3 * i] = spt_independent[3 * i];
        return mask[arm];
    }

    body[2] = siq_opcodes[4];
    if (arm < SIQ_DIVIDE) {
        body[0] = siq_opcodes[0];
        if (arm == SIQ_PI_READ)
            body[1] = siq_opcodes[1];
        return 0;
    }

    /* Calibrate the same issue PC with a Count tap in place of the
       SI LW. Move both divide instructions across that PC. The
       identical nonzero operands make MFLO verify the quotient. */
    const unsigned index = arm - SIQ_DIVIDE;
    const unsigned action = index / 2;
    const bool before = index & 1;
    body[before ? 0 : 7] = siq_opcodes[2];
    body[before ? 1 : 8] = siq_opcodes[3];
    if (action == SIQ_DIVIDE_TAP)
        body[3] = siq_opcodes[5];
    if (action == SIQ_DIVIDE_LOAD)
        body[3] = spt_independent[3];
    return action == SIQ_DIVIDE_LOAD ? 2 : 0;
}

static void siq_capture(struct accu_result *result)
{
    (void)result;
    const struct siq_packet *const p = (const void *)ACCU_SCRATCH(probe_packet);
    accu_probe_capture(SIQ_ID, p, offsetof(struct siq_packet, rows) + p->count * sizeof *p->rows);
}

static void siq_check(struct siq_row *r, const struct siq_packet *p, unsigned mask)
{
    const struct spt_sample *const s = &r->sample;
    const uint32_t half = s->stamps[1] - s->stamps[0] - 1;
    if (!s->done || !accu_count_phase_cycles(s->stamps, &r->clocks) ||
        2 * ((s->stamps[2] - s->origin) % 3) + half != r->phase)
        r->flags |= SFE_BAD_PHASE;
    if (!s->edge_seen || s->edge[1] - s->edge[0] > 128 ||
        s->offer[0] - s->edge[1] < 192 || s->mi[2] - s->edge[0] > 1600 ||
        s->ri[0] != s->ri[1] || (s->ri[0] & (SSF_REFRESH | SSF_BANK)) != (SSF_REFRESH | SSF_BANK))
        r->flags |= SFE_BAD_RI;
    if (s->pre[1] != p->status || s->post[1] != p->status || s->mi[1] != p->mi ||
        s->post[0] - s->stamps[3] > 8)
        r->flags |= SFE_BAD_SI;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t expected = mask & (1u << i) ? p->status : i == 2 ? r->phase : 0;
        if (s->values[i] != expected)
            r->flags |= SFE_BAD_BODY;
    }
    unsigned shams = SPT_TRAIN_WORDS - __builtin_popcount(mask);
    if (r->arm >= SIQ_DIVIDE) {
        const unsigned action = (r->arm - SIQ_DIVIDE) / 2;
        shams -= 3 + (action == SIQ_DIVIDE_TAP);
        const uint32_t span = s->stamps[3] - s->stamps[2];
        if (s->poll_stamps[2] != 1 || s->poll_stamps[0] - s->stamps[2] >= span ||
            (action == SIQ_DIVIDE_TAP && s->poll_stamps[1] - s->poll_stamps[0] >= span))
            r->flags |= SFE_BAD_BODY;
    } else if (r->arm >= SIQ_PI_SHAM) {
        shams -= 2 + (r->arm == SIQ_PI_READ);
        if (r->arm == SIQ_PI_READ && s->poll_stamps[2] != p->pi)
            r->flags |= SFE_BAD_BODY;
    }
    if (s->returned != shams)
        r->flags |= SFE_BAD_BODY;
}

static void siq_release(void)
{
    sfe_restore_sp();
    accu_probe_restore_video();
    *mi_mask = saved_mask ? MI_MASK_SET_SI : MI_MASK_CLEAR_SI;
}

static void siq_visit(struct siq_packet *p, unsigned visit, unsigned cell)
{
    const unsigned phase = cell / (SIQ_CASES * SIQ_PLACES);
    const unsigned place = cell / SIQ_CASES % SIQ_PLACES;
    const unsigned arm = cell % SIQ_CASES;
    if (place != SIQ_HOT && arm >= SIQ_DIVIDE)
        return;
    struct siq_row *const r = &p->rows[p->count++];
    const uintptr_t pc = p->pc[place];
    uint32_t body[SIQ_WORDS];
    const unsigned mask = siq_image(body, arm);
    r->visit = visit;
    r->phase = phase;
    r->place = place;
    r->arm = arm;
    if (place == SIQ_IMEM) {
        volatile uint32_t *const imem = (void *)pc;
        for (unsigned i = 0; i < SIQ_WORDS; ++i)
            imem[i] = body[i];
        fence();
    } else {
        accu_install_code((void *)(uintptr_t)p->pc[SIQ_HOT], body, sizeof body);
    }
    /* For the KSEG1 alias, use the old optional store slot for one
       instruction-row primer. The cached ledger keeps subsequent
       sample stores from opening another RDRAM row before launch. */
    ssf_patch((spt_store - spt_image) * 4, place == SIQ_UNCACHED ? siq_opcodes[6] : 0);
    *SIQ_LEDGER = (struct spt_sample){.pc = pc, .origin = p->origin};
    ((spt_worker *)ACCU_SCRATCH(ssf_code))(SIQ_LEDGER, phase);
    r->sample = *SIQ_LEDGER;
    siq_check(r, p, mask);
    const volatile uint32_t *const backing = UncachedAddr((const void *)pc);
    for (unsigned i = 0; i < SIQ_WORDS; ++i)
        if (backing[i] != body[i])
            r->flags |= SFE_BAD_BODY;
}

static unsigned siq_index(unsigned order, unsigned phase, unsigned place, unsigned arm)
{
    const unsigned before = place ? SIQ_CASES + (place - 1) * SIQ_DIVIDE : 0;
    const unsigned cell = phase * SIQ_GROUP + before + arm;
    return order ? SIQ_ROWS - 1 - cell : cell;
}

static bool siq_matched_ri(const struct siq_packet *p)
{
    for (unsigned place = 0; place < SIQ_PLACES; ++place) {
        const unsigned arms = place == SIQ_HOT ? SIQ_CASES : SIQ_DIVIDE;
        for (unsigned phase = 0; phase < SFE_PHASES; ++phase) {
            uint32_t latest = 0, earliest = UINT32_MAX;
            for (unsigned order = 0; order < 2; ++order)
                for (unsigned arm = 0; arm < arms; ++arm) {
                    const struct spt_sample *const s = &p->rows[siq_index(order, phase, place, arm)].sample;
                    const uint32_t lo = s->stamps[2] - s->edge[1], hi = s->stamps[2] - s->edge[0];
                    latest = lo > latest ? lo : latest;
                    earliest = hi < earliest ? hi : earliest;
                }
            if (latest > earliest)
                return false;
        }
    }
    return true;
}

static void siq_score(struct accu_result *result, struct siq_packet *p, int32_t measured, int32_t expected)
{
    accu_timing_check(result, measured, expected, expected);
    if (measured != expected)
        p->flags |= SIQ_BAD_TIMING;
}

static void siq_grade(struct accu_result *result, struct siq_packet *p)
{
    /* The quiet original-console visits isolate a first +1 clock in
       cached residue 1. Each later read costs the same 21 clocks.
       IMEM has 21 clocks from the first read. The primed uncached row
       costs 24 per read above the same KSEG1 ALU schedule. */
    static const int bases[SIQ_PLACES][3] = {{17, 17, 17}, {422, 421, 423}, {465, 467, 466}};
    static const unsigned reads[SIQ_TRAINS] = {0, 1, 2, 4, 1};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct siq_row *const r = &p->rows[i];
        const unsigned n = r->arm, phase = r->phase % 3, place = r->place;
        const int base = bases[place][phase];
        const int service = place == SIQ_UNCACHED ? 24 : 21;
        int expected = base;
        if (n < SIQ_TRAINS) {
            expected += service * reads[n] + (place == SIQ_HOT && phase == 1 && reads[n]);
        } else if (n == SIQ_PI_READ) {
            expected += service + (place == SIQ_HOT && phase == 0);
        } else if (n >= SIQ_DIVIDE) {
            const unsigned form = n - SIQ_DIVIDE;
            const unsigned shifted = (phase + ((form & 1) ? 2 : 0)) % 3;
            expected += 68;
            if (form / 2 == SIQ_DIVIDE_LOAD)
                expected += 21 + (shifted == 1);
        }
        siq_score(result, p, r->clocks, expected);
    }

    for (unsigned order = 0; order < 2; ++order)
        for (unsigned residue = 0; residue < 3; ++residue) {
            int32_t shift[2] = {0, 0};
            /* Sum complementary Count halves to recover the exact
               shift at both the prefix tap and the actual issue PC. */
            for (unsigned phase = residue; phase < SFE_PHASES; phase += 3) {
                const struct spt_sample *const late =
                    &p->rows[siq_index(order, phase, SIQ_HOT, SIQ_DIVIDE + 2 * SIQ_DIVIDE_TAP)].sample;
                const struct spt_sample *const early =
                    &p->rows[siq_index(order, phase, SIQ_HOT, SIQ_DIVIDE + 2 * SIQ_DIVIDE_TAP + 1)].sample;
                for (unsigned tap = 0; tap < 2; ++tap)
                    shift[tap] += (int32_t)((early->poll_stamps[tap] - early->stamps[2]) -
                                            (late->poll_stamps[tap] - late->stamps[2]));
            }
            for (unsigned tap = 0; tap < 2; ++tap)
                siq_score(result, p, shift[tap], 68);
        }
}

static void siq_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    sfe_saved_sp()->active = false;
    accu_probe_save_video();
    if (!claim_si_at(result, uncached_scratch(), siq_release))
        return;
    const uint32_t status = si[SI_STATUS];
    uint32_t origin = 0;
    struct siq_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = SIQ_MAGIC;
    p->version = 2;
    p->expected = SIQ_ROWS;
    p->stride = sizeof p->rows[0];
    accu_after_cleanup(siq_capture);
    if (accu_refresh_devices_busy() || !(refresh_read(0xa4700010) & SSF_REFRESH) ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags = SFE_BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }
    p->origin = origin;
    p->status = status;
    p->mi = *mi_irq;
    p->pi = refresh_read(0xa4600014);
    p->vi[0] = refresh_read(0xa4400000);
    p->vi[1] = refresh_read(0xa4400024);
    p->pc[SIQ_HOT] = sfe_pc[SFE_CACHED];
    p->pc[SIQ_IMEM] = SPT_IMEM;
    p->pc[SIQ_UNCACHED] = (uintptr_t)UncachedAddr((const void *)(uintptr_t)p->pc[SIQ_HOT]);
    p->worker = SSF_CODE;
    const uint32_t sp = refresh_read(0xa4040010), pc = refresh_read(0xa4080000);
    if (!(sp & 1) || (sp & 0xc) || (p->mi & (1 | MI_SI)) || (p->vi[0] & 3) ||
        (status & (SI_BUSY | SI_INTERRUPT)) || accu_refresh_devices_busy()) {
        p->flags = SFE_BAD_SETUP;
    } else {
        volatile struct sfe_sp_save *const save = sfe_saved_sp();
        volatile const uint32_t *const imem = (void *)SPT_IMEM;
        for (unsigned i = 0; i < SIQ_WORDS; ++i)
            save->words[1][i] = imem[i];
        save->count[0] = 0;
        save->count[1] = SIQ_WORDS;
        save->active = true;
        accu_install_code(ACCU_SCRATCH(ssf_code), spt_image, (spt_end - spt_image) * 4);
        for (unsigned visit = 0; visit < 2; ++visit)
            for (unsigned i = 0; i < SIQ_CELLS; ++i)
                siq_visit(p, visit, visit ? SIQ_CELLS - 1 - i : i);
        for (unsigned i = 0; i < p->count; ++i)
            p->flags |= p->rows[i].flags;
        if (refresh_read(0xa4040010) != sp || refresh_read(0xa4080000) != pc || *mi_irq != p->mi ||
            si[SI_STATUS] != status || refresh_read(0xa4600014) != p->pi || accu_refresh_devices_busy())
            p->flags |= SFE_BAD_SP;
        for (unsigned i = 0; i < WORDS; ++i)
            if (pif_ram[i] != uncached_scratch()->saved[i])
                p->flags |= SFE_BAD_PACKET;
        sfe_restore_sp();
    }
    if (p->count != p->expected)
        p->flags |= SFE_BAD_SETUP;
    if (!p->flags && !siq_matched_ri(p))
        p->flags |= SFE_BAD_RI;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        siq_grade(result, p);
}

ACCU_TEST_TABLE(accu_si_first_return_tests) = {
    {SIQ_ID, "si.serial-first-return (CPU clocks)", siq_test,
     .on_demand = true, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
