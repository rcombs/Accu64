#include "sysad_indexed_writeback_layout.h"

enum {
    IVW_ID = 4101, IVW_POST_ID = 4102, IVW_MAGIC = 0x49565731, /* IVW1 */
    IVW_DENSE_LAST = 30, IVW_FULL_TAILS = 1 + 2 * (IVW_DENSE_LAST + 2),
    IVW_MAX_ROWS = 6 * PHASES * IVW_FULL_TAILS,
    IVW_GUARD_WORDS = 4, IVW_LINE_WORDS = 4, IVW_BACK_WORDS = 12,
    IVW_SP_WORDS = 5, IVW_PEER_SEED = 0xbb4e5836,
};
enum { IVW_NOP, IVW_INDEX, IVW_HIT };
enum { IVW_ISSUE, IVW_ALU, IVW_MI };
static const uint8_t ivw_compact_gaps[][5] = {
    {0, 21, 22, 23, IVW_LAST_GAP}, {0, 13, 14, 15, IVW_LAST_GAP},
};
static const uint8_t ivw_post_gaps[][4] = {
    {0, 2, 25, IVW_LAST_GAP}, {0, 2, 18, IVW_LAST_GAP},
};

struct ivw_live {
    uint32_t origin, phase, prime, dirty, bank[4], stamps[6], tags[2], value, primed, i_errors;
};
struct ivw_row {
    uint8_t own, op, dirty, post, gap, tail, phase, flags;
    struct ivw_live trace;
    uint32_t words[IVW_LINE_WORDS], sp_word;
};
struct ivw_packet {
    uint32_t magic, version, stride, count, expected, flags, profile, post_test;
    uint32_t origin, code, open, issue, elapsed, prepared, pending, sp_status;
    uint32_t saved_vi[14], saved_ram[IVW_BACK_WORDS], saved_peer, saved_sp[IVW_SP_WORDS];
    struct ivw_row rows[IVW_MAX_ROWS];
};

#define IVW_LIVE (*(struct ivw_live *)ACCU_SCRATCH(cop1_zero_live))
#define IVW_PACKET (*(struct ivw_packet *)ACCU_SCRATCH(probe_packet))
#define IVW_CODE_PTR ((void *)(uintptr_t)IVW_CODE)

extern const uint32_t accu_ivw_image[], accu_ivw_end[], accu_ivw_issue[], accu_ivw_post[];
extern const uint32_t accu_ivw_close[], accu_ivw_record[], accu_ivw_ops[];
extern const uint32_t accu_ivw_post_address[], accu_ivw_post_value[];

_Static_assert(IVW_CODE == SRV_CODE && IVW_CODE_BYTES <= DIRTY_CODE_BYTES &&
               sizeof IVW_LIVE <= ACCU_cop1_zero_live_BYTES &&
               ((SRV_VICTIM & 0x1fff) + 16 <= ((ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET) & 0x1fff)) &&
               offsetof(struct ivw_live, bank) == IVW_BANK && offsetof(struct ivw_live, stamps) == IVW_STAMP &&
               offsetof(struct ivw_live, tags) == IVW_TAGS && offsetof(struct ivw_live, value) == IVW_RESULT &&
               offsetof(struct ivw_live, i_errors) == IVW_I_ERRORS &&
               sizeof(struct ivw_row) == 104 && offsetof(struct ivw_packet, rows) == 192 &&
               sizeof IVW_PACKET + 64 <= ACCU_probe_packet_BYTES, "Indexed victim sampler placement");

static unsigned ivw_guard(unsigned i)
{
    return 0x940dca37u + i * 0x01234567u;
}

static unsigned ivw_sp_guard(unsigned i)
{
    return 0x6fcc05b1u ^ (i * 0x04030201u);
}

struct ivw_predecessor {
    unsigned address, value, gap;
};

static void ivw_set_word(uint32_t *instruction, uint32_t word)
{
    instruction[0] = (instruction[0] & 0xffff0000u) | (word >> 16);
    instruction[1] = (instruction[1] & 0xffff0000u) | (word & 0xffffu);
}

static void ivw_install(const struct ivw_row *r, unsigned bytes, const struct ivw_predecessor *pre)
{
    enum { NONE, INDEX, HIT_WB, POST_SW_OP, FOLLOW_LW, FOLLOW_USE, FOLLOW_ALU };
    uint32_t image[IVW_CODE_BYTES / 4];
    memcpy(image, accu_ivw_image, bytes);
    uint32_t *const issue = image + (accu_ivw_issue - accu_ivw_image);
    const uint32_t *const record = image + (accu_ivw_record - accu_ivw_image);
    uint32_t *close = issue + 1;
    const unsigned post_slot = accu_ivw_post - accu_ivw_image;
    if (pre) {
        ivw_set_word(image + (accu_ivw_post_address - accu_ivw_image), pre->address);
        ivw_set_word(image + (accu_ivw_post_value - accu_ivw_image), pre->value);
        if (r->post)
            image[post_slot - pre->gap] = accu_ivw_ops[POST_SW_OP];
    } else {
        image[post_slot] = accu_ivw_ops[r->post ? POST_SW_OP : NONE];
    }
    *issue = accu_ivw_ops[r->op == IVW_INDEX ? INDEX : r->op == IVW_HIT ? HIT_WB : NONE];
    if (r->tail != IVW_ISSUE) {
        uint32_t *const follower = issue + 1 + (pre ? 0 : r->gap);
        follower[0] = accu_ivw_ops[r->tail == IVW_MI ? FOLLOW_LW : FOLLOW_ALU];
        follower[1] = accu_ivw_ops[FOLLOW_USE];
        close = follower + 2;
    }
    if (close < image + (accu_ivw_close - accu_ivw_image)) {
        memcpy(close, accu_ivw_close, 7 * sizeof *close);
        close[7] = 0x10000000u | ((record - (close + 8)) & 0xffffu);
        close[8] = 0;
    }
    accu_install_code(IVW_CODE_PTR, image, bytes);
}

