#define RVC_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.38.rsp_vi_compare." #name)))
#define RVC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.38.rsp_vi_compare")))

enum { RVC_VI, RVC_SP, RVC_IRQ, RVC_OBSERVERS };
enum { RVC_COMPARE = 192, RVC_WORKERS = 2, RVC_TRANSFERS = 2, RVC_MASK_VI = 8 };
static const int16_t rvc_skews[] RVC_DATA = {-768, -192, -96, -48, -16, 0, 16, 48, 64, 80, 96, 192, 288, 384, 512, 768};
enum {
    RVC_STEPS = sizeof rvc_skews / sizeof *rvc_skews,
    RVC_ROWS = VISITS * RVC_WORKERS * RVC_TRANSFERS * RVC_STEPS * RVC_OBSERVERS,
};
static const enum kernel rvc_kernels[] RVC_DATA = {MAC_INDEPENDENT, LQV_IMMEDIATE};
static volatile uint32_t *const rvc_mask = (void *)0xa430000cu;
static volatile uint32_t *const rvc_vector = (void *)0x80000180u;
extern void inthandler(void);
extern const uint32_t accu_rvc_cpu[], accu_rvc_cpu_end[], accu_rvc_release[], accu_rvc_dma[];
extern const uint32_t accu_rvc_irq[], accu_rvc_signal[], accu_rvi_results[];
extern const uint32_t accu_rvc_sp[], accu_rvc_sp_end[], accu_rvc_loop_a[], accu_rvc_loop_b[];
extern const uint32_t accu_rvc_results_a[], accu_rvc_results_b[];

struct rvc_stamp { uint32_t lo, hi; };
struct rvc_clock {
    struct rvc_stamp anchor, release, dma, raw;
    uint32_t raw_mi, entry, entry_mi;
    uint32_t status_lo, at_irq, status_hi, offer_lo, offer_hi, after_offer, irq_ack;
};
struct rvc_plan { uint32_t mask, release, poll, status; };
struct rvc_row {
    uint32_t worker, dma, visit, observer;
    int32_t skew;
    uint32_t programmed_release, programmed_poll, flags;
    struct rvc_clock clock;
    uint32_t end_mi, end_status, end_pc, end_mem, end_source, end_length, end_ack;
    uint32_t iterations, yield, worker_hash, dma_hash, left, right, ri_before, ri_after;
};
struct rvc_report {
    uint32_t magic, version, count, failed, stride, compare, cpu, release, dma, handler, offer;
    uint32_t imem, body, results, stop, extension, source, local, bytes;
    uint32_t h_start, v_start, control, mask, status;
    uint32_t old_vector, old_mask, vector_live, vector_restored;
    uint32_t compare_age[RVC_WORKERS][RVC_TRANSFERS], work_age[RVC_WORKERS][RVC_TRANSFERS];
    struct rvc_row calibration[RVC_WORKERS][RVC_TRANSFERS][2];
    struct rvc_row rows[RVC_ROWS];
};
#define rvc (*(struct rvc_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct rvc_clock) == 72 && offsetof(struct rvc_clock, entry) == 36 &&
               offsetof(struct rvc_clock, irq_ack) == 68 && sizeof(struct rvc_row) == 164 &&
               offsetof(struct rvc_report, calibration) == 144 && sizeof rvc <= ACCU_probe_packet_BYTES,
               "SP and VI crossover packet");

static inline uint32_t rvc_cpu_pc(const uint32_t *site)
{
    return ACCU_SCRATCH_BASE + FG_CODE_OFFSET + 4 * (site - accu_rvc_cpu);
}

static RVC_TEXT(vector_write) void rvc_vector_write(uint32_t value)
{
    *rvc_vector = value;
    data_cache_hit_writeback((void *)rvc_vector, 8);
    inst_cache_hit_invalidate((void *)rvc_vector, 8);
    sync_bus();
}

