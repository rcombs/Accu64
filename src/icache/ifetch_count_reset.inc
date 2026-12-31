/* Cold terminal scope for the IPL3-style MTC0, MFC0, SW sequence. */
enum {
    SCR_MAGIC = 0x53435231, /* SCR1 */
    SCR_FORWARD = 0xc, SCR_REVERSE = 0x10,
    SCR_WARM = 0, SCR_RAM, SCR_DATA, SCR_INST, SCR_TARGETS,
    SCR_RETAIN = 0, SCR_ZERO, SCR_NONZERO, SCR_MODES,
    SCR_PHASES = 6, SCR_GAPS = 6, SCR_VISITS = 2,
    SCR_CELLS = SCR_TARGETS * SCR_PHASES * SCR_GAPS * SCR_MODES,
    SCR_OLD_COUNT = 0x10004000, SCR_NEW_COUNT = 0x40001234,
    SCR_SENTINEL = 0xbe5819f3, SCR_GUARD = 0x81a46c57, SCR_TIMER = 0x8000,
    SCR_BAD_SETUP = 1, SCR_BAD_PHASE = 2, SCR_BAD_EDGE = 4, SCR_BAD_CODE = 8,
    SCR_BAD_WORD = 16, SCR_BAD_RESTORE = 32, SCR_BAD_MATCH = 64,
    SCT_MAGIC = 0x53435431, /* SCT1 */
    SCT_FORWARD = 0x1c, SCT_REVERSE = 0x20,
    SCT_SP_FORWARD = 0x24, SCT_SP_REVERSE = 0x28,
    SCT_DEPENDENT = 0, SCT_INDEPENDENT, SCT_COPY, SCT_NOP, SCT_CONSUMERS,
    SCT_EPOCHS = 2, SCT_MODES = SCT_EPOCHS * SCT_CONSUMERS,
    SCT_GAPS = 3, SCT_CELLS = 2 * SCR_PHASES * SCT_GAPS * SCT_MODES,
};

static const uint8_t scr_gaps[SCR_GAPS] __attribute__((section(".rodata.scr_gaps"))) = {
    0, 1, 2, 3, 5, SCR_MAX_GAP,
};
static const uint8_t sct_gaps[SCT_GAPS] = {1, 2, SCR_MAX_GAP};
static const uint8_t sct_sp_gaps[SCT_GAPS] = {0, 1, 2};
static const uintptr_t scr_targets[SCR_TARGETS] __attribute__((section(".rodata.scr_targets"))) = {
    SCR_BODY, SCR_BODY | 0x20000000u, SCR_DMEM, SCR_IMEM,
};
struct scr_sample {
    uint32_t open[3], close[3], edge[2], ri[2], seed, prime;
    uint32_t early, late, gpr, marker, vi, done;
};
struct scr_live {
    struct scr_sample sample;
    uint64_t saved[8];
    uint32_t early_copy;
};
struct scr_row {
    uint32_t visit, target, gap, mode, phase, flags, origin;
    struct scr_sample s;
};
struct scr_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, ledger, targets[SCR_TARGETS], ipl3_magic, ipl3_after;
    uint32_t count[2], compare[2], cause[2], busy[2];
    struct scr_row rows[SCR_VISITS * SCR_CELLS];
};

