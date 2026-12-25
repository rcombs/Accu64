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
};

static const uint8_t scr_gaps[SCR_GAPS] __attribute__((section(".rodata.scr_gaps"))) = {
    0, 1, 2, 3, 5, SCR_MAX_GAP,
};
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
               sizeof SCR_LIVE == SCR_LIVE_BYTES && sizeof(struct scr_row) == 100 &&
               offsetof(struct scr_packet, rows) == 92 &&
               sizeof SCR_PACKET <= ACCU_probe_packet_BYTES, "SCR1 live and packet layout");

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

static void scr_prepare(uint32_t *words, const struct scr_row *r)
{
    memcpy(words, scr_body, SCR_BODY_BYTES);
    words[0] = r->mode == SCR_RETAIN ? 0 : scr_body_ops[0];
    words[1 + r->gap] = scr_body_ops[1];
    words[2 + r->gap] = scr_body_ops[2];
    if (r->target < SCR_DATA) {
        accu_install_code((void *)SCR_BODY, words, SCR_BODY_BYTES);
    } else {
        volatile uint32_t *const sp_code = (void *)scr_targets[r->target];
        for (unsigned i = 0; i < SCR_BODY_BYTES / sizeof *words; ++i)
            sp_code[i] = words[i];
    }
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[-1] = SCR_GUARD;
    scr_ledger[0] = SCR_SENTINEL;
    scr_ledger[1] = ~SCR_GUARD;
    __asm__ volatile("sync" ::: "memory");
}

static void scr_measure(struct scr_row *r)
{
    uint32_t words[SCR_BODY_BYTES / sizeof(uint32_t)];
    scr_prepare(words, r);
    /* Each Count write invalidates the previous DPC origin, including
       the off-path seed which gives all arms the same old Count epoch. */
    scr_write_count(SCR_OLD_COUNT);
    if (!accu_rdp_entry_phase(&r->origin)) {
        r->flags = SCR_BAD_PHASE;
        return;
    }
    SCR_LIVE.sample = (struct scr_sample){.seed = r->mode == SCR_NONZERO ? SCR_NEW_COUNT : 0};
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
    if (s->marker != SCR_TAG || s->late != s->gpr || s->early == SCR_SENTINEL ||
        scr_ledger[-1] != SCR_GUARD || scr_ledger[1] != ~SCR_GUARD)
        r->flags |= SCR_BAD_WORD;
    const volatile uint32_t *const backing =
        (void *)(scr_targets[r->target] | 0x20000000u);
    for (unsigned i = 0; i < SCR_BODY_BYTES / sizeof *words; ++i)
        if (backing[i] != words[i])
            r->flags |= SCR_BAD_CODE;
}

static void scr_score_sample(struct accu_result *result, const struct scr_row *r)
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
    const struct scr_sample *const s = &r->s;
    const unsigned target = r->target == SCR_INST ? SCR_DATA : r->target;
    const unsigned close_half = s->close[1] - s->close[0] - 1;
    if (r->mode == SCR_RETAIN) {
        const unsigned phase = r->phase % 3, half = r->phase & 1;
        const unsigned first = retain[target].first[phase] + r->gap * retain[target].spacing;
        const unsigned early = (first + half) / 2;
        const unsigned late = (first + retain[target].lag + half) / 2;
        const unsigned close = retain[target].close[phase];
        accu_timing_check(result, 2 * (s->close[0] - s->open[2]) + close_half - half, close, close);
        accu_timing_check(result, s->early - s->open[2], early, early);
        accu_timing_check(result, s->late - s->open[2], late, late);
    } else {
        const unsigned early = write[target][r->gap].early;
        const unsigned late = write[target][r->gap].late;
        const unsigned close = write[target][r->gap].close;
        accu_timing_check(result, s->early - s->seed, early, early);
        accu_timing_check(result, s->late - s->seed, late, late);
        accu_timing_check(result, 2 * (s->close[0] - s->seed) + close_half, close, close);
    }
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
            scr_score_sample(result, r);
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
    memset(p, 0, offsetof(struct scr_packet, rows));
    p->magic = SCR_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = SCR_VISITS * SCR_CELLS;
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
                for (unsigned i = 0; i < SCR_CELLS; ++i) {
                    const unsigned k = ((visit != 0) != (profile == SCR_REVERSE)) ? SCR_CELLS - 1 - i : i;
                    struct scr_row row = {.visit = visit, .mode = k % SCR_MODES,
                        .gap = scr_gaps[k / SCR_MODES % SCR_GAPS],
                        .phase = k / (SCR_MODES * SCR_GAPS) % SCR_PHASES,
                        .target = k / (SCR_MODES * SCR_GAPS * SCR_PHASES)};
                    scr_measure(&row);
                    p->flags |= row.flags;
                    p->rows[p->complete++] = row;
                }
        }
        p->busy[1] = accu_refresh_devices_busy();
        if (p->busy[0] || p->busy[1])
            p->flags |= SCR_BAD_SETUP;
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        scr_grade(result, p);
}