static RVC_TEXT(restore_vector) void rvc_restore_vector(void)
{
    if (!rvc.vector_live)
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *rvc_mask = 0x555;
    vi[4] = 0;
    rvc_vector_write(rvc.old_vector);
    rvc.vector_restored = *rvc_vector;
    rvc.vector_live = 0;
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (rvc.old_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *rvc_mask = command;
    sync_bus();
}

static RVC_TEXT(cleanup) void rvc_cleanup(void)
{
    rvc_restore_vector();
    cleanup();
}

static inline uint32_t rvc_branch(uint32_t word, unsigned at, unsigned to)
{
    return (word & 0xffff0000u) | ((to - at - 4) / 4 & 0xffffu);
}

static RVC_TEXT(install) bool rvc_install(void)
{
    const size_t cpu_bytes = (accu_rvc_cpu_end - accu_rvc_cpu) * 4;
    const size_t extension_words = accu_rvc_sp_end - accu_rvc_sp;
    if (cpu_bytes > FG_CODE_BYTES || rvc.extension + extension_words * 4 > 0x1000)
        return false;
    accu_install_code((void *)rvc.cpu, accu_rvc_cpu, cpu_bytes);
    install(accu_rvi_worker, accu_rvi_worker_end);
    for (unsigned i = 0; i < extension_words; ++i)
        imem[rvc.extension / 4 + i] = accu_rvc_sp[i];
    const uint32_t *const locations[] = {accu_rvc_loop_a, accu_rvc_loop_b, accu_rvc_results_a, accu_rvc_results_b};
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned at = rvc.extension + 4 * (locations[i] - accu_rvc_sp);
        imem[at / 4] = rvc_branch(*locations[i], at, i < 2 ? rvc.body : rvc.results);
    }
    const unsigned branch = rvc.body + RVI_SLOTS * 4 + 4;
    /* Preserve the old decrement and its delay-slot iteration counter. */
    imem[branch / 4] = rvc_branch(0x10000000, branch, rvc.extension);
    volatile uint32_t *const source = rvd_ram(rvc.source);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)(source - 2)), RVD_BYTES + 8);
    source[-2] = rvd_word(0);
    source[-1] = ~rvd_word(0);
    for (unsigned i = 0; i < RVD_BYTES / 4; ++i)
        source[i] = rvd_word(i);
    sync_bus();
    return true;
}

static RVC_TEXT(stage) bool rvc_stage(bool dma)
{
    accu_vi_stop_scanout();
    if (!quiet() || (*mi & (SP_IRQ | RVD_MI_DP)))
        return false;
    sp[4] = STOP_SP;
    *pc = RVI_IMEM;
    sp[0] = RVD_LOCAL - 8;
    sp[1] = rvc.source - 8;
    sync_bus();
    sp[2] = 7;
    sync_bus();
    const uint32_t start = TICKS_READ();
    while ((sp[4] & DMA_FLAGS) && TICKS_READ() - start < TICKS_FROM_MS(5)) {}
    if ((sp[4] & DMA_FLAGS) || sp[0] != RVD_LOCAL || sp[1] != rvc.source ||
        dmem[RVD_LOCAL / 4 - 2] != rvd_word(0) || dmem[RVD_LOCAL / 4 - 1] != ~rvd_word(0))
        return false;
    dmem[RVI_OUTPUT / 4] = 0;
    dmem[RVI_OUTPUT / 4 + 1] = ~0u;
    for (unsigned i = 0; i < 4; ++i)
        dmem[RVI_STORE / 4 + i] = GUARD;
    dmem[RVD_LOCAL / 4 - 1] = RVD_NEIGHBOR;
    for (unsigned i = 0; i < RVD_BYTES / 4; ++i)
        dmem[RVD_LOCAL / 4 + i] = RVD_OLD;
    dmem[(RVD_LOCAL + RVD_BYTES) / 4] = ~RVD_NEIGHBOR;
    sp[0] = RVD_LOCAL;
    sp[1] = rvc.source;
    *(volatile uint32_t *)UncachedAddr((void *)rvc.dma) = dma ? *accu_rvc_dma : 0;
    sync_bus();
    inst_cache_hit_invalidate((void *)rvc.dma, 4);
    return true;
}

