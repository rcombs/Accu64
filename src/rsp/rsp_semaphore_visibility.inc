#define SVW_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.119.rsp_semaphore_visibility." #name)))
#define SVW_DATA __attribute__((section(".rodata.accu64.after_scopes.final.119.rsp_semaphore_visibility")))

enum { SVW_ZERO, SVW_ONE, SVW_TWO, SVW_FOUR, SVW_SPACED, SVW_POST_FORMS };
enum { SVW_MARK_FIRST, SVW_SEM_FIRST, SVW_SEM_ONLY, SVW_MARK_ONLY, SVW_MARK_LATE, SVW_SEM_EARLY,
       SVW_RSP_ONLY, SVW_VIS_ONLY, SVW_OBSERVERS };
enum { SVW_NOP, SVW_MARKER, SVW_SEMAPHORE };
static const uint8_t svw_slots[SVW_OBSERVERS][2] SVW_DATA = {
    [SVW_MARK_FIRST] = {SVW_MARKER, SVW_SEMAPHORE}, [SVW_SEM_FIRST] = {SVW_SEMAPHORE, SVW_MARKER},
    [SVW_SEM_ONLY] = {SVW_NOP, SVW_SEMAPHORE}, [SVW_MARK_ONLY] = {SVW_MARKER, SVW_NOP},
    [SVW_MARK_LATE] = {SVW_NOP, SVW_MARKER}, [SVW_SEM_EARLY] = {SVW_SEMAPHORE, SVW_NOP},
    [SVW_RSP_ONLY] = {SVW_NOP, SVW_SEMAPHORE}, [SVW_VIS_ONLY] = {SVW_MARKER, SVW_NOP},
};
static const uint8_t svw_dry[] SVW_DATA = {84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94};
static const uint8_t svw_one[] SVW_DATA = {86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100};
static const uint8_t svw_two[] SVW_DATA = {92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103};
static const uint8_t svw_four[] SVW_DATA = {107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120};
static const uint8_t svw_spaced_delays[] SVW_DATA = {
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94,
};
static const struct svw_schedule { const uint8_t *delay; unsigned count; } svw_grid[SVW_POST_FORMS] SVW_DATA = {
    {svw_dry, sizeof svw_dry}, {svw_one, sizeof svw_one}, {svw_two, sizeof svw_two},
    {svw_four, sizeof svw_four}, {svw_spaced_delays, sizeof svw_spaced_delays},
};
/* R4300 specification §§5.7 and 7.6.1 describe the CPU flush buffer.
   Vary the number of offers without inferring how many remain inside it. */
static const uint8_t svw_masks[] SVW_DATA = {0, 8, 12, 15, 15};
enum {
    SVW_PHASES = 2, SVW_ROWS = SVW_PHASES * SVW_OBSERVERS *
        (sizeof svw_dry + sizeof svw_one + sizeof svw_two + sizeof svw_four + sizeof svw_spaced_delays),
    SVW_IMEM = RVI_IMEM, SVW_OLD_WORD = 0x4e3f1c81, SVW_NEW_WORD = 0x8f2e0000,
};

struct svw_clock {
    uint32_t edge_lo, edge_hi, stop, release_lo, release_hi;
    uint32_t early[3], adjacent[3], close[3], cpu, finish;
};
struct svw_row {
    uint32_t form, observer, phase, delay, flags;
    struct svw_clock clock;
    uint32_t offered, marker, rsp, settled, latched, status, pc, mi, after, ri_before, ri_after;
};
struct svw_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t cpu, release, body, spaced, adjacent, read, imem, slots, break_pc, marker, result, final_clear;
    uint32_t dma[4];
    struct svw_row rows[SVW_ROWS];
};
_Static_assert(sizeof(struct svw_clock) == 64 && sizeof(struct svw_row) == 128 &&
               offsetof(struct svw_packet, rows) == 96 && sizeof(struct svw_packet) <= ACCU_probe_packet_BYTES &&
               FG_CODE_OFFSET + FG_CODE_BYTES + SVW_BODY_BYTES <= FG_RING_OFFSET &&
               FG_CODE_OFFSET % 0x4000 + FG_CODE_BYTES + SVW_BODY_BYTES <= 0x4000,
               "SVW1 trace and two warmed CPU images");

extern const uint32_t accu_rvp_warm_limit[], accu_rvp_after_release[];
extern const uint32_t accu_svw_cpu[], accu_svw_cpu_end[], accu_svw_spaced[], accu_svw_adjacent[], accu_svw_read[];
extern const uint32_t accu_svw_rsp[], accu_svw_rsp_end[], accu_svw_rsp_branch[], accu_svw_rsp_slots[], accu_svw_rsp_break[];
typedef unsigned svw_sampler(const struct rvp_plan *, struct svw_clock *);

