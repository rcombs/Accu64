#include "mi_init_consume_layout.h"
#include "test_policy.h"

enum {
    MIX_MAGIC = 0x4d495831, /* MIX1 */
    MIX_SP_SW = 0, MIX_CONFIG_LW, MIX_DATA_LW, MIX_DATA_SW, MIX_CLEAR_SW, MIX_RI_LW, MIX_RI_EDGE, MIX_ARMS,
    MIX_VISITS = 2, MIX_WORDS = 32, MIX_TARGET = 8, MIX_SP_WORDS = 8, MIX_SP_TARGET = 2,
    MIX_CODE_CAPACITY = 0x400 / 4, MIX_RI_ON = 0x20000,
    MIX_FAIL_SETUP = 1, MIX_FAIL_DP = 2, MIX_FAIL_CODE = 4, MIX_FAIL_MODE = 8,
    MIX_FAIL_RAM = 16, MIX_FAIL_SP = 32, MIX_FAIL_VALUE = 64, MIX_FAIL_RI = 128,
    MIX_FAIL_RESTORE = 256, MIX_FAIL_ARM = 512,
};
#define MIX_GUARD UINT32_C(0xcf904d7a)

enum {
    ACCU_mix_window_OFFSET = 0x188e0,
    ACCU_mix_window_BYTES = MIX_WORDS * sizeof(uint32_t),
};
ACCU_SCRATCH_CHECK(mix_window, MIX_WORDS * sizeof(uint32_t), 32);
ACCU_SCRATCH_BEFORE(mix_window, probe_packet);

extern const uint32_t accu_mi_consume_image[], accu_mi_consume_op[], accu_mi_consume_end[], accu_mi_consume_load[], accu_mi_consume_store[];
static volatile uint32_t *const mix_code = (void *)MIX_CODE;
static volatile uint32_t *const mix_sp = (void *)(MIX_LOCAL - MIX_SP_TARGET * sizeof(uint32_t));
static const volatile uint32_t *const config = (void *)0xa3f00000u;
static const volatile uint32_t *const mix_ri = (void *)0xa4700010u;

struct mix_sample {
    uint32_t prime, set, armed, observed, clear, restored, ri_before, ri_after, open, close, value, done;
};
struct mix_row {
    uint32_t visit, arm, target, flags;
    struct mix_sample sample;
    uint32_t ram[MIX_WORDS], local[MIX_SP_WORDS], guards[2];
    uint32_t sp, dp, current, intr;
};
struct mix_report {
    uint32_t magic, version, parameter, expected, complete, stride, flags;
    uint32_t tv, ram, incoming, prepared, config, list, dp_pending, dp_acked;
    uint32_t code, code_words, data, local, sample, ri_before, ri_after;
    struct mix_row rows[MIX_VISITS * MIX_ARMS];
};
#define MIX_REPORT (*(struct mix_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof MIX_REPORT <= ACCU_probe_packet_BYTES && sizeof(struct mix_sample) == MIX_BYTES &&
               offsetof(struct mix_sample, ri_before) == MIX_RI_BEFORE &&
               offsetof(struct mix_sample, done) == MIX_DONE && sizeof(struct mix_row) == 248 &&
               offsetof(struct mix_report, rows) == 88, "MIX1 local sampler and packet layout");

/* Reuse reserved trace storage for the backup checked after cleanup. */
static struct {
    uint32_t ram[MIX_WORDS], code[MIX_CODE_CAPACITY], local[MIX_SP_WORDS], sample[MIX_BYTES / 4 + 2];
    unsigned id;
    bool saved;
} mix_saved __attribute__((section(".accu64_trace_state.mi_init_consume")));

static uint32_t mix_pattern(unsigned i)
{
    return UINT32_C(0x8dcc615a) ^ (UINT32_C(0x01030507) * i);
}

static void mix_save(void)
{
    volatile uint32_t *const window = UncachedAddr(ACCU_SCRATCH(mix_window));
    const volatile uint32_t *const out = (const void *)(MIX_SAMPLE - 4u);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(mix_window), ACCU_mix_window_BYTES);
    for (unsigned i = 0; i < MIX_WORDS; ++i)
        mix_saved.ram[i] = window[i];
    for (unsigned i = 0; i < MIX_REPORT.code_words; ++i)
        mix_saved.code[i] = mix_code[i];
    for (unsigned i = 0; i < MIX_SP_WORDS; ++i)
        mix_saved.local[i] = mix_sp[i];
    for (unsigned i = 0; i < MIX_BYTES / 4 + 2; ++i)
        mix_saved.sample[i] = out[i];
    mix_saved.saved = true;
}