static RVC_TEXT(words) uint32_t rvc_words(struct rvc_row *r)
{
    r->iterations = dmem[RVI_OUTPUT / 4];
    r->yield = dmem[RVI_OUTPUT / 4 + 1];
    if (r->yield > 1 || !r->iterations || r->iterations > RVI_ITERATIONS ||
        (r->iterations & 15) || (!r->yield && r->iterations != RVI_ITERATIONS))
        return BAD_DATA;

    struct output actual, want;
    expected(rvc_kernels[r->worker], &want);
    want.iterations = r->iterations;
    want.scalar = r->yield;
    if (rvc_kernels[r->worker] == MAC_INDEPENDENT) {
        const unsigned pairs = r->iterations * RVI_SLOTS / 2;
        for (unsigned i = 0; i < 8; ++i) {
            const int64_t product = (int64_t)(int16_t)inputs[2][i] * (int16_t)inputs[3][i] * 65536;
            const int64_t delta = product + inputs[0][i];
            const int64_t acc = delta * pairs;
            const int64_t before = acc - product;
            const int64_t lo_mid = before >> 16, hi_mid = acc >> 16;
            want.lane[0][i] = lo_mid < INT16_MIN ? 0 : lo_mid > INT16_MAX ? UINT16_MAX : (uint16_t)before;
            want.lane[1][i] = hi_mid < INT16_MIN ? INT16_MIN : hi_mid > INT16_MAX ? INT16_MAX : hi_mid;
            want.lane[2][i] = acc >> 32;
            want.lane[3][i] = acc >> 16;
            want.lane[4][i] = acc;
        }
    }
    uint32_t flags = check_data(&actual, &want, false) ? 0 : BAD_DATA;
    r->worker_hash = rvd_hash(rvd_hash(0, actual.iterations), actual.scalar);
    for (unsigned i = 0; i < 5; ++i)
        for (unsigned j = 0; j < 8; ++j)
            r->worker_hash = rvd_hash(r->worker_hash, actual.lane[i][j]);
    const volatile uint32_t *const source = rvd_ram(rvc.source);
    uint32_t mismatch = 0;
    for (unsigned i = 0; i < RVD_BYTES / 4; ++i) {
        const uint32_t word = dmem[RVD_LOCAL / 4 + i];
        mismatch |= word ^ (r->dma ? rvd_word(i) : RVD_OLD);
        mismatch |= source[i] ^ rvd_word(i);
        r->dma_hash = rvd_hash(r->dma_hash, word);
    }
    r->left = dmem[RVD_LOCAL / 4 - 1];
    r->right = dmem[(RVD_LOCAL + RVD_BYTES) / 4];
    if (mismatch || r->left != RVD_NEIGHBOR || r->right != ~RVD_NEIGHBOR)
        flags |= RVD_BAD_PAYLOAD;
    return flags;
}

