/* Preserve the PWS1 linked pair and measure what changes when the
   last RDRAM command deliberately leaves a different row open. */
enum {
    PWR_MAGIC = 0x50575231, /* PWR1 */
    PWR_FORWARD = 0x0f, PWR_REVERSE = 0x10,
    PWR_DENSE_FORWARD = 0x11, PWR_DENSE_REVERSE = 0x12,
    PWR_TARGET = 0x420100, PWR_SAME = PWR_TARGET + 0x40,
    PWR_CONFLICT = PWR_TARGET + 0x800, PWR_OTHER = PWR_TARGET + 0x100000,
    PWR_WORDSETS = 4,
};
enum { PWR_SAME_READ, PWR_CONFLICT_READ, PWR_CONFLICT_WRITE, PWR_OTHER_READ, PWR_PRIMES };
static const uint32_t pwr_addresses[PWR_WORDSETS] = {PWR_TARGET, PWR_SAME, PWR_CONFLICT, PWR_OTHER};
static const uint8_t pwr_prime_area[PWR_PRIMES] = {1, 2, 2, 3};
struct pwr_cut { int slot; unsigned gap; };
static const struct pwr_cut pwr_cuts[] = {
    {-1, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0},
    {0, 2}, {0, 4}, {0, 6}, {0, 8}, {0, 10}, {0, 12}, {0, 14}, {0, 16}, {0, 32}, {0, 64}, {0, 128},
};
static const uint8_t pwr_follower_gaps[] = {0, 4, 8, 10, 14, 16, 64};
static const struct pwr_cut pwr_dense_cuts[] = {
    {-1, 0}, {0, 0}, {2, 0}, {3, 0},
    {0, 1}, {0, 2}, {0, 3}, {0, 4}, {0, 5}, {0, 6}, {0, 32},
};
static const uint8_t pwr_dense_gaps[] = {0, 1, 3, 4, 5, 8, 10, 14, 16, 64};
enum {
    PWR_DENSE_DELAYS = 6,
    PWR_MAX_VISITS = PWR_PRIMES * (1 + 2 * (sizeof pwr_dense_cuts / sizeof *pwr_dense_cuts +
                                 sizeof pwr_dense_gaps + PWR_DENSE_DELAYS)) * PWS_PHASES,
};
enum { PWR_PIF_PAIR, PWR_ROW_READ, PWR_RAM_FOLLOWER };
struct pwr_case {
    unsigned prime, phase, read;
    bool store;
    struct pwr_cut cut;
    unsigned spacing; /* Zero uses the original direct jump. Otherwise, delay = spacing - 1. */
};
struct pwr_work {
    struct pws_trace trace;
    uint32_t prime_addr, base_word, prime_word;
};
struct pwr_row {
    uint32_t cell, flags;
    int32_t clocks, contrast;
    struct pwr_work work;
    uint32_t words[PWR_WORDSETS][PWS_WORDS];
};
struct pwr_packet {
    uint32_t magic, version, profile, count, flags, elapsed, stride;
    uint32_t code, first, second, close, origin[2], window[3], ram[2];
    struct pws_device before, after;
    uint32_t address[PWR_WORDSETS];
    uint32_t original[PWR_WORDSETS][PWS_WORDS], restored[PWR_WORDSETS][PWS_WORDS];
    struct pws_pi_phase pi[2];
    struct pwr_row rows[PWR_MAX_VISITS];
};
#define PWR_WORK (*(struct pwr_work *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define PWR_PACKET (*(struct pwr_packet *)(void *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct pwr_work, prime_addr) == PWR_PRIME_ADDRESS &&
               offsetof(struct pwr_work, base_word) == PWR_BASE_WORD &&
               offsetof(struct pwr_work, prime_word) == PWR_PRIME_WORD &&
               sizeof PWR_WORK <= ACCU_cop1_zero_live_BYTES && sizeof PWR_PACKET <= ACCU_probe_packet_BYTES &&
               sizeof(struct pwr_row) == 196, "PWR1 row and scratch layout");

