/* Free-running Count branch and store scope, using the SCR1 warm bracket. */
enum {
    CBI_MAGIC = 0x43424931, /* CBI1 */
    CBI_FORWARD = 0x2c, CBI_REVERSE = 0x30,
};
enum {
    CBI_DEPENDENT, CBI_INDEPENDENT, CBI_ALU, CBI_CONSUMERS,
    CBI_ALIGNMENTS = 2, CBI_ALIGNMENT_STEP = 16,
    CBI_SEQUENCE = 0x14, CBI_BANKS = 2, CBI_EQUAL_CASES = 2,
    CBI_BAD_TIMING = 128,
};

static const uint16_t cbi_delays[] = {
    0, 1, 30, 31, 32, 89, 90, 91, 92, 149, 150, 151, 152,
    869, 870, 871, 872, 899, 900, 901, 929, 930, 931, 932, 989, 990, 991, 992,
};
enum {
    CBI_CASES = sizeof cbi_delays / sizeof *cbi_delays + CBI_EQUAL_CASES,
    CBI_CELLS = CBI_ALIGNMENTS * SCR_PHASES * CBI_CASES * CBI_CONSUMERS,
};
struct cbi_row {
    uint32_t pc, phase, delay, equal, consumer, flags, origin;
    struct scr_sample s;
    uint32_t last_spin, final_word, sp_before, sp_after;
};
struct cbi_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, ledger, origin, sequence_offset, busy[2], compare[2];
    struct cbi_row rows[CBI_BANKS * CBI_CELLS];
};
#define CBI_PACKET (*(struct cbi_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof CBI_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct cbi_packet, rows) == 60 && sizeof(struct cbi_row) == 116 &&
               SCR_DMEM + CBI_ALIGNMENT_STEP + SCR_BODY_BYTES <= SCR_LEDGER - 12,
               "CBI1 export and SP placement");

extern const uint32_t cbi_body[], cbi_body_end[], cbi_equal_branch[], cbi_spin[],
                      cbi_open_store[], cbi_consumers[];
static volatile const uint32_t *const cbi_sp_status = (void *)0xa4040010;

static bool cbi_halted(uint32_t status)
{
    return (status & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) == SP_STATUS_HALTED;
}

static unsigned cbi_offset(const uint32_t *label)
{
    return ((uintptr_t)label - (uintptr_t)cbi_body) / sizeof(uint32_t);
}

static bool cbi_timing(const struct cbi_row *r, uint32_t clocks)
{
    /* The first spin read has a phase-dependent Count aperture. Four
       halted-SP fetch slots advance it by 120 CPU clocks (60 Count).
       Compute the first allowed exit, including equality at the target. */
    static const uint8_t first_spin[SCR_PHASES] = {31, 30, 30, 30, 31, 31};
    static const uint8_t open_to_start[SCR_PHASES] = {119, 121, 120, 120, 120, 120};
    static const uint16_t immediate_close[] = {429, 431, 430};
    const unsigned first = first_spin[r->phase];
    const unsigned extra = r->delay > first ? r->delay - first : 0;
    const bool spin = r->delay && !r->equal;
    const unsigned blocks = spin ? 1 + (extra + 59) / 60 : r->equal;
    const unsigned taken_redirect = r->equal && !r->delay ? 1 : 0;
    const unsigned path_count = 60 * blocks + 15 * taken_redirect;
    const bool register_only = r->consumer == CBI_ALU;
    const uint32_t start = r->s.late;

    /* The adjacent SW consumes the final MFC0 earlier than the late GPR
       copy. Removing the first store moves the GPR and outer close but
       the adjacent SW still observes the same aperture. */
    return start - r->s.open[2] == open_to_start[r->phase] &&
           r->last_spin - start == (spin ? first + 60 * (blocks - 1) : r->delay) &&
           r->final_word - start == first + 15 + path_count &&
           r->s.gpr - start == 62 + path_count - 2 * register_only &&
           clocks == immediate_close[r->phase % 3] + 2 * path_count - 3 * register_only;
}