static SVW_TEXT(install) bool svw_install(const struct svw_packet *p)
{
    if (accu_rvp_cpu_end - accu_rvp_cpu != FG_CODE_BYTES / 4 ||
        accu_svw_cpu_end - accu_svw_cpu != SVW_BODY_BYTES / 4 ||
        SVW_IMEM + 4 * (accu_svw_rsp_end - accu_svw_rsp) > 0x1000)
        return false;
    accu_install_code((void *)p->cpu, accu_rvp_cpu, FG_CODE_BYTES);
    accu_install_code((void *)p->body, accu_svw_cpu, SVW_BODY_BYTES);
    /* Extend the existing I-cache warmup before VI alignment. The release
       store and its two Count stamps are the original RVP instructions. */
    rvp_patch(accu_rvp_warm_limit, (*accu_rvp_warm_limit & 0xffff0000u) | (FG_CODE_BYTES + SVW_BODY_BYTES - 32));
    const uint32_t enter[] = {rvc_branch(0x10000000u, rvp_pc(accu_rvp_after_release), p->body), 0};
    accu_install_code((void *)rvp_pc(accu_rvp_after_release), enter, sizeof enter);
    return true;
}

static SVW_TEXT(patch) void svw_patch(const struct svw_packet *p, const struct svw_row *r)
{
    const unsigned mask = svw_masks[r->form];
    volatile uint32_t *const spaced = UncachedAddr((void *)p->spaced);
    volatile uint32_t *const adjacent = UncachedAddr((void *)p->adjacent);
    for (unsigned i = 0; i < 4; ++i) {
        spaced[32 * i] = r->form == SVW_SPACED ? accu_svw_spaced[32 * i] : 0;
        adjacent[i] = r->form != SVW_SPACED && (mask & (1u << i)) ? accu_svw_adjacent[i] : 0;
    }
    *(volatile uint32_t *)UncachedAddr((void *)p->read) = r->observer < SVW_RSP_ONLY ? *accu_svw_read : 0;
    sync_bus();
    inst_cache_hit_invalidate((void *)p->body, SVW_BODY_BYTES);
    rvp_patch(accu_rvp_phase, rvc_branch(*accu_rvp_phase, rvp_pc(accu_rvp_phase),
                                       rvp_pc(accu_rvp_sled_end) - r->phase * 8));

    const unsigned branch = p->imem + 4 * (accu_svw_rsp_branch - accu_svw_rsp);
    imem[branch / 4] = rvc_branch(*accu_svw_rsp_branch, branch, p->slots - 4 * r->delay);
    const uint32_t ops[] = {0, accu_svw_rsp_slots[0], accu_svw_rsp_slots[1]};
    const uint8_t *const slots = svw_slots[r->observer];
    imem[p->slots / 4] = ops[slots[0]];
    imem[p->slots / 4 + 1] = ops[slots[1]];
    sync_bus();
}

static bool svw_stamp(const uint32_t *s)
{
    return s[2] - s[0] == 3 && s[1] - s[0] - 1 <= 1;
}