#include "sysad_indexed_writeback_grade.h"

static void ivw_acquire(unsigned origin, struct ivw_row *r)
{
    volatile uint32_t *const ram = word(SRV_VICTIM_BUS) - IVW_GUARD_WORDS;
    for (unsigned i = 0; i < IVW_BACK_WORDS; ++i)
        ram[i] = i >= 4 && i < 8 ? IVW_SEED + i - 4 : ivw_guard(i);

    IVW_LIVE = (struct ivw_live){.origin = origin, .phase = r->phase, .dirty = r->dirty,
        .prime = r->own ? SRV_VICTIM_OWN : SRV_VICTIM_PEER};
    ((void (*)(struct ivw_live *))IVW_CODE_PTR)(&IVW_LIVE);
    r->trace = IVW_LIVE;
    for (unsigned i = 0; i < IVW_LINE_WORDS; ++i)
        r->words[i] = ram[IVW_GUARD_WORDS + i];
    for (unsigned i = 0; i < IVW_BACK_WORDS; ++i)
        if ((i < 4 || i >= 8) && ram[i] != ivw_guard(i))
            r->flags |= BAD_WORD;
    if (!srw_aperture(origin, r->phase, r->trace.stamps, r->trace.bank))
        r->flags |= BAD_OPEN;
}

static void ivw_visit(struct ivw_packet *p, struct ivw_row *r)
{
    volatile uint32_t *const sink = word(DMEM) - 2;
    if (p->post_test)
        for (unsigned i = 0; i < IVW_SP_WORDS; ++i)
            sink[i] = ivw_sp_guard(i);
    ivw_acquire(p->origin, r);
    if (p->post_test) {
        r->sp_word = sink[2];
        for (unsigned i = 0; i < IVW_SP_WORDS; ++i)
            if (i != 2 && sink[i] != ivw_sp_guard(i))
                r->flags |= BAD_WORD;
    }
    r->flags |= ivw_functional(p->post_test, r);
    p->flags |= r->flags;
}

static unsigned ivw_groups(bool post, bool compact)
{
    const unsigned arms = post ? 6 : 5;
    const unsigned compact_gaps = post ? sizeof ivw_post_gaps[0] : sizeof ivw_compact_gaps[0];
    return arms * (compact ? 1 + 2 * compact_gaps : IVW_FULL_TAILS);
}

static struct ivw_row ivw_plan(unsigned group, bool own, bool post_test, bool compact)
{
    const unsigned arms = post_test ? 6 : 5;
    const unsigned tail = group / arms;
    const unsigned i = group % arms;
    const unsigned op = post_test ? (i % 3 ? IVW_INDEX : IVW_NOP) :
                                   i >= 3 ? IVW_HIT : i ? IVW_INDEX : IVW_NOP;
    struct ivw_row r = {.own = own, .op = op, .dirty = post_test ? i % 3 == 2 : i == 2 || i == 4,
        .post = post_test && i >= 3, .tail = tail ? IVW_ALU + (tail - 1) % 2 : IVW_ISSUE};
    if (tail) {
        const unsigned gap = (tail - 1) / 2;
        r.gap = compact ? (post_test ? ivw_post_gaps[own][gap] : ivw_compact_gaps[own][gap]) :
                          gap > IVW_DENSE_LAST ? IVW_LAST_GAP : gap;
    }
    return r;
}

static void ivw_restore(void)
{
    const struct ivw_packet *const p = &IVW_PACKET;
    volatile uint32_t *const ram = word(SRV_VICTIM_BUS) - IVW_GUARD_WORDS;
    const uint32_t address = SRV_VICTIM;
    __asm__ volatile("cache 0x11,0(%0)" :: "r"(address) : "memory");
    for (unsigned i = 0; i < IVW_BACK_WORDS; ++i)
        ram[i] = p->saved_ram[i];
    *word(SRV_VICTIM_PEER) = p->saved_peer;
    if (p->post_test)
        for (unsigned i = 0; i < IVW_SP_WORDS; ++i)
            (word(DMEM) - 2)[i] = p->saved_sp[i];
    accu_probe_restore_video();
}