extern const uint32_t pwr_prepare[], pwr_restore[], pwr_close[], pwr_save_first[], pwr_save_second[];
extern const uint32_t pwr_load_plan[], pwr_prime[], pwr_prime_op[], pwr_wait[], pwr_save[], pwr_end[], pwr_ops[];
extern const uint32_t pwr_prime_jump[], pwr_anchor_delay_end[], pwr_short_delay_end[], pwr_dense_end[];

static unsigned pwr_pair_count(bool dense)
{
    return 2 * PWS_PHASES * (dense ? sizeof pwr_dense_cuts / sizeof *pwr_dense_cuts
                                  : sizeof pwr_cuts / sizeof *pwr_cuts);
}

static unsigned pwr_per_prime(bool dense)
{
    return pwr_pair_count(dense) + PWS_PHASES +
           2 * PWS_PHASES * (dense ? sizeof pwr_dense_gaps + PWR_DENSE_DELAYS : sizeof pwr_follower_gaps);
}

static struct pwr_case pwr_plan(unsigned cell, bool dense)
{
    const unsigned per_prime = pwr_per_prime(dense), pairs = pwr_pair_count(dense);
    const unsigned within = cell % per_prime;
    const unsigned prime = cell / per_prime;
    const unsigned phase = within % PWS_PHASES;
    if (within < pairs)
        return (struct pwr_case){prime, phase, PWR_PIF_PAIR, within / PWS_PHASES & 1,
                                 (dense ? pwr_dense_cuts : pwr_cuts)[within / (2 * PWS_PHASES)], 0};
    if (within < pairs + PWS_PHASES)
        return (struct pwr_case){prime, phase, PWR_ROW_READ, false, {0, 0}, 0};
    const unsigned arm = (within - pairs - PWS_PHASES) / PWS_PHASES;
    const unsigned cut = arm / 2;
    if (dense && cut >= sizeof pwr_dense_gaps)
        return (struct pwr_case){prime, phase, PWR_PIF_PAIR, arm & 1, {3, 0},
                                 1 + cut - sizeof pwr_dense_gaps};
    return (struct pwr_case){prime, phase, PWR_RAM_FOLLOWER, arm & 1,
                             {0, (dense ? pwr_dense_gaps : pwr_follower_gaps)[cut]}, 0};
}

static volatile uint32_t *pwr_words(unsigned area)
{
    return (void *)(uintptr_t)(0xa0000000u | pwr_addresses[area]);
}

static uint32_t pwr_word(unsigned area, unsigned word)
{
    return pws_rdram_values[word] ^ (area << 24);
}