enum {
    ACCU_scr_runner_OFFSET = ACCU_ifetch_edge_code_OFFSET, ACCU_scr_runner_BYTES = SCR_RUN_BYTES,
    ACCU_scr_body_OFFSET = SCR_BODY - ACCU_SCRATCH_BASE, ACCU_scr_body_BYTES = SCR_BODY_BYTES,
    ACCU_scr_live_OFFSET = ACCU_ifetch_edge_live_OFFSET, ACCU_scr_live_BYTES = SCR_LIVE_BYTES,
};
#define SCR_LIVE (*(struct scr_live *)ACCU_SCRATCH(scr_live))
#define SCR_PACKET (*(struct scr_packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(scr_runner, SCR_RUN_BYTES, 32);
ACCU_SCRATCH_CHECK(scr_body, SCR_BODY_BYTES, 32);
ACCU_SCRATCH_CHECK(scr_live, SCR_LIVE_BYTES, 8);
ACCU_SCRATCH_BEFORE(dcr_work, scr_runner);
ACCU_SCRATCH_BEFORE(scr_runner, scr_body);
ACCU_SCRATCH_BEFORE(scr_body, scr_live);
_Static_assert(SCR_RUNNER == ACCU_SCRATCH_BASE + ACCU_scr_runner_OFFSET &&
               SCR_PRIME >= SCR_BODY + SCR_BODY_BYTES &&
               SCR_PRIME + 16 <= ACCU_SCRATCH_BASE + ACCU_scr_live_OFFSET &&
               !((SCR_BODY ^ SCR_PRIME) & ~0x7ffu) &&
               SCR_DMEM + SCR_BODY_BYTES < SCR_LEDGER - 4 &&
               (SCR_LEDGER & 0xfffu) + 8 <= 0x1000,
               "SCR1 fixed warm path and SP ledger placement");
_Static_assert(offsetof(struct scr_sample, close) == SCR_CLOSE &&
               offsetof(struct scr_sample, edge) == SCR_EDGE &&
               offsetof(struct scr_sample, seed) == SCR_SEED &&
               offsetof(struct scr_sample, done) == SCR_DONE &&
               offsetof(struct scr_live, saved) == SCR_SAVED &&
               offsetof(struct scr_live, early_copy) == SCR_COPY &&
               sizeof SCR_LIVE == SCR_LIVE_BYTES && sizeof(struct scr_row) == 100 &&
               offsetof(struct scr_packet, rows) == 92 &&
               sizeof SCR_PACKET <= ACCU_probe_packet_BYTES && SCT_CELLS <= SCR_CELLS,
               "SCR1 and SCT1 live and packet layout");

extern const uint32_t scr_runner[], scr_body[], scr_body_ops[];
static volatile uint32_t *const scr_ledger = (void *)SCR_LEDGER;

static void scr_write_count(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$9; nop; nop; nop" :: "r"(value) : "memory");
}

static void scr_restore(void)
{
    accu_probe_restore_rdp_sp_video();
    const volatile struct accu_ipl3_count *const boot = (void *)ACCU_IPL3_COUNT_ADDRESS;
    if (boot->magic != SCR_PACKET.ipl3_magic || boot->after_reset != SCR_PACKET.ipl3_after)
        SCR_PACKET.flags |= SCR_BAD_RESTORE;
    /* This ROM exits through the cold mailbox. Reestablish a startup
       Count epoch and preserve the entry timer state for the export. */
    scr_write_count(SCR_PACKET.count[0]);
    if (!(SCR_PACKET.cause[0] & SCR_TIMER) && (C0_CAUSE() & SCR_TIMER))
        C0_WRITE_COMPARE(SCR_PACKET.compare[0]);
    SCR_PACKET.count[1] = C0_COUNT();
    SCR_PACKET.compare[1] = C0_COMPARE();
    SCR_PACKET.cause[1] = C0_CAUSE();
}

static void scr_capture(struct accu_result *result)
{
    struct scr_packet *const p = &SCR_PACKET;
    if (p->compare[0] != p->compare[1] || ((p->cause[0] ^ p->cause[1]) & SCR_TIMER))
        p->flags |= SCR_BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(PROBE_ID, p, offsetof(struct scr_packet, rows) + p->complete * sizeof(struct scr_row));
}

static void scr_stage(uint32_t *words, unsigned target)
{
    if (target < SCR_DATA) {
        accu_install_code((void *)SCR_BODY, words, SCR_BODY_BYTES);
    } else {
        volatile uint32_t *const sp_code = (void *)scr_targets[target];
        for (unsigned i = 0; i < SCR_BODY_BYTES / sizeof *words; ++i)
            sp_code[i] = words[i];
    }
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[-1] = SCR_GUARD;
    scr_ledger[0] = SCR_SENTINEL;
    scr_ledger[1] = ~SCR_GUARD;
    __asm__ volatile("sync" ::: "memory");
}