static SVW_TEXT(visit) void svw_visit(const struct svw_packet *p, struct svw_row *r)
{
    sp[4] = STOP_SP;
    *pc = p->imem;
    sem_clear();
    const unsigned marker = SVW_DMEM / 4;
    const unsigned output = SVW_RESULT / 4;
    for (int i = -1; i <= 8; ++i)
        dmem[marker + i] = SVW_OLD_WORD;
    dmem[output - 1] = GUARD;
    dmem[output] = dmem[output + 1] = ~GUARD;
    dmem[output + 2] = ~GUARD;
    svw_patch(p, r);

    r->offered = SVW_NEW_WORD | r->delay | (r->form << 8) | (r->observer << 11) | (r->phase << 14);
    const struct rvp_plan plan = {
        {0xa4000000u + SVW_DMEM, r->offered, 0xa404001cu, 0, 0, 0, 0, 0}, 0,
    };
    r->ri_before = *ri_select;
    vi[0] = 0x13016;
    sync_bus();
    if (((svw_sampler *)(uintptr_t)p->cpu)(&plan, &r->clock)) {
        r->flags = BAD_PHASE;
        accu_vi_stop_scanout();
        return;
    }
    r->ri_after = *ri_select;
    r->status = sp[4];
    r->pc = *pc;
    r->mi = *mi;
    r->marker = dmem[output];
    r->rsp = dmem[output + 1];
    r->settled = dmem[marker + SVW_MARK_SLOT / 4];
    r->latched = sp[7];
    sp[4] = STOP_SP;
    sem_clear();
    r->after = *mi;

    const struct svw_clock *const c = &r->clock;
    if (c->edge_hi - c->edge_lo > 128 || c->stop - c->edge_hi > 128 ||
        c->release_lo - c->edge_hi - RVD_RELEASE_AGE > 24 ||
        c->release_hi - c->release_lo > 80 ||
        c->early[0] - c->release_hi > 8 || c->adjacent[0] - c->early[0] > 128 ||
        c->close[0] - c->adjacent[0] > 128 || c->finish - c->release_hi < 512 ||
        !svw_stamp(c->early) || !svw_stamp(c->adjacent) || !svw_stamp(c->close))
        r->flags |= BAD_PHASE;
    if (!quiet() || (r->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) !=
                     (SP_STATUS_HALTED | SP_STATUS_BROKE) ||
        r->pc != p->break_pc + 4)
        r->flags |= BAD_RSP;
    for (unsigned i = 0; i < 4; ++i)
        if (sp[i] != p->dma[i])
            r->flags |= BAD_RSP;
    if (!(r->mi & SP_IRQ) || ((r->mi ^ SP_IRQ) != r->after) || (r->after & (SP_IRQ | RVD_MI_DP)))
        r->flags |= BAD_ACK;

    const unsigned mask = svw_masks[r->form];
    for (int i = -1; i <= 8; ++i) {
        const bool written = i >= 0 && i < 8 && !(i & 1) && (mask & (1u << (i / 2)));
        if (dmem[marker + i] != (written ? r->offered : SVW_OLD_WORD))
            r->flags |= BAD_DATA;
    }
    if (dmem[output - 1] != GUARD || dmem[output + 2] != ~GUARD)
        r->flags |= BAD_DATA;
    const bool cpu = r->observer < SVW_RSP_ONLY;
    const uint8_t *const slots = svw_slots[r->observer];
    const bool rsp = slots[0] == SVW_SEMAPHORE || slots[1] == SVW_SEMAPHORE;
    const bool sample = slots[0] == SVW_MARKER || slots[1] == SVW_MARKER;
    if ((cpu ? c->cpu > rsp : c->cpu != SVW_ABSENT) ||
        (rsp ? r->rsp > cpu : r->rsp != SVW_ABSENT) ||
        (cpu && rsp && c->cpu && r->rsp) ||
        r->latched != (cpu || rsp) ||
        (sample ? r->marker != SVW_OLD_WORD && (r->form == SVW_ZERO || r->marker != r->offered) :
                  r->marker != SVW_ABSENT))
        r->flags |= BAD_DATA;
}

static SVW_TEXT(run) void svw_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    accu_on_cleanup(sem_cleanup);
    struct svw_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct svw_packet){
        .magic = 0x53565731, .version = 2, .stride = sizeof(struct svw_row), .profile = accu_test_argument(),
        .expected = SVW_ROWS, .elapsed = TICKS_READ(), .final_clear = SVW_ABSENT,
        .cpu = rvp_pc(accu_rvp_cpu), .release = rvp_pc(accu_rvp_release),
        .body = ACCU_SCRATCH_BASE + FG_CODE_OFFSET + FG_CODE_BYTES,
        .imem = SVW_IMEM, .marker = SVW_DMEM + SVW_MARK_SLOT, .result = SVW_RESULT,
    };
    p->spaced = p->body + 4 * (accu_svw_spaced - accu_svw_cpu);
    p->adjacent = p->body + 4 * (accu_svw_adjacent - accu_svw_cpu);
    p->read = p->body + 4 * (accu_svw_read - accu_svw_cpu);
    p->slots = p->imem + 4 * (accu_svw_rsp_slots - accu_svw_rsp);
    p->break_pc = p->imem + 4 * (accu_svw_rsp_break - accu_svw_rsp);
    if (!accu_probe_quiet_ntsc_video() || !quiet() || !svw_install(p)) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    install(accu_svw_rsp, accu_svw_rsp_end);
    vi[3] = 1023;
    vi[4] = 0;
    for (unsigned i = 0; i < 4; ++i)
        p->dma[i] = sp[i];
    const bool reverse = p->profile == SVW_REVERSE;
    for (unsigned f = 0; f < SVW_POST_FORMS; ++f) {
        const unsigned form = reverse ? SVW_POST_FORMS - 1 - f : f;
        const struct svw_schedule *const grid = &svw_grid[form];
        const unsigned count = grid->count * SVW_PHASES * SVW_OBSERVERS;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned key = reverse ? count - 1 - i : i;
            struct svw_row *const r = &p->rows[p->count++];
            r->delay = grid->delay[key % grid->count];
            r->phase = key / grid->count % SVW_PHASES;
            r->observer = key / grid->count / SVW_PHASES;
            r->form = form;
            svw_visit(p, r);
            p->flags |= r->flags;
            if (r->flags & (BAD_PHASE | BAD_RSP))
                goto finish;
        }
    }
finish:
    sem_clear();
    p->final_clear = sp[7];
    sem_clear();
    if (p->final_clear || p->count != p->expected)
        p->flags |= BAD_DATA;
    C0_WRITE_STATUS(status);

done:
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct svw_packet, rows) + p->count * sizeof *p->rows);
    accu_exact(result, p->flags, 0);
}

#undef SVW_TEXT
#undef SVW_DATA
