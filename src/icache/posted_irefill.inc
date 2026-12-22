#include "posted_irefill_layout.h"

enum {
    PWI_ID = 2466, PWI_MAGIC = 0x50574931, /* PWI1 */
    PWI_LENGTHS = 3, PWI_DATA_STATES = 3, PWI_I_STATES = 2,
    PWI_ARMS = PWI_LENGTHS * PWI_DATA_STATES * PWI_I_STATES * HALVES,
    PWI_ROWS = VISITS * PWI_ARMS,
    PWI_GUARD = 0x6a4eb801, PWI_STACK0 = 0x1559bc10, PWI_STACK1 = 0x7c340e29,
};
enum { PWI_HIT, PWI_CLEAN, PWI_DIRTY };

struct pwi_live {
    uint32_t stamps[6], slot, link, stack[2], pre[PWI_TAGS], post[PWI_TAGS];
    uint32_t taglo, taghi, edge_lo, edge_hi, anchored, done, old_data, old_victim;
};

struct pwi_row {
    uint32_t visit, words, data, next, half, flags, cycles, ri_before, ri_after;
    uint32_t sink[4], settled_data, settled_victim;
    struct pwi_live time;
};

struct pwi_packet {
    uint32_t magic, version, count, complete, flags, stride, elapsed;
    uint32_t stores, jal, landing, close, stack, demand, victim, sink;
    uint32_t control, hstart, vstart, devices_before, devices_after;
    struct pwi_row rows[PWI_ROWS];
};

#define PWI_WORK (*(struct pwi_live *)(void *)ACCU_SCRATCH(count_target_live))
#define PWI_PACKET (*(struct pwi_packet *)(void *)ACCU_SCRATCH(probe_packet))
#define PWI_CODE __attribute__((section(".text.accu64.after_scopes.final.5.posted_irefill")))

extern const uint32_t accu_pwi_runner[], accu_pwi_runner_end[], accu_pwi_slots[], accu_pwi_stores[], accu_pwi_body[];

_Static_assert(sizeof(struct pwi_live) == PWI_TRACE_BYTES &&
               offsetof(struct pwi_live, slot) == PWI_SLOT && offsetof(struct pwi_live, pre) == PWI_PRE_TAGS &&
               offsetof(struct pwi_live, post) == PWI_POST_TAGS && offsetof(struct pwi_live, old_victim) == PWI_OLD_VICTIM &&
               sizeof(struct pwi_row) == 188 && offsetof(struct pwi_packet, rows) == 80 &&
               sizeof PWI_PACKET <= ACCU_probe_packet_BYTES, "PWI live trace and raw layout");
_Static_assert(CTR_LIVE + PWI_TRACE_BYTES <= PWI_STACK &&
               (PWI_DATA & 0x1fff) == (PWI_VICTIM & 0x1fff) &&
               (PWI_DATA & 0x1fff) < (CTR_LIVE & 0x1fff) &&
               (PWI_SINK & 0x1fff) < (CTR_LIVE & 0x1fff) &&
               (PWI_DATA & 0x1fff) + 32 < (PWI_SINK & 0x1fff) &&
               CTS_ALIAS + 64 < CTS_SHAM && (CTR_TARGET & 0x3fff) + PWI_BODY_BYTES < (CTS_SHAM & 0x3fff) &&
               (CTS_SHAM & 0x3fff) + 64 < (CTR_RUNNER & 0x3fff), "PWI disjoint code and data indices");

static void pwi_install(unsigned bytes, unsigned words)
{
    uint32_t image[CTR_RUNNER_BYTES / sizeof(uint32_t)];
    memcpy(image, accu_pwi_runner, bytes);
    uint32_t *const slots = image + (accu_pwi_slots - accu_pwi_runner);
    for (unsigned i = 0; i < 4; ++i)
        if (words == 4 || (words == 2 && (i == 0 || i == 3)))
            slots[i] = accu_pwi_stores[i];
    accu_install_code((void *)CTR_RUNNER, image, bytes);
}

static void pwi_seed(uint32_t addr, uint32_t seed)
{
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)((addr & ~0x20000000u) - 16), 48);
    volatile uint32_t *const u = (void *)(uintptr_t)(addr | 0x20000000u);
    for (int i = -4; i < 8; ++i)
        u[i] = seed + i;
}

/* Check the word through the backing store. A fast redirect into the instruction
 * line would be misleading if the preceding write had never arrived. */
static bool pwi_backing(uint32_t addr, uint32_t seed, unsigned mask, uint32_t marker)
{
    const volatile uint32_t *const u = (const void *)(uintptr_t)(addr | 0x20000000u);
    bool ok = true;
    for (int i = -4; i < 8; ++i) {
        const bool written = i >= 0 && i < 4 && (mask & (1u << i));
        ok &= u[i] == (written ? marker : seed + i);
    }
    return ok;
}