static void scr_prepare(uint32_t *words, const struct scr_row *r, unsigned mode, unsigned consumer)
{
    memcpy(words, scr_body, SCR_BODY_BYTES);
    words[0] = mode == SCR_RETAIN ? 0 : scr_body_ops[0];
    words[1 + r->gap] = scr_body_ops[1];
    words[2 + r->gap] = scr_body_ops[2 + consumer];
    scr_stage(words, r->target);
}

static void scr_measure(struct scr_row *r, unsigned mode, unsigned consumer)
{
    uint32_t words[SCR_BODY_BYTES / sizeof(uint32_t)];
    scr_prepare(words, r, mode, consumer);
    /* Each Count write invalidates the previous DPC origin, including
       the off-path seed which gives all arms the same old Count epoch. */
    scr_write_count(SCR_OLD_COUNT);
    if (!accu_rdp_entry_phase(&r->origin)) {
        r->flags = SCR_BAD_PHASE;
        return;
    }
    SCR_LIVE.sample = (struct scr_sample){.seed = mode == SCR_NONZERO ? SCR_NEW_COUNT : 0};
    ((void (*)(struct scr_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SCR_LIVE, scr_targets[r->target], r->origin, r->phase);
    r->s = SCR_LIVE.sample;
    const struct scr_sample *const s = &r->s;
    if (!s->done) {
        r->flags = SCR_BAD_EDGE;
        return;
    }

    const unsigned open_half = s->open[1] - s->open[0] - 1;
    const unsigned close_half = s->close[1] - s->close[0] - 1;
    if (open_half > 1 || s->open[2] - s->open[0] != 4 ||
        2 * ((s->open[2] - r->origin) % 3) + open_half != r->phase ||
        close_half > 1 || s->close[2] - s->close[0] != 3)
        r->flags |= SCR_BAD_PHASE;
    if (s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < SCR_AGE ||
        s->open[2] - s->edge[0] > SCR_AGE + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) || s->ri[1] != s->ri[0] ||
        s->vi || s->prime != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_EDGE;
    if (s->marker != SCR_TAG || s->late != s->gpr ||
        scr_ledger[-1] != SCR_GUARD || scr_ledger[1] != ~SCR_GUARD)
        r->flags |= SCR_BAD_WORD;
    if (consumer == SCT_DEPENDENT) {
        if (s->early == SCR_SENTINEL)
            r->flags |= SCR_BAD_WORD;
    } else {
        const uint32_t expected = consumer == SCT_INDEPENDENT ? SCR_PRIME_WORD : SCR_SENTINEL;
        if (s->early != expected)
            r->flags |= SCR_BAD_WORD;
    }
    if (consumer == SCT_COPY)
        r->s.gpr = SCR_LIVE.early_copy;
    const volatile uint32_t *const backing =
        (void *)(scr_targets[r->target] | 0x20000000u);
    for (unsigned i = 0; i < SCR_BODY_BYTES / sizeof *words; ++i)
        if (backing[i] != words[i])
            r->flags |= SCR_BAD_CODE;
}

struct scr_timing { unsigned early, late, close; };

static struct scr_timing scr_expected_sample(const struct scr_row *r, unsigned mode, unsigned consumer)
{
    /* Close and sample offsets in the unchanged-Count control, in CPU
       clocks from the third opening stamp. The GPR sample lags the
       immediate SW path by one clock on hot RAM and about a fetch slot on
       uncached paths. DMEM and IMEM have the same qualified response. */
    static const struct {
        uint16_t close[3];
        uint8_t first[3], spacing, lag;
    } retain[] = {
        {{24, 24, 24}, {5, 5, 5}, 1, 1},
        {{642, 641, 640}, {103, 102, 101}, 33, 34},
        {{575, 577, 576}, {90, 92, 91}, 30, 29},
    };
    /* For write arms the immediate SW and delayed GPR are offsets from
       the written Count. The close also keeps the closing Count half. */
    static const struct {
        uint8_t early, late;
        uint16_t close;
    } write[][SCR_MAX_GAP + 1] = {
        {{0, 0, 17}, {0, 0, 18}, {0, 1, 18}, {1, 1, 18}, [5] = {2, 2, 18}, [8] = {3, 4, 18}},
        {{0, 0, 503}, {0, 16, 504}, {17, 34, 507}, {33, 50, 507}, [5] = {66, 83, 507}, [8] = {116, 133, 507}},
        {{0, 0, 454}, {0, 14, 455}, {15, 29, 455}, {30, 44, 455}, [5] = {60, 74, 455}, [8] = {105, 119, 455}},
    };
    const unsigned target = r->target == SCR_INST ? SCR_DATA : r->target;
    const bool dependency = consumer == SCT_DEPENDENT || consumer == SCT_COPY;
    unsigned early, late, close;
    if (mode == SCR_RETAIN) {
        const unsigned phase = r->phase % 3, half = r->phase & 1;
        const unsigned first = retain[target].first[phase] + r->gap * retain[target].spacing;
        const unsigned lead = dependency || target == SCR_DATA ? 0 : target == SCR_WARM ? 1 : 2;
        early = (first + half) / 2;
        late = (first + retain[target].lag + half - lead) / 2;
        close = retain[target].close[phase];
    } else {
        early = write[target][r->gap].early;
        late = write[target][r->gap].late;
        close = write[target][r->gap].close;
        if (!dependency && target != SCR_DATA) {
            if (target == SCR_WARM)
                late = early;
            else if (r->gap != 1)
                --late;
        }
    }

    /* KSEG1 closes separate the GPR dependency from the posted SW
       turn. At gap 1 after MTC0 the independent instruction reaches
       the same close as its dependent counterpart for each store
       condition. The cached alias pays only the one-clock dependency.
       VR4300 User's Manual §6.3.3, MFC0 (p. 469) and Chapter 19. */
    if (target == SCR_DATA) {
        /* The late GPR is shared by all four SP consumers. A store
           adds three CPU clocks at the same dependency. After the
           adjacent Count write and read, the dependent arm closes
           one clock earlier than the independent arm. */
        close += !dependency && mode != SCR_RETAIN && r->gap == 0;
        if (consumer >= SCT_COPY)
            close -= 3;
    } else {
        if (!dependency) {
            if (target == SCR_WARM)
                --close;
            else if (mode == SCR_RETAIN || r->gap != 1)
                close -= 3;
        }
        if (target == SCR_RAM && consumer >= SCT_COPY)
            close -= 6;
    }

    return (struct scr_timing){early, late, close};
}

static void scr_score_sample(struct accu_result *result, const struct scr_row *r,
                             unsigned mode, unsigned consumer)
{
    const struct scr_sample *const s = &r->s;
    const struct scr_timing expected = scr_expected_sample(r, mode, consumer);
    const uint32_t epoch = mode == SCR_RETAIN ? s->open[2] : s->seed;
    const unsigned close_half = s->close[1] - s->close[0] - 1;
    const unsigned opening_half = mode == SCR_RETAIN ? r->phase & 1 : 0;
    const unsigned observed_close = 2 * (s->close[0] - epoch) + close_half - opening_half;
    accu_timing_check(result, observed_close, expected.close, expected.close);
    if (consumer == SCT_DEPENDENT || consumer == SCT_COPY)
        accu_timing_check(result, (consumer == SCT_COPY ? s->gpr : s->early) - epoch,
                          expected.early, expected.early);
    accu_timing_check(result, s->late - epoch, expected.late, expected.late);
}

static void scr_grade(struct accu_result *result, struct scr_packet *p)
{
    for (unsigned i = 0; i < p->complete; i += SCR_MODES) {
        uint32_t young = 0, old = UINT32_MAX;
        for (unsigned j = 0; j < SCR_MODES; ++j) {
            const struct scr_row *const r = &p->rows[i + j];
            const uint32_t lo = r->s.open[2] - r->s.edge[1], hi = r->s.open[2] - r->s.edge[0];
            young = lo > young ? lo : young;
            old = hi < old ? hi : old;
            scr_score_sample(result, r, r->mode, SCT_DEPENDENT);
        }
        if (young > old)
            p->flags |= SCR_BAD_MATCH;
    }
}

static void sct_grade(struct accu_result *result, struct scr_packet *p)
{
    for (unsigned i = 0; i < p->complete; i += SCT_MODES) {
        uint32_t young = 0, old = UINT32_MAX;
        for (unsigned j = 0; j < SCT_MODES; ++j) {
            const struct scr_row *const r = &p->rows[i + j];
            const unsigned consumer = r->mode / SCT_EPOCHS;
            const unsigned mode = r->mode % SCT_EPOCHS ? SCR_NONZERO : SCR_RETAIN;
            const uint32_t lo = r->s.open[2] - r->s.edge[1], hi = r->s.open[2] - r->s.edge[0];
            young = lo > young ? lo : young;
            old = hi < old ? hi : old;
            scr_score_sample(result, r, mode, consumer);
        }
        if (young > old)
            p->flags |= SCR_BAD_MATCH;
    }
}

static void scr_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    struct scr_packet *const p = &SCR_PACKET;
    const bool sp_consumers = profile == SCT_SP_FORWARD || profile == SCT_SP_REVERSE;
    const bool consumers = sp_consumers || profile == SCT_FORWARD || profile == SCT_REVERSE;
    const bool reverse = profile == SCR_REVERSE || profile == SCT_REVERSE || profile == SCT_SP_REVERSE;
    const unsigned cells = consumers ? SCT_CELLS : SCR_CELLS;
    const unsigned modes = consumers ? SCT_MODES : SCR_MODES;
    const unsigned gaps = consumers ? SCT_GAPS : SCR_GAPS;
    const uint8_t *const gap_values = sp_consumers ? sct_sp_gaps : consumers ? sct_gaps : scr_gaps;
    const unsigned first_target = sp_consumers ? SCR_DATA : SCR_WARM;
    memset(p, 0, offsetof(struct scr_packet, rows));
    p->magic = consumers ? SCT_MAGIC : SCR_MAGIC;
    p->version = consumers ? 1 : 2;
    p->profile = profile;
    p->expected = SCR_VISITS * cells;
    p->stride = sizeof(struct scr_row);
    p->runner = SCR_RUNNER;
    p->ledger = SCR_LEDGER;
    for (unsigned i = 0; i < SCR_TARGETS; ++i)
        p->targets[i] = scr_targets[i];
    const volatile struct accu_ipl3_count *const boot = (void *)ACCU_IPL3_COUNT_ADDRESS;
    p->ipl3_magic = boot->magic;
    p->ipl3_after = boot->after_reset;

    if (!accu_probe_claim_rdp_sp_video(result)) {
        accu_probe_capture(PROBE_ID, p, offsetof(struct scr_packet, rows));
        return;
    }
    p->count[0] = C0_COUNT();
    p->compare[0] = C0_COMPARE();
    p->cause[0] = C0_CAUSE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(scr_restore);
    accu_after_cleanup(scr_capture);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = SCR_BAD_SETUP;
    } else {
        p->busy[0] = accu_refresh_devices_busy();
        if (!p->busy[0]) {
            accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
            for (unsigned visit = 0; visit < SCR_VISITS; ++visit)
                for (unsigned i = 0; i < cells; ++i) {
                    const unsigned k = ((visit != 0) != reverse) ? cells - 1 - i : i;
                    struct scr_row row = {.visit = visit, .mode = k % modes,
                        .gap = gap_values[k / modes % gaps],
                        .phase = k / (modes * gaps) % SCR_PHASES,
                        .target = first_target + k / (modes * gaps * SCR_PHASES)};
                    const unsigned consumer = consumers ? row.mode / SCT_EPOCHS : SCT_DEPENDENT;
                    const unsigned mode = consumers ? (row.mode % SCT_EPOCHS ? SCR_NONZERO : SCR_RETAIN) : row.mode;
                    scr_measure(&row, mode, consumer);
                    p->flags |= row.flags;
                    p->rows[p->complete++] = row;
                }
        }
        p->busy[1] = accu_refresh_devices_busy();
        if (p->busy[0] || p->busy[1])
            p->flags |= SCR_BAD_SETUP;
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        if (consumers)
            sct_grade(result, p);
        else
            scr_grade(result, p);
    }
}