static void ivw_finish(struct accu_result *result)
{
    struct ivw_packet *const p = &IVW_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->prepared) {
        for (unsigned i = 0; i < IVW_BACK_WORDS; ++i)
            if ((word(SRV_VICTIM_BUS) - IVW_GUARD_WORDS)[i] != p->saved_ram[i])
                p->flags |= BAD_RESTORE;
        if (*word(SRV_VICTIM_PEER) != p->saved_peer)
            p->flags |= BAD_RESTORE;
        if (p->post_test)
            for (unsigned i = 0; i < IVW_SP_WORDS; ++i)
                if ((word(DMEM) - 2)[i] != p->saved_sp[i])
                    p->flags |= BAD_RESTORE;
        for (unsigned i = 0; i < 14; ++i)
            if (i != 4 && vi[i] != p->saved_vi[i])
                p->flags |= BAD_RESTORE;
    }
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            ivw_score(result, p);
    }
    accu_probe_capture(p->post_test ? IVW_POST_ID : IVW_ID, p,
                       offsetof(struct ivw_packet, rows) + p->count * sizeof p->rows[0]);
}

static void ivw_run(struct accu_result *result, bool post_test)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_expansion_workspace((SRV_VICTIM & 0x1fffffffu) - 16, 48) ||
        !accu_expansion_workspace(SRV_VICTIM_PEER & 0x1fffffffu, 4)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    const unsigned profile = accu_test_argument();
    const bool compact = !profile, reverse = profile == 2 || profile == 4;
    const unsigned histories = compact ? 2 : 1;
    const unsigned groups = ivw_groups(post_test, compact);
    const unsigned bytes = 4 * (accu_ivw_end - accu_ivw_image);
    struct ivw_packet *const p = &IVW_PACKET;
    *p = (struct ivw_packet){.magic = IVW_MAGIC, .version = 1, .stride = sizeof p->rows[0],
        .profile = profile, .post_test = post_test, .expected = histories * groups * PHASES,
        .elapsed = TICKS_READ(), .code = IVW_CODE, .open = IVW_CODE + IVW_OPEN_OFF,
        .issue = IVW_CODE + 4 * (accu_ivw_issue - accu_ivw_image)};
    accu_after_cleanup(ivw_finish);
    if (bytes > IVW_CODE_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_NTSC_REFRESH || accu_refresh_devices_busy() ||
        !(*word(SP_STATUS_ADDR) & SP_STATUS_HALTED)) {
        p->flags = BAD_SETUP;
        return;
    }

    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    data_cache_hit_writeback_invalidate((void *)(SRV_VICTIM - 16), 48);
    data_cache_hit_writeback_invalidate((void *)(SRV_VICTIM_PEER & 0x9ffffff0u), 16);
    for (unsigned i = 0; i < IVW_BACK_WORDS; ++i)
        p->saved_ram[i] = (word(SRV_VICTIM_BUS) - IVW_GUARD_WORDS)[i];
    p->saved_peer = *word(SRV_VICTIM_PEER);
    if (post_test)
        for (unsigned i = 0; i < IVW_SP_WORDS; ++i)
            p->saved_sp[i] = (word(DMEM) - 2)[i];
    accu_probe_save_video();
    accu_on_cleanup(ivw_restore);
    p->prepared = 1;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    *word(SRV_VICTIM_PEER) = IVW_PEER_SEED;
    p->pending = *mi_pending;
    p->sp_status = *word(SP_STATUS_ADDR);

    for (unsigned h = 0; h < histories; ++h) {
        const bool own = compact ? h != 0 : profile >= 3;
        for (unsigned g = 0; g < groups; ++g) {
            const struct ivw_row plan = ivw_plan(ordered(g, groups, reverse), own, post_test, compact);
            ivw_install(&plan, bytes, NULL);
            for (unsigned i = 0; i < PHASES; ++i) {
                struct ivw_row *const r = &p->rows[p->count++];
                *r = plan;
                r->phase = ordered(i, PHASES, reverse);
                ivw_visit(p, r);
            }
        }
    }
    if (vi[0] || vi[9] || (*ri & ~RI_BANK) != RI_NTSC_REFRESH ||
        *mi_pending != p->pending || *word(SP_STATUS_ADDR) != p->sp_status ||
        *word(SRV_VICTIM_PEER) != IVW_PEER_SEED)
        p->flags |= BAD_SETUP;
}

static void ivw_single(struct accu_result *result) { ivw_run(result, false); }
static void ivw_posted(struct accu_result *result) { ivw_run(result, true); }

static const struct accu_parameter_range ivw_ranges[] = {
    {1, 2, 1, "IVW1 sibling-row sweep in reciprocal orders"},
    {3, 4, 1, "IVW1 victim-row sweep in reciprocal orders"},
};
static const struct accu_parameters ivw_parameters = {
    .ranges = ivw_ranges, .range_count = sizeof ivw_ranges / sizeof *ivw_ranges,
};
const struct accu_test_meta accu_meta_4101 = {.parameters = &ivw_parameters};
const struct accu_test_meta accu_meta_4102 = {.parameters = &ivw_parameters};