PWS_TEXT static void pwr_install(struct pwr_case visit, size_t bytes)
{
    uint32_t image[PRR_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, pws_image, bytes);
    const uint32_t *const second = pws_slots + PWS_GAP_SLOTS - 1;
    image[pwr_prepare - pws_image] = pws_jump(pwr_load_plan);
    image[pws_warm_limit - pws_image] = (*pws_warm_limit & 0xffff0000u) | bytes;
    image[pws_si_mask - pws_image] = pws_default_si_mask[0];
    image[pws_ri_log - pws_image] = pws_jump(pwr_prime);
    image[pws_ri_log - pws_image + 1] = 0;
    image[pwr_restore - pws_image] = pws_jump(pwr_save);
    image[pwr_restore - pws_image + 1] = 0;
    if (visit.spacing)
        image[pwr_prime_jump - pws_image] = pws_jump(pwr_anchor_delay_end - (visit.spacing - 1));
    if (visit.prime == PWR_CONFLICT_WRITE) {
        image[pwr_prime_op - pws_image] = pwr_ops[0];
        image[pwr_prime_op - pws_image + 1] = pwr_ops[4];
    }
    memcpy(image + (pws_open_pad - pws_image), pws_position_open,
           sizeof(uint32_t) * (pws_position_open_end - pws_position_open));
    image[second - pws_image] = pws_ops[0];

    if (visit.read == PWR_ROW_READ) {
        /* The same opening reaches a direct read of the target word.
           Use its raw value and suppress the second device request. */
        image[pws_first - pws_image] = pwr_ops[1];
        image[second - pws_image] = pwr_ops[2];
        image[pwr_save_first - pws_image] = 0;
    }
    if (visit.read == PWR_RAM_FOLLOWER) {
        /* An independent guard read needs an actual RAM response.
           It never reads the just-written word. */
        image[second - pws_image] = pwr_ops[5];
        image[pwr_save_second - pws_image] = 0;
    }
    if (visit.cut.gap & 1) {
        /* Two jumps with their delay slots consume four clocks.
           Keep the same follower PC and insert the remaining NOPs. */
        image[pws_store - pws_image + 1] = pws_jump(pwr_short_delay_end - (visit.cut.gap + 1));
        image[pws_store - pws_image + 2] = 0;
    } else if (visit.cut.gap) {
        /* Jump after the slot-zero issue and land on the same second
           LW. Two redirects, one NOP and the loop replace five slots. */
        image[pws_store - pws_image + 1] = pws_jump(pwr_wait);
        image[pws_store - pws_image + 2] = pwr_ops[3] | (visit.cut.gap / 2 - 1);
    } else if (visit.cut.slot >= 0 && visit.read != PWR_ROW_READ) {
        /* Use the predecessor's two ALU slots on the initial cuts.
           Slots four and five have matched dry schedules of their own. */
        const int skipped = visit.cut.slot >= 1 && visit.cut.slot <= 3 ? visit.cut.slot : 3;
        unsigned op = 0;
        for (int slot = 1; slot <= 3; ++slot)
            if (slot != skipped)
                image[pws_store - pws_image + slot] = pws_cut_ops[op++];
    }
    if (visit.store) {
        const uint32_t *const pc = visit.cut.slot == -1 ? pws_first - 1 : pws_store + visit.cut.slot;
        image[pc - pws_image] = pws_ops[1];
    }
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);
}