static void mix_restore(void)
{
    close_mode();
    if (mix_saved.saved) {
        volatile uint32_t *const window = UncachedAddr(ACCU_SCRATCH(mix_window));
        for (unsigned i = 0; i < MIX_WORDS; ++i)
            window[i] = mix_saved.ram[i];
        fence();
    }
    accu_probe_restore_rdp_sp_video();
}

static void mix_capture(struct accu_result *result)
{
    struct mix_report *const p = &MIX_REPORT;
    if (mix_saved.saved) {
        const volatile uint32_t *const window = UncachedAddr(ACCU_SCRATCH(mix_window));
        const volatile uint32_t *const out = (const void *)(MIX_SAMPLE - 4u);
        for (unsigned i = 0; i < MIX_WORDS; ++i)
            if (window[i] != mix_saved.ram[i]) p->flags |= MIX_FAIL_RESTORE;
        for (unsigned i = 0; i < p->code_words; ++i)
            if (mix_code[i] != mix_saved.code[i]) p->flags |= MIX_FAIL_RESTORE;
        for (unsigned i = 0; i < MIX_SP_WORDS; ++i)
            if (mix_sp[i] != mix_saved.local[i]) p->flags |= MIX_FAIL_RESTORE;
        for (unsigned i = 0; i < MIX_BYTES / 4 + 2; ++i)
            if (out[i] != mix_saved.sample[i]) p->flags |= MIX_FAIL_RESTORE;
    }
    p->ri_after = *mix_ri;
    if ((mi[0] & MIX_UNSAFE) || ((p->ri_before ^ p->ri_after) & ~MIX_BANK))
        p->flags |= MIX_FAIL_RESTORE;
    accu_probe_capture(mix_saved.id, p, offsetof(struct mix_report, rows) + p->complete * sizeof *p->rows);
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static unsigned mix_grade(const struct mix_report *p, const struct mix_row *r)
{
    const struct mix_sample *const s = &r->sample;
    unsigned flags = 0;
    if (s->done != MIX_MARK)
        flags |= MIX_FAIL_ARM;
    if (s->prime != MIX_LENGTH || s->set != MIX_ACTIVE ||
        s->armed != (r->arm == MIX_CLEAR_SW ? MIX_LENGTH : MIX_ACTIVE) ||
        s->observed != (r->arm == MIX_CLEAR_SW || r->arm == MIX_DATA_SW ? MIX_LENGTH : MIX_ACTIVE))
        flags |= MIX_FAIL_MODE;
    if (s->clear != MIX_LENGTH || s->restored != MIX_LENGTH)
        flags |= MIX_FAIL_RESTORE;

    const unsigned words = r->arm == MIX_DATA_SW ? 4 : r->arm == MIX_CLEAR_SW;
    for (unsigned i = 0; i < MIX_WORDS; ++i) {
        const uint32_t expected = i >= MIX_TARGET && i < MIX_TARGET + words ? MIX_PAYLOAD : mix_pattern(i);
        if (r->ram[i] != expected)
            flags |= MIX_FAIL_RAM;
    }
    for (unsigned i = 0; i < MIX_SP_WORDS; ++i) {
        const uint32_t expected = r->arm == MIX_SP_SW && i == MIX_SP_TARGET ? MIX_PAYLOAD : mix_pattern(i + MIX_WORDS);
        if (r->local[i] != expected)
            flags |= MIX_FAIL_SP;
    }
    if (r->guards[0] != MIX_GUARD || r->guards[1] != MIX_GUARD)
        flags |= MIX_FAIL_SP;
    if (((s->ri_before ^ p->ri_before) & ~MIX_BANK) || ((s->ri_after ^ p->ri_before) & ~MIX_BANK) ||
        (r->arm == MIX_RI_EDGE && !((s->ri_before ^ s->ri_after) & MIX_BANK)))
        flags |= MIX_FAIL_RI;
    if (r->arm >= MIX_RI_LW) {
        if ((s->value ^ s->ri_before) & ~MIX_BANK)
            flags |= MIX_FAIL_VALUE;
    } else {
        const uint32_t expected = r->arm == MIX_CONFIG_LW ? p->config :
                                  r->arm == MIX_DATA_LW ? mix_pattern(MIX_TARGET) : 0;
        if (s->value != expected)
            flags |= MIX_FAIL_VALUE;
    }
    if ((r->sp & 0xd) != 1 || (r->dp & 0x742) || r->current != p->list + sizeof fullsync || (r->intr & 0x21))
        flags |= MIX_FAIL_DP;
    return flags;
}

static void mix_visit(struct mix_report *p, struct mix_row *r)
{
    volatile uint32_t *const window = UncachedAddr(ACCU_SCRATCH(mix_window));
    volatile uint32_t *const out = (void *)MIX_SAMPLE;
    for (unsigned i = 0; i < MIX_WORDS; ++i)
        window[i] = mix_pattern(i);
    for (unsigned i = 0; i < MIX_SP_WORDS; ++i)
        mix_sp[i] = mix_pattern(i + MIX_WORDS);
    for (unsigned i = 0; i < MIX_BYTES / 4; ++i)
        out[i] = 0;
    out[-1] = out[MIX_BYTES / 4] = MIX_GUARD;
    const uint32_t targets[MIX_ARMS] = {MIX_LOCAL, (uintptr_t)config, p->data, p->data, p->data,
                                      (uintptr_t)mix_ri, (uintptr_t)mix_ri};
    const bool store = r->arm == MIX_SP_SW || r->arm == MIX_DATA_SW || r->arm == MIX_CLEAR_SW;
    const uint32_t op = store ? *accu_mi_consume_store : *accu_mi_consume_load;
    const unsigned slot = accu_mi_consume_op - accu_mi_consume_image;
    mix_code[slot] = op;
    r->target = targets[r->arm];
    fence();
    ((void (*)(volatile uint32_t *, uint32_t, bool, bool))MIX_CODE)(out, r->target,
                                                                 r->arm == MIX_CLEAR_SW, r->arm == MIX_RI_EDGE);
    /* SP DMEM and IMEM accept word reads, including the retained stamps. */
    r->sample = (struct mix_sample){out[0], out[1], out[2], out[3], out[4], out[5],
                                    out[6], out[7], out[8], out[9], out[10], out[11]};
    for (unsigned i = 0; i < MIX_WORDS; ++i)
        r->ram[i] = window[i];
    for (unsigned i = 0; i < MIX_SP_WORDS; ++i)
        r->local[i] = mix_sp[i];
    r->guards[0] = out[-1];
    r->guards[1] = out[MIX_BYTES / 4];
    r->sp = sp[4];
    r->dp = dp[3];
    r->current = dp[2];
    r->intr = mi[2];
    r->flags = mix_grade(p, r);
    for (unsigned i = 0; i < p->code_words; ++i)
        if (mix_code[i] != (i == slot ? op : accu_mi_consume_image[i]))
            r->flags |= MIX_FAIL_CODE;
    p->flags |= r->flags;
}

static void mi_init_consume(struct accu_result *result, unsigned parameter)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct mix_report *const p = &MIX_REPORT;
    memset(p, 0, offsetof(struct mix_report, rows));
    p->magic = MIX_MAGIC;
    p->version = 1;
    p->parameter = parameter;
    p->expected = MIX_VISITS * MIX_ARMS;
    p->stride = sizeof *p->rows;
    p->tv = get_tv_type();
    p->ram = get_memory_size();
    p->incoming = mi[0];
    p->code = MIX_CODE;
    p->code_words = accu_mi_consume_end - accu_mi_consume_image;
    p->data = (uintptr_t)UncachedAddr(ACCU_SCRATCH(mix_window)) + MIX_TARGET * sizeof(uint32_t);
    p->local = MIX_LOCAL;
    p->sample = MIX_SAMPLE;
    p->ri_before = *mix_ri;
    mix_saved.id = PROBE_ID;
    mix_saved.saved = false;
    accu_on_cleanup(mix_restore);
    accu_after_cleanup(mix_capture);

    if (!accu_probe_quiet_ntsc_video() || !idle(state()) || !(p->ri_before & MIX_RI_ON) ||
        (p->ram != 0x400000 && p->ram != 0x800000) || !p->code_words || p->code_words > MIX_CODE_CAPACITY) {
        p->flags = MIX_FAIL_SETUP;
        return;
    }
    mix_save();
    /* Leave the length latch at 15 using a dedicated aligned word group. */
    sys_hw_memset(ACCU_SCRATCH(mix_window), 0, LENGTH + 1);
    p->prepared = close_mode();
    if (p->prepared != MIX_LENGTH || !drain_dp(&p->list, &p->dp_pending, &p->dp_acked)) {
        p->flags = MIX_FAIL_DP;
        return;
    }
    p->config = *config;
    for (unsigned i = 0; i < p->code_words; ++i)
        mix_code[i] = accu_mi_consume_image[i];
    for (unsigned visit = 0; visit < MIX_VISITS; ++visit) {
        const bool reverse = (visit != 0) != (parameter == 2);
        for (unsigned i = 0; i < MIX_ARMS; ++i) {
            struct mix_row *const row = &p->rows[p->complete++];
            *row = (struct mix_row){.visit = visit, .arm = reverse ? MIX_ARMS - 1 - i : i};
            mix_visit(p, row);
            if (row->flags & (MIX_FAIL_SP | MIX_FAIL_CODE | MIX_FAIL_RESTORE | MIX_FAIL_DP | MIX_FAIL_ARM))
                return;
        }
    }
}