static uint32_t pwi_check(struct pwi_row *r)
{
    const struct pwi_live *const s = &r->time;
    uint32_t flags = 0;
    const unsigned after[] = {CTR_RUNNER + CTR_JUMP_PRE_OFF, CTR_RUNNER + (PWI_JAL_OFF & ~31),
                              CTR_TARGET, CTR_TARGET + 32, CTR_TARGET + 64, PWI_STACK, PWI_DATA};
    unsigned before[PWI_TAGS];
    memcpy(before, after, sizeof before);
    if (r->next)
        before[3] = CTS_ALIAS + 32;

    if (r->data != PWI_HIT)
        before[6] = PWI_VICTIM;
    for (unsigned i = 0; i < PWI_TAGS; ++i) {
        const unsigned valid = i < 5 ? 0x80 : 0xc0;
        if (!tagged(s->pre[i], before[i], valid) || !tagged(s->post[i], after[i], valid))
            flags |= BAD_TAG;
    }

    const uint32_t victim = r->data == PWI_DIRTY ? PWI_DIRTY_WORD : PWI_GUARD + 0x100;
    const unsigned mask = r->words == 4 ? 15 : r->words == 2 ? 9 : 0;
    if (!s->done || s->link != CTR_RUNNER + PWI_JAL_OFF + 8 ||
        s->stack[0] != PWI_STACK0 || s->stack[1] != PWI_STACK1 || s->old_data != PWI_GUARD ||
        s->old_victim != victim || !pwi_backing(PWI_DATA, PWI_GUARD, 1, PWI_VALUE) ||
        !pwi_backing(PWI_VICTIM, PWI_GUARD + 0x100, r->data == PWI_DIRTY, PWI_DIRTY_WORD) ||
        !pwi_backing(PWI_SINK, PWI_GUARD + 0x200, mask, PWI_VALUE) ||
        s->slot - s->stamps[2] > s->stamps[3] - s->stamps[2] || s->stamps[3] - s->stamps[2] > 512)
        flags |= BAD_SAMPLE;

    if (s->stamps[1] - s->stamps[0] != 1 + r->half || !accu_count_phase_cycles(s->stamps, &r->cycles))
        flags |= BAD_PHASE;
    const uint32_t age = s->stamps[2] - s->edge_hi;
    if (!s->anchored || !(s->edge_hi - s->edge_lo) || s->edge_hi - s->edge_lo >= 64 ||
        age < CTR_ANCHOR_AGE || age >= CTR_ANCHOR_AGE + 32 || !(r->ri_before & RI_ENABLE) ||
        (r->ri_after & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        ((r->ri_before ^ r->ri_after) & ~RI_BANK))
        flags |= BAD_REFRESH;
    return flags;
}

static void pwi_capture(struct accu_result *result)
{
    (void)result;
    struct pwi_packet *const p = &PWI_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(PWI_ID, p, offsetof(struct pwi_packet, rows) + p->complete * sizeof(struct pwi_row));
}

static const struct pwi_row *pwi_cell(const struct pwi_packet *p, unsigned visit, unsigned length,
                                      unsigned half, unsigned data, unsigned next)
{
    const unsigned cell = ((length * HALVES + half) * PWI_DATA_STATES + data) * PWI_I_STATES + next;
    return &p->rows[visit * PWI_ARMS + (visit ? PWI_ARMS - 1 - cell : cell)];
}

static void pwi_score(struct accu_result *result, struct pwi_packet *p)
{
    /* The 14-clock hot control follows the fixed instruction path and
       half-rate Count (UM §§4.2, 6.3.3). Memory costs come from the console. */
    static const uint8_t whole[PWI_DATA_STATES][PWI_LENGTHS][PWI_I_STATES][2] = {
        {{{14, 14}, {64, 65}}, {{14, 14}, {93, 94}}, {{14, 14}, {126, 127}}},
        {{{58, 59}, {109, 110}}, {{87, 88}, {138, 139}}, {{120, 121}, {171, 172}}},
        {{{58, 59}, {109, 110}}, {{87, 88}, {138, 139}}, {{120, 121}, {171, 172}}},
    };
    static const uint8_t hit_refill[PWI_LENGTHS][2] = {{50, 51}, {79, 80}, {112, 113}};
    static const uint8_t hit_interaction[PWI_LENGTHS][2] = {{0, 0}, {28, 30}, {61, 63}};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct pwi_row *const r = &p->rows[i];

        const uint8_t *const bounds = whole[r->data][r->words / 2][r->next];
        accu_timing_check(result, r->time.slot - r->time.stamps[2], 4, 4);
        accu_timing_check(result, r->cycles, bounds[0], bounds[1]);
    }

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned half = 0; half < HALVES; ++half)
            for (unsigned data = 0; data < PWI_DATA_STATES; ++data)
                for (unsigned length = 0; length < PWI_LENGTHS; ++length) {
                    const struct pwi_row *const arms[] = {
                        pwi_cell(p, visit, 0, half, data, 0), pwi_cell(p, visit, 0, half, data, 1),
                        pwi_cell(p, visit, length, half, data, 0), pwi_cell(p, visit, length, half, data, 1),
                    };
                    uint32_t youngest = 0, oldest = UINT32_MAX;
                    for (unsigned arm = 0; arm < 4; ++arm) {
                        const struct pwi_live *const s = &arms[arm]->time;
                        const uint32_t lo = s->stamps[2] - s->edge_hi, hi = s->stamps[2] - s->edge_lo;
                        if (lo > youngest)
                            youngest = lo;
                        if (hi < oldest)
                            oldest = hi;
                    }
                    if (youngest > oldest) {
                        p->flags |= BAD_PHASE;
                        continue;
                    }
                    const int refill = (int)arms[3]->cycles - (int)arms[2]->cycles;
                    const int interaction = refill - ((int)arms[1]->cycles - (int)arms[0]->cycles);
                    accu_timing_check(result, refill, data == PWI_HIT ? hit_refill[length][0] : 50,
                                      data == PWI_HIT ? hit_refill[length][1] : 52);
                    accu_timing_check(result, interaction, data == PWI_HIT ? hit_interaction[length][0] : -2,
                                      data == PWI_HIT ? hit_interaction[length][1] : 2);
                }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void PWI_CODE posted_irefill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct pwi_packet *const p = &PWI_PACKET;
    *p = (struct pwi_packet){
        .magic = PWI_MAGIC, .version = 1, .count = PWI_ROWS, .stride = sizeof(struct pwi_row),
        .elapsed = TICKS_READ(), .stores = CTR_RUNNER + CTR_JUMP_PRE_OFF + 32, .jal = CTR_RUNNER + PWI_JAL_OFF,
        .landing = CTR_TARGET + 16, .close = CTR_TARGET + 36, .stack = PWI_STACK,
        .demand = PWI_DATA, .victim = PWI_VICTIM, .sink = PWI_SINK,
    };

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(pwi_capture);
    const bool quiet = accu_probe_quiet_ntsc_video();
    p->control = vi[0];
    p->hstart = vi[9];
    p->vstart = vi[10];
    p->devices_before = accu_refresh_devices_busy();

    const unsigned bytes = 4 * (accu_pwi_runner_end - accu_pwi_runner);
    if (!quiet || p->control || p->hstart || p->vstart != EMPTY_VSTART || bytes > CTR_RUNNER_BYTES ||
        p->devices_before || !(*ri & RI_ENABLE)) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }
    static const uint32_t inert[16] = {0};
    accu_install_code((void *)CTR_TARGET, accu_pwi_body, PWI_BODY_BYTES);
    accu_install_code((void *)CTS_ALIAS, inert, sizeof inert);
    accu_install_code((void *)CTS_SHAM, inert, sizeof inert);

    unsigned previous = UINT32_MAX;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < PWI_ARMS; ++i) {
            const unsigned cell = visit ? PWI_ARMS - 1 - i : i;
            const unsigned next = cell % PWI_I_STATES;
            const unsigned data = cell / PWI_I_STATES % PWI_DATA_STATES;
            const unsigned half = cell / (PWI_I_STATES * PWI_DATA_STATES) % HALVES;
            const unsigned words = 2 * (cell / (PWI_I_STATES * PWI_DATA_STATES * HALVES));
            if (words != previous) {
                pwi_install(bytes, words);
                previous = words;
            }
            pwi_seed(PWI_DATA, PWI_GUARD);
            pwi_seed(PWI_VICTIM, PWI_GUARD + 0x100);
            pwi_seed(PWI_SINK, PWI_GUARD + 0x200);
            volatile uint32_t *const stack = (void *)PWI_STACK;
            stack[0] = PWI_STACK0;
            stack[1] = PWI_STACK1;
            memset(&PWI_WORK, 0, sizeof PWI_WORK);
            struct pwi_row *const r = &p->rows[p->complete++];
            *r = (struct pwi_row){.visit = visit, .words = words, .next = next, .data = data, .half = half};
            r->ri_before = *ri;
            ((void (*)(struct pwi_live *, uint32_t, uint32_t, uint32_t))CTR_RUNNER)(
                &PWI_WORK, data == PWI_HIT ? PWI_DATA : PWI_VICTIM,
                (next ? CTS_ALIAS : CTS_SHAM) + 32, half + 2 * (data == PWI_DIRTY));
            r->ri_after = *ri;
            r->time = PWI_WORK;
            const volatile uint32_t *const sink = (void *)PWI_SINK;
            for (unsigned j = 0; j < 4; ++j)
                r->sink[j] = sink[j];
            r->settled_data = *(volatile uint32_t *)(PWI_DATA | 0x20000000u);
            r->settled_victim = *(volatile uint32_t *)(PWI_VICTIM | 0x20000000u);
            r->flags = pwi_check(r);
            p->flags |= r->flags;
        }

    p->devices_after = accu_refresh_devices_busy();
    if (p->devices_after || vi[0] != p->control || vi[9] != p->hstart || vi[10] != p->vstart)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        pwi_score(result, p);
}

#undef PWI_CODE