PWS_TEXT static void pwr_measure(struct pwr_packet *p, struct pwr_row *row, unsigned cell, struct pwr_case visit)
{
    const unsigned prime = pwr_prime_area[visit.prime];
    const bool dirty = visit.prime == PWR_CONFLICT_WRITE;
    const uint32_t target = p->address[0] + 4;
    for (unsigned area = 0; area < PWR_WORDSETS; ++area)
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            pwr_words(area)[word] = pwr_word(area, word);
    __asm__ volatile("sync" ::: "memory");
    PWR_WORK = (struct pwr_work){.trace.odd = visit.phase % 2, .prime_addr = p->address[prime] + 4};
    ((prr_runner *)ACCU_SCRATCH(si_stream_code))(&PWR_WORK.trace.taps, PRR_ROM_LAST, target,
        PWS_BASE_GAP / 2 + visit.phase / 2 - PZF_GAP_OVERHEAD);
    row->cell = cell;
    row->work = PWR_WORK;
    const struct pws_trace *const s = &row->work.trace;
    const struct prr_trace *const t = &s->taps;
    if (t->pre_status != p->before.si || t->post_status != p->before.si ||
        (t->pre_mi & PWS_MI_MASK) != p->before.mi || (t->post_mi & PWS_MI_MASK) != p->before.mi)
        row->flags |= PRR_STATE;
    if (!prr_taps(t->anchor_open) || !prr_taps(t->anchor_close) ||
        !prr_taps(t->open) || !prr_taps(t->close) ||
        t->anchor_open[2] - t->quiet < PRR_QUIET ||
        prr_clocks(t->anchor_open, 2, t->anchor_close, 0) < PRR_PIF_MIN ||
        t->anchor_close[0] - t->anchor_open[2] > 2048 ||
        prr_clocks(t->anchor_close, 0, t->open, 2) != PWS_BASE_GAP + (int)visit.phase - 1 ||
        t->close[0] - t->open[2] > 1024 || t->post_count - t->close[2] > 512)
        row->flags |= PRR_STAMPS;
    if (s->line.upper - s->line.lower > PWS_LINE_BRACKET || s->line.upper == s->line.lower ||
        s->ri_start - s->line.upper < PWS_LINE_AGE || s->ri_start - s->line.upper > PWS_LINE_AGE + 16 ||
        s->ri_end - s->line.lower > PRR_LINE_COUNT - PWS_DEPTH_GUARD ||
        !(s->ri_before & PRR_RI_ENABLE) || s->ri_before != s->ri_after ||
        s->ri_end - t->close[2] > PWS_DEPTH_GUARD || t->second_use < 64 || t->second_use > 480)
        row->flags |= PRR_REFRESH;
    if (t->first_value != (visit.read == PWR_ROW_READ ? pwr_word(0, PWS_WORD) : 0) ||
        t->second_value != (visit.read == PWR_RAM_FOLLOWER ? pwr_word(0, 2) : 0) ||
        t->first_use != (visit.read != PWR_PIF_PAIR) || t->anchor_value != p->ram[0] ||
        row->work.base_word != pwr_word(0, 0) ||
        row->work.prime_word != (dirty ? PWS_STORE_VALUE : pwr_word(prime, PWS_WORD)))
        row->flags |= PRR_VALUE;
    if (!(row->flags & PRR_STAMPS))
        row->clocks = prr_clocks(t->open, 2, t->close, 0);

    /* The two changed words, when present, are in separate guard
       triplets. The rest of the preloaded data has to survive. */
    for (unsigned area = 0; area < PWR_WORDSETS; ++area) {
        for (unsigned word = 0; word < PWS_WORDS; ++word) {
            const uint32_t value = pwr_words(area)[word];
            const bool wrote = word == PWS_WORD && ((area == 0 && visit.store) || (area == prime && dirty));
            row->words[area][word] = value;
            if (value != (wrote ? PWS_STORE_VALUE : pwr_word(area, word)))
                row->flags |= PRR_VALUE;
        }
    }
    p->flags |= row->flags;
}

static const struct pwr_row *pwr_cell(const struct pwr_packet *p, unsigned cell, bool reverse)
{
    return &p->rows[reverse ? p->count - 1 - cell : cell];
}

static int pwr_pif_wait(unsigned gap)
{
    return 6 * ((gap + 3) / 6);
}

static int pwr_pif_excess(struct pwr_case visit, unsigned residue)
{
    const bool same = visit.prime == PWR_SAME_READ || visit.prime == PWR_OTHER_READ;
    const bool dirty = visit.prime == PWR_CONFLICT_WRITE;
    if (!visit.store)
        return 0;
    if (!visit.cut.slot) {
        /* The absolute store return stays on its initial SI turn
           until the dry return reaches it. The +3 cut distinguishes
           this boundary from one at +4 with the same even cuts. */
        const int excess = (same ? 6 : dirty ? 18 : 12) - pwr_pif_wait(visit.cut.gap);
        return excess > 0 ? excess : 0;
    }
    if (visit.cut.slot == -1) {
        if (same)
            return residue == 0 && visit.phase == 0 ? 6 : 12;
        return 18 + 6 * (visit.phase >= (dirty ? 2 : 5));
    }
    if (!same)
        return 18 + 6 * (dirty && visit.cut.slot >= 4);
    return 6 + 6 * (visit.cut.slot >= 3 || (visit.cut.slot == 2 && residue == 2));
}

static bool pwr_read_timing(const struct pwr_packet *p, const struct pwr_row *row,
                            struct pwr_case visit, bool reverse, bool dense)
{
    const struct pwr_row *const same = pwr_cell(p, pwr_pair_count(dense) + visit.phase, reverse);
    const struct pwr_row *const conflict = pwr_cell(p, pwr_per_prime(dense) + pwr_pair_count(dense) + visit.phase, reverse);
    const int clocks = row->clocks;
    switch (visit.prime) {
    case PWR_SAME_READ:
        return clocks == 43 || clocks == 44;
    case PWR_OTHER_READ:
        return clocks == same->clocks;
    case PWR_CONFLICT_READ:
        return clocks - same->clocks >= 7 && clocks - same->clocks <= 8;
    case PWR_CONFLICT_WRITE:
        return clocks - conflict->clocks == 3;
    }
    return false;
}