static void cbi_measure(struct cbi_row *r)
{
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    const unsigned words = cbi_offset(cbi_body_end);
    memcpy(code, cbi_body, words * sizeof *code);
    if (r->equal) {
        code[cbi_offset(cbi_equal_branch)] = cbi_consumers[0];
        memset(code + cbi_offset(cbi_spin), 0, 4 * sizeof *code);
    }
    if (r->consumer)
        code[cbi_offset(cbi_open_store)] = cbi_consumers[r->consumer];

    volatile uint32_t *const body = (void *)(uintptr_t)r->pc;
    r->sp_before = *cbi_sp_status;
    if (!cbi_halted(r->sp_before)) {
        r->flags = SCR_BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < words; ++i)
        body[i] = code[i];
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[-3] = ~SCR_GUARD;
    scr_ledger[-2] = SCR_SENTINEL;
    scr_ledger[-1] = SCR_GUARD;
    scr_ledger[0] = SCR_SENTINEL;
    scr_ledger[1] = ~SCR_GUARD;
    SCR_LIVE.sample = (struct scr_sample){.seed = r->delay};
    __asm__ volatile("sync" ::: "memory");
    ((void (*)(struct scr_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SCR_LIVE, r->pc, r->origin, r->phase);
    r->s = SCR_LIVE.sample;
    r->last_spin = SCR_LIVE.early_copy;
    r->final_word = scr_ledger[-2];
    r->sp_after = *cbi_sp_status;
    const struct scr_sample *const s = &r->s;
    if (!s->done) {
        r->flags = SCR_BAD_EDGE;
        return;
    }

    const unsigned open_half = s->open[1] - s->open[0] - 1;
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    uint32_t clocks;
    if (!accu_count_phase_cycles(stamps, &clocks) ||
        2 * ((s->open[2] - r->origin) % 3) + open_half != r->phase) {
        r->flags |= SCR_BAD_PHASE;
    } else if (!cbi_timing(r, clocks)) {
        r->flags |= CBI_BAD_TIMING;
    }
    if (s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < SCR_AGE ||
        s->open[2] - s->edge[0] > SCR_AGE + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        s->ri[1] != s->ri[0] || s->vi || s->prime != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_EDGE;
    if (!cbi_halted(r->sp_after))
        r->flags |= SCR_BAD_SETUP;

    const uint32_t opening_word = r->consumer == CBI_DEPENDENT ? s->late :
                                  r->consumer == CBI_INDEPENDENT ? SCR_PRIME_WORD : SCR_SENTINEL;
    if (s->marker != SCR_TAG || s->early != opening_word ||
        scr_ledger[-3] != ~SCR_GUARD || scr_ledger[-1] != SCR_GUARD || scr_ledger[1] != ~SCR_GUARD)
        r->flags |= SCR_BAD_WORD;
    for (unsigned i = 0; i < words; ++i)
        if (body[i] != code[i])
            r->flags |= SCR_BAD_CODE;
}

static void cbi_capture(struct accu_result *result)
{
    struct cbi_packet *const p = &CBI_PACKET;
    p->compare[1] = C0_COMPARE();
    if (p->compare[0] != p->compare[1]) {
        p->flags |= SCR_BAD_RESTORE;
        accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct cbi_packet, rows) + p->complete * sizeof(struct cbi_row));
}

static void cbi_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct cbi_packet *const p = &CBI_PACKET;
    memset(p, 0, offsetof(struct cbi_packet, rows));
    p->magic = CBI_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = CBI_BANKS * CBI_CELLS;
    p->stride = sizeof(struct cbi_row);
    p->runner = SCR_RUNNER;
    p->ledger = SCR_LEDGER;
    p->sequence_offset = CBI_SEQUENCE;
    if (!accu_probe_claim_rdp_sp_video(result)) {
        accu_probe_capture(PROBE_ID, p, offsetof(struct cbi_packet, rows));
        return;
    }
    p->compare[0] = C0_COMPARE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_after_cleanup(cbi_capture);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = SCR_BAD_SETUP;
    } else {
        p->busy[0] = accu_refresh_devices_busy();
        if (!p->busy[0] && accu_rdp_entry_phase(&p->origin)) {
            accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
            for (unsigned i = 0; i < p->expected; ++i) {
                const unsigned k = profile == CBI_REVERSE ? p->expected - 1 - i : i;
                const unsigned scenario = k / CBI_CONSUMERS % CBI_CASES;
                const unsigned placement = k / (CBI_CONSUMERS * CBI_CASES * SCR_PHASES);
                const uintptr_t bank = placement / CBI_ALIGNMENTS ? SCR_IMEM : SCR_DMEM;
                struct cbi_row row = {
                    .pc = bank + placement % CBI_ALIGNMENTS * CBI_ALIGNMENT_STEP,
                    .phase = k / (CBI_CONSUMERS * CBI_CASES) % SCR_PHASES,
                    .delay = scenario < CBI_EQUAL_CASES ? scenario : cbi_delays[scenario - CBI_EQUAL_CASES],
                    .equal = scenario < CBI_EQUAL_CASES,
                    .consumer = k % CBI_CONSUMERS, .origin = p->origin,
                };
                cbi_measure(&row);
                p->flags |= row.flags;
                p->rows[p->complete++] = row;
            }
        } else {
            p->flags = SCR_BAD_SETUP;
        }
        p->busy[1] = accu_refresh_devices_busy();
        if (p->busy[1])
            p->flags |= SCR_BAD_SETUP;
    }
    accu_exact(result, p->flags, 0);
}
