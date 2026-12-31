/* MRR1 uses the SRW1 quiet cached path to measure CPU-visible reply
   cadence. Keep the independent train, address consumer and endpoint
   substitution in separate result rows. VR4300 UM §§4.6.5 and 12.6.8. */
enum {
    MRR_TRAIN_ID = 4089, MRR_DEPENDENT_ID = 4090, MRR_ENDPOINT_ID = 4091,
    MRR_MAGIC = 0x4d525231, /* MRR1 */
    MRR_MAX_READS = 4, MRR_GAPS = 4,
    MRR_MAX_ROWS = MRR_GAPS * MRR_MAX_READS * 2 * PHASES,
};
enum mrr_mode { MRR_TRAIN, MRR_ADDRESS, MRR_ENDPOINT };

struct mrr_row {
    uint32_t gap, length, arm, phase, flags;
    uint32_t bank[4], stamp[6], words[MRR_MAX_READS], seeds[2], bad_tags;
};

struct mrr_packet {
    uint32_t magic, version, stride, count, expected, flags, mode, argument;
    uint32_t origin, code, first, close, sp_status, elapsed;
    uint32_t pending[2], saved_dmem[6], saved_vi[14];
    struct mrr_row rows[MRR_MAX_ROWS];
};

#define MRR_PACKET (*(struct mrr_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct live) <= MRR_TAIL && MRR_TAIL + 8 <= ACCU_cop1_zero_live_BYTES &&
               sizeof MRR_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               1 + (MRR_MAX_READS - 1) * MRR_GAPS == MRR_TRAIN_SLOTS,
               "MI reply sampler layout");

extern const uint32_t accu_mrr_image[], accu_mrr_end[], accu_mrr_first[], accu_mrr_close[];
extern const uint32_t accu_mrr_ops[MRR_MAX_READS][3], accu_mrr_addresses[3], accu_mrr_consume[];

#include "sysad_mi_read_reply_grade.h"

static void mrr_install(enum mrr_mode mode, unsigned gap, unsigned length, unsigned arm, unsigned bytes)
{
    enum { OP_SHAM, OP_MI, OP_ALT };
    const bool address = mode == MRR_ADDRESS && gap == 2;
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, accu_mrr_image, bytes);
    uint32_t *const body = image + (accu_mrr_first - accu_mrr_image);
    for (unsigned i = 0; i < MRR_MAX_READS; ++i) {
        const bool alternate = i + 1 == length && (address || (mode == MRR_ENDPOINT && arm));
        const unsigned op = i >= length ? OP_SHAM : alternate ? OP_ALT : OP_MI;
        body[i * (gap + 1)] = accu_mrr_ops[i][op];
    }
    if (address) {
        /* The result feeds the instruction immediately after the first
           LW. Either mask outcome selects a safe read-only access:
           MI_VERSION for zero, MI_INTR for four. The matched arm uses
           a preloaded VERSION_WORD at the same two address-generation PCs. */
        body[1] = accu_mrr_addresses[arm];
        body[2] = accu_mrr_addresses[2];
    }
    if (mode == MRR_ADDRESS && !gap && arm) {
        /* SRW1's adjacent sham pair consumes its second word here. */
        body[2] = *accu_mrr_consume;
        body[3] = accu_mrr_ops[2][OP_SHAM];
        body[4] = accu_mrr_ops[3][OP_SHAM];
    }
    accu_install_code(CODE, image, bytes);
}

static void mrr_visit(struct mrr_packet *p, unsigned gap, unsigned length, unsigned arm, unsigned phase)
{
    LIVE = (struct live){.origin = p->origin, .phase = phase,
        .sink = VERSION_WORD, .first = SP_STATUS_ADDR, .prime = {PEER, RAM + 16}};
    ((void (*)(struct live *))CODE)(&LIVE);

    struct mrr_row *const r = &p->rows[p->count++];
    *r = (struct mrr_row){.gap = gap, .length = length, .arm = arm, .phase = phase};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->words, LIVE.words, sizeof LIVE.words);
    memcpy(r->words + 2, (const void *)(ACCU_SCRATCH(cop1_zero_live) + MRR_TAIL), 8);
    memcpy(r->seeds, LIVE.seeds, sizeof r->seeds);
    r->bad_tags = srw_bad_code_tags();

    r->flags = mrr_inspect(p, r);
    p->flags |= r->flags;
}