static bool pwr_ram_timing(const struct pwr_row *row, struct pwr_case visit, unsigned residue)
{
    const unsigned gap = visit.cut.gap;
    /* The RAM return depends on the close class. Class one still
       has no original-console calibration. */
    if (residue == 1)
        return true;
    const bool class_two = residue == 2;
    const unsigned step = gap % 3;
    const int same_skew = class_two ? -(step == 2) : -(step == 1);
    const int conflict_skew = class_two ? (step == 1) : -(step != 0);
    const bool conflict = visit.prime == PWR_CONFLICT_READ || visit.prime == PWR_CONFLICT_WRITE;
    const int conflict_zero = 409 - class_two + 3 * (visit.prime == PWR_CONFLICT_WRITE);
    const int same_row = 401 + (int)gap + same_skew;
    const int dry = conflict ? conflict_zero + (int)gap + conflict_skew : same_row;
    const int lower = 6 + (conflict ? conflict_zero : 401);
    /* The independent read reaches the opened target row after the
       posted store. Its close stops advancing through the early cuts
       and resumes at the settled same-row cadence. */
    const int active = same_row > lower ? same_row : lower;
    return row->clocks == (visit.store ? active : dry) - (int)visit.phase &&
           row->contrast == (visit.store ? active - dry : 0);
}

PWS_TEXT static void pwr_grade(struct pwr_packet *p, bool reverse, bool dense)
{
    const unsigned first_standard = dense && reverse ? 2 * PWS_PHASES * PWR_DENSE_DELAYS : 0;
    const uint32_t *const anchor = p->rows[first_standard].work.trace.taps.anchor_close;
    for (unsigned i = 0; i < p->count; ++i) {
        struct pwr_row *const row = &p->rows[i];
        const struct pwr_case visit = pwr_plan(row->cell, dense);
        const unsigned control = row->cell - (visit.store ? PWS_PHASES : 0);
        const uint32_t *const close = row->work.trace.taps.anchor_close;
        const unsigned residue = (2 * ((close[0] - p->origin[0]) % 3) + prr_half(close)) % 3;
        row->contrast = row->clocks - pwr_cell(p, control, reverse)->clocks;
        bool timing = true;
        if (visit.read == PWR_ROW_READ)
            timing = pwr_read_timing(p, row, visit, reverse, dense);
        else if (visit.read == PWR_RAM_FOLLOWER)
            timing = pwr_ram_timing(row, visit, residue);
        else if (residue != 1 || pwr_pif_excess(visit, 0) == pwr_pif_excess(visit, 2)) {
            /* In an unwitnessed class, retain the checks that agree
               on both calibrated phases. Leave the two phase-sensitive
               store cuts observational there. */
            const int base = 722 - (int)visit.phase + pwr_pif_wait(visit.cut.gap);
            const int excess = pwr_pif_excess(visit, residue);
            timing = row->clocks == base + excess && row->contrast == excess;
        }
        if (!timing || (!visit.spacing && prr_clocks(anchor, 0, close, 0) % PRR_PIF_CLOCKS))
            row->flags |= PRR_TIMING;
        p->flags |= row->flags;
    }
}