static RVC_TEXT(visit) void rvc_visit(struct rvc_row *r, unsigned worker, unsigned dma, unsigned visit,
                                     unsigned observer, int skew, uint32_t release, uint32_t poll)
{
    *r = (struct rvc_row){.worker = worker, .dma = dma, .visit = visit, .observer = observer,
                          .skew = skew, .programmed_release = release, .programmed_poll = poll};
    if (!rvc_stage(dma)) {
        rvc.failed |= r->flags = BAD_SETUP;
        return;
    }
    const struct rvc_plan plan = {observer == RVC_VI ? RVC_MASK_VI : observer == RVC_SP ? SP_IRQ : 0,
                                  release, poll, rvc.status | (observer == RVC_IRQ)};
    vi[3] = RVC_COMPARE;
    vi[4] = 0;
    r->ri_before = *ri_select;
    vi[0] = 0x13016;
    sync_bus();
    typedef unsigned rvc_sampler(const struct rvc_plan *, struct rvc_clock *, uintptr_t);
    if (((rvc_sampler *)(uintptr_t)rvc.cpu)(&plan, &r->clock, rvc.cpu)) {
        rvc.failed |= r->flags = BAD_PHASE;
        return;
    }
    const struct rvc_clock *const c = &r->clock;
    r->ri_after = *ri_select;
    r->end_mi = *mi;
    r->end_status = sp[4];
    r->end_pc = *pc;
    r->end_mem = sp[0];
    r->end_source = sp[1];
    r->end_length = sp[2];
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    vi[4] = 0;
    sync_bus();
    r->end_ack = *mi;
    if (c->anchor.hi - c->anchor.lo > 128 ||
        c->release.lo - c->anchor.hi - release > 16 || c->release.hi - c->release.lo > 128 ||
        c->dma.lo - c->release.hi - 56 > 16 || c->dma.hi - c->dma.lo > 128)
        r->flags |= BAD_PHASE;
    if ((r->end_status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) !=
        (SP_STATUS_HALTED | SP_STATUS_BROKE) || !(r->end_mi & SP_IRQ) ||
        r->end_pc != rvc.stop + 4 || r->end_mem != RVD_LOCAL + dma * RVD_BYTES ||
        r->end_source != rvc.source + dma * RVD_BYTES)
        r->flags |= BAD_RSP;
    r->flags |= rvc_words(r);
    if ((r->end_ack & (SP_IRQ | RVC_MASK_VI | RVD_MI_DP)) || (r->end_mi & RVD_MI_DP))
        r->flags |= BAD_ACK;
    const bool issued = c->offer_hi != 0;
    if (observer == RVC_IRQ) {
        if (!c->entry || !(c->entry_mi & RVC_MASK_VI) || (c->irq_ack & RVC_MASK_VI) ||
            !(c->raw_mi & SP_IRQ) || !c->raw.lo || !c->raw.hi ||
            (r->end_mi & RVC_MASK_VI) || issued == !!(c->at_irq & SP_STATUS_HALTED) ||
            (issued && !(c->after_offer & SP_STATUS_SIG0)) ||
            issued != !!(r->end_status & SP_STATUS_SIG0) || (r->yield && !issued))
            r->flags |= BAD_ACK;
    } else if (c->entry || issued || r->yield || !(r->end_mi & RVC_MASK_VI) ||
               !(c->raw_mi & plan.mask) || !c->raw.lo || !c->raw.hi) {
        r->flags |= RVD_BAD_SAMPLE;
    }
    rvc.failed |= r->flags;
}

static inline uint32_t rvc_center(struct rvc_stamp edge, struct rvc_stamp reference)
{
    return ((edge.lo - reference.hi) + (edge.hi - reference.lo)) / 2;
}