static void mrr_sweep(struct mrr_packet *p, unsigned bytes)
{
    const bool reverse = p->argument == REVERSE;
    const unsigned first_length = p->mode == MRR_TRAIN ? 0 : p->mode == MRR_ENDPOINT ? 1 : 2;
    const unsigned lengths = p->mode == MRR_ADDRESS ? 1 : MRR_MAX_READS + 1 - first_length;
    const unsigned gaps_count = p->mode == MRR_ADDRESS ? 2 : MRR_GAPS;
    const unsigned arms = p->mode == MRR_TRAIN ? 1 : 2;
    for (unsigned g = 0; g < gaps_count; ++g) {
        const unsigned gap = ordered(g, gaps_count, reverse) * (p->mode == MRR_ADDRESS ? 2 : 1);
        for (unsigned n = 0; n < lengths; ++n) {
            const unsigned length = first_length + ordered(n, lengths, reverse);
            for (unsigned a = 0; a < arms; ++a) {
                const unsigned arm = ordered(a, arms, reverse);
                mrr_install(p->mode, gap, length, arm, bytes);
                for (unsigned phase = 0; phase < PHASES; ++phase)
                    mrr_visit(p, gap, length, arm, ordered(phase, PHASES, reverse));
            }
        }
    }
}

static void mrr_finish(struct accu_result *result)
{
    struct mrr_packet *const p = &MRR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            mrr_score(result, p);
    }
    const unsigned id[] = {MRR_TRAIN_ID, MRR_DEPENDENT_ID, MRR_ENDPOINT_ID};
    accu_probe_capture(id[p->mode], p, offsetof(struct mrr_packet, rows) + p->count * sizeof p->rows[0]);
}

static void mrr_test(struct accu_result *result, enum mrr_mode mode)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct mrr_packet *const p = &MRR_PACKET;
    const unsigned expected[] = {MRR_GAPS * (MRR_MAX_READS + 1) * PHASES, 4 * PHASES, MRR_MAX_ROWS};
    const unsigned bytes = 4 * (accu_mrr_end - accu_mrr_image);
    *p = (struct mrr_packet){.magic = MRR_MAGIC, .version = 1, .stride = sizeof p->rows[0],
        .mode = mode, .argument = accu_test_argument(), .expected = expected[mode],
        .code = SRW_CODE, .first = SRW_CODE + 4 * (accu_mrr_first - accu_mrr_image),
        .close = SRW_CODE + 4 * (accu_mrr_close - accu_mrr_image), .elapsed = TICKS_READ()};
    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(mrr_finish);
    if (bytes > ACCU_cop1_zero_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_NTSC_REFRESH || accu_refresh_devices_busy() ||
        !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    const volatile uint32_t *const dmem = word(DMEM) - 2;
    for (unsigned i = 0; i < 6; ++i)
        p->saved_dmem[i] = dmem[i];
    p->pending[0] = *mi_pending;
    p->sp_status = *word(SP_STATUS_ADDR);
    if (!(p->sp_status & SP_STATUS_HALTED) || *word(MI_VERSION_ADDR) != VERSION_WORD) {
        p->flags = BAD_SETUP;
        return;
    }

    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 32);
    *word(RAM + 16) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    mrr_sweep(p, bytes);
    for (unsigned i = 0; i < 6; ++i)
        if (dmem[i] != p->saved_dmem[i])
            p->flags |= BAD_WORD;
    p->pending[1] = *mi_pending;
    if (accu_refresh_devices_busy() || p->pending[0] != p->pending[1] ||
        *word(SP_STATUS_ADDR) != p->sp_status || vi[0])
        p->flags |= BAD_SETUP;
}

static void mrr_train(struct accu_result *result) { mrr_test(result, MRR_TRAIN); }
static void mrr_dependent(struct accu_result *result) { mrr_test(result, MRR_ADDRESS); }
static void mrr_endpoint(struct accu_result *result) { mrr_test(result, MRR_ENDPOINT); }

static const struct accu_parameter_range mrr_ranges[] = {
    {FORWARD, REVERSE, 1, "MRR1 full MI reply sweep in reciprocal orders"},
};
static const struct accu_parameters mrr_parameters = {
    .ranges = mrr_ranges, .range_count = sizeof mrr_ranges / sizeof mrr_ranges[0],
};
const struct accu_test_meta accu_meta_4089 = {.parameters = &mrr_parameters};
const struct accu_test_meta accu_meta_4090 = {.parameters = &mrr_parameters};
const struct accu_test_meta accu_meta_4091 = {.parameters = &mrr_parameters};