PWS_TEXT static void pwr_capture(struct accu_result *result)
{
    struct pwr_packet *const p = &PWR_PACKET;
    if (p->address[0]) {
        for (unsigned area = 0; area < PWR_WORDSETS; ++area)
            for (unsigned word = 0; word < PWS_WORDS; ++word)
                pwr_words(area)[word] = p->original[area][word];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned area = 0; area < PWR_WORDSETS; ++area) {
            for (unsigned word = 0; word < PWS_WORDS; ++word) {
                p->restored[area][word] = pwr_words(area)[word];
                if (p->restored[area][word] != p->original[area][word])
                    p->flags |= PWS_BAD_RESTORE;
            }
        }
    }
    p->elapsed = C0_COUNT() - p->elapsed;
    if (result->kind == ACCU_FAULT)
        p->flags |= PRR_SETUP;
    else
        accu_exact_scored(result, p->flags, PRR_TIMING);
    accu_probe_capture(MAP_PIF_BOOT_ROM, p, offsetof(struct pwr_packet, rows) + p->count * sizeof *p->rows);
}

PWS_TEXT static void pwr_run(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct pwr_packet *const p = &PWR_PACKET;
    const bool dense = profile >= PWR_DENSE_FORWARD;
    const bool reverse = profile == PWR_REVERSE || profile == PWR_DENSE_REVERSE;
    const unsigned visits = PWR_PRIMES * pwr_per_prime(dense);
    const size_t bytes = sizeof(uint32_t) * ((dense ? pwr_dense_end : pwr_end) - pws_image);
    *p = (struct pwr_packet){
        .magic = PWR_MAGIC, .version = 6, .profile = profile,
        .stride = sizeof *p->rows, .elapsed = C0_COUNT(),
        .code = PRR_CODE, .first = PRR_CODE + 4 * (pws_first - pws_image),
        .second = PRR_CODE + 4 * (pws_slots - pws_image + PWS_GAP_SLOTS - 1),
        .close = PRR_CODE + 4 * (pwr_close - pws_image),
    };
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_after_cleanup(pwr_capture);
    if (bytes > PRR_CODE_BYTES || !accu_probe_quiet_ntsc_video() ||
        !accu_rdp_entry_phase(&p->origin[0]) || !pws_sample_pi(&p->pi[0], p->origin[0]) ||
        !accu_vi_start_scanout(0x13016, 0, 0x03ff0000))
        goto setup_error;
    const volatile uint32_t *const video = (void *)0xa4400000u;
    p->window[0] = video[7];
    p->window[1] = video[9];
    p->window[2] = video[10];
    p->before = pws_devices();
    if (p->window[0] != 3093 || p->window[1] != 0 || p->window[2] != 0x03ff0000 || !pws_idle(p->before))
        goto setup_error;
    for (unsigned area = 0; area < PWR_WORDSETS; ++area) {
        void *const memory = accu_expansion_workspace(pwr_addresses[area], 16);
        if (!memory)
            goto setup_error;
        data_cache_hit_writeback_invalidate(memory, 16);
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            p->original[area][word] = pwr_words(area)[word];
    }
    for (unsigned area = 0; area < PWR_WORDSETS; ++area)
        p->address[area] = (uintptr_t)pwr_words(area);
    p->ram[0] = pzf_ram[PZF_RAM_WORDS - 1];
    for (unsigned i = 0; i < visits; ++i) {
        const unsigned cell = reverse ? visits - 1 - i : i;
        const struct pwr_case visit = pwr_plan(cell, dense);
        if (i % PWS_PHASES == 0)
            pwr_install(visit, bytes);
        pwr_measure(p, &p->rows[p->count++], cell, visit);
        if (p->flags & (PRR_STATE | PRR_VALUE))
            break;
    }
    p->after = pws_devices();
    if (!pws_idle(p->after) || memcmp(&p->before, &p->after, sizeof p->before))
        p->flags |= PRR_STATE;
    if (!(p->flags & PRR_STATE))
        p->ram[1] = pzf_ram[PZF_RAM_WORDS - 1];
    if (p->ram[0] != p->ram[1])
        p->flags |= PRR_VALUE;
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin[1]) ||
        (p->origin[1] - p->origin[0]) % 3 != 0 || !pws_sample_pi(&p->pi[1], p->origin[1]))
        goto setup_error;
    if (p->count == visits)
        pwr_grade(p, reverse, dense);
    return;

setup_error:
    p->flags |= PRR_SETUP;
}