static RVC_TEXT(run) void rvc_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&rvc, 0, sizeof rvc);
    rvc.magic = 0x52564331; /* RVC1 */
    rvc.version = 2;
    rvc.stride = sizeof(struct rvc_row);
    rvc.compare = RVC_COMPARE;
    rvc.cpu = rvc_cpu_pc(accu_rvc_cpu);
    rvc.release = rvc_cpu_pc(accu_rvc_release);
    rvc.dma = rvc_cpu_pc(accu_rvc_dma);
    rvc.handler = rvc_cpu_pc(accu_rvc_irq);
    rvc.offer = rvc_cpu_pc(accu_rvc_signal);
    rvc.imem = RVI_IMEM;
    rvc.body = RVI_IMEM + 4 * (accu_rvi_body - accu_rvi_worker);
    rvc.results = RVI_IMEM + 4 * (accu_rvi_results - accu_rvi_worker);
    rvc.stop = RVI_IMEM + 4 * (accu_rvi_break - accu_rvi_worker);
    rvc.extension = RVI_IMEM + 4 * (accu_rvi_worker_end - accu_rvi_worker);
    rvc.source = RVD_SAME_PAGE;
    rvc.local = RVD_LOCAL;
    rvc.bytes = RVD_BYTES;
    rvc.old_mask = *rvc_mask;
    rvc.old_vector = *rvc_vector;
    rvc.status = (C0_STATUS() & ~0xff01u) | 0x400u;
    C0_WRITE_STATUS(rvc.status);
    if (rvc.old_vector != (0x08000000u | (((uintptr_t)inthandler >> 2) & 0x03ffffffu)) ||
        rvc_vector[1] || (rvc.status & 0x400006u) ||
        !accu_probe_quiet_ntsc_video() || !quiet() || !auxiliary(accu_rvi_save, accu_rvi_save_end)) {
        rvc.failed = BAD_SETUP;
        goto done;
    }
    vector_saved = true;
    accu_on_cleanup(rvc_cleanup);
    restore_inputs();
    prepare();
    if (!rvc_install()) {
        rvc.failed = BAD_SETUP;
        goto done;
    }
    rvc.vector_live = 1;
    rvc_vector_write(0x08000000u | ((rvc.handler >> 2) & 0x03ffffffu));
    *rvc_mask = 0x595; /* Only VI is delivered, SP remains sticky and visible as raw MI. */
    sync_bus();
    rvc.h_start = vi[9];
    rvc.v_start = vi[10];
    rvc.control = 0x13016;
    rvc.mask = *rvc_mask;
    if (rvc.mask != RVC_MASK_VI)
        rvc.failed = BAD_SETUP;
    for (unsigned visit = 0; visit < VISITS && !rvc.failed; ++visit)
        for (unsigned k = 0; k < RVC_WORKERS && !rvc.failed; ++k) {
            const unsigned worker = k ^ visit;
            const uint32_t *const body = accu_rvi_bodies + rvc_kernels[worker] * RVI_SLOTS;
            for (unsigned i = 0; i < RVI_SLOTS; ++i)
                imem[rvc.body / 4 + i] = body[i];
            sync_bus();
            for (unsigned d = 0; d < RVC_TRANSFERS && !rvc.failed; ++d) {
                const unsigned dma = d ^ visit;
                if (!visit) {
                    struct rvc_row *const cal = rvc.calibration[worker][dma];
                    rvc_visit(cal + RVC_VI, worker, dma, visit, RVC_VI, 0, 1024, 42500);
                    if (rvc.failed)
                        break;
                    rvc_visit(cal + RVC_SP, worker, dma, visit, RVC_SP, 0, 1024, 4096);
                    if (rvc.failed)
                        break;
                    rvc.compare_age[worker][dma] = rvc_center(cal[RVC_VI].clock.raw, cal[RVC_VI].clock.anchor);
                    rvc.work_age[worker][dma] = rvc_center(cal[RVC_SP].clock.raw, cal[RVC_SP].clock.release);
                }
                /* Fix release ages across quiet and DMA. Keep the measured
                 * DMA calibration as an independent service witness. */
                const uint32_t compare = rvc.compare_age[worker][0];
                const uint32_t work = rvc.work_age[worker][0];
                if (compare < work + 2048 || compare > 56000 || work < 4096) {
                    rvc.failed |= BAD_PHASE;
                    break;
                }
                for (unsigned b = 0; b < RVC_STEPS && !rvc.failed; ++b) {
                    const int skew = rvc_skews[visit ? RVC_STEPS - 1 - b : b];
                    for (unsigned o = 0; o < RVC_OBSERVERS && !rvc.failed; ++o) {
                        const unsigned observer = visit ? RVC_OBSERVERS - 1 - o : o;
                        const uint32_t release = compare - work + skew;
                        const uint32_t poll = compare - 160 + (observer == RVC_SP ? skew : 0);
                        struct rvc_row *const row = &rvc.rows[rvc.count++];
                        rvc_visit(row, worker, dma, visit, observer, skew, release, poll);
                        if (observer == RVC_IRQ && ((skew == -768 && row->yield) ||
                                                    (skew == 768 && !row->yield)))
                            rvc.failed |= row->flags |= BAD_EDGE;
                    }
                }
            }
        }
done:
    accu_vi_stop_scanout();
    rvc_restore_vector();
    if (rvc.vector_restored && rvc.vector_restored != rvc.old_vector)
        rvc.failed |= BAD_RESTORE;
    if (vector_saved) {
        if (auxiliary(accu_rvi_restore, accu_rvi_restore_end))
            vector_saved = false;
        else
            rvc.failed |= BAD_RESTORE;
    }
    accu_probe_capture(ACCU_RSP_FOREGROUND, &rvc, offsetof(struct rvc_report, rows) + rvc.count * rvc.stride);
    accu_exact(result, rvc.failed, 0);
}
