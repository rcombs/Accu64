#include "ifetch_sp_guard_layout.h"

enum {
    SGR_MAGIC = 0x53475231, /* SGR1 */
    SGR_FORWARD = 0x118, SGR_REVERSE = 0x119,
    SGR_AUTOMATIC = 1, SGR_SPACED = 2, SGR_COLD_LINE = 4, SGR_ARMS = 8,
    SGR_ROWS = SCR_PHASES * SGR_ARMS,
    SGR_BAD_FIRST = 0x20000, SGR_BAD_SECOND = 0x40000,
};

struct sgr_taps {
    uint32_t word, cold, open[3], sw_open, sw_close, early_close, space_open, space_close;
    uint32_t first, second_open, second_close, second;
    uint32_t edge[2], enabled, poll_open, poll_last;
};

struct sgr_row {
    struct spa_visit visit;
    struct sgr_taps taps;
    uint32_t mode, cause[2], mi[2], guard_flags;
};

struct sgr_packet {
    struct spa_header header;
    uint32_t code, store_pc, next_pc, spaced_pc;
    struct spa_clock clock;
    struct sgr_row rows[SGR_ROWS];
};

#define SGR_PACKET (*(struct sgr_packet *)ACCU_SCRATCH(probe_packet))
#define SGR_FIT (*(struct local_fit *)(&SGR_PACKET + 1))
extern const uint32_t sgr_image[], sgr_image_end[], sgr_arm_store[], sgr_store[], sgr_next[], sgr_spaced[];

_Static_assert(SGR_CODE == ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + SGR_CODE_OFFSET &&
               SGR_CODE_OFFSET + SGR_CODE_BYTES <= ACCU_probe_packet_BYTES - 64 &&
               sizeof SGR_PACKET + sizeof SGR_FIT <= SGR_CODE_OFFSET &&
               sizeof(struct sgr_taps) == SGR_TAP_BYTES &&
               offsetof(struct sgr_taps, first) == SGR_FIRST_WORD &&
               offsetof(struct sgr_row, mode) == sizeof(struct spa_visit) + SGR_TAP_BYTES &&
               offsetof(struct sgr_packet, clock) == 80,
               "SGR1 fixed sampler and wire layout");

static void sgr_stage(unsigned mode, unsigned bytes)
{
    uint32_t code[SGR_CODE_BYTES / sizeof(uint32_t)];
    memcpy(code, sgr_image, bytes);
    if (mode & SGR_AUTOMATIC) {
        code[sgr_arm_store - sgr_image] = 0;
        code[sgr_store - sgr_image] = 0;
    }
    if (mode & SGR_SPACED) {
        code[sgr_spaced - sgr_image] = code[sgr_next - sgr_image];
        code[sgr_next - sgr_image] = 0;
    }
    accu_install_code((void *)SGR_CODE, code, bytes);
}

static unsigned sgr_arm(struct sgr_row *row, const struct spa_clock *g)
{
    struct spa_visit *const r = &row->visit;
    struct sgr_taps *const taps = &row->taps;
    if (!refresh_pause_video_safe())
        return SPA_BAD_GUARD;

    taps->word = g->ri | RI_BANK;
    taps->cold = !!(row->mode & SGR_COLD_LINE);
    const bool ran = ((unsigned (*)(struct sgr_taps *, volatile uint32_t *, uint32_t, unsigned))SGR_CODE)
        (taps, &spa_armed, g->origin, r->phase);
    r->guard = (struct refresh_pause){taps->edge[0], taps->edge[1], taps->sw_open, taps->sw_close};
    if (!ran || taps->enabled != taps->word || taps->sw_open - taps->edge[0] >= 512 ||
        taps->sw_close - taps->edge[0] > 600 || taps->second_open - taps->sw_close < SGR_SECOND_AGE ||
        taps->second_close - taps->edge[0] > 600)
        return SPA_BAD_GUARD;

    const unsigned half = taps->open[1] - taps->open[0] - 1;
    if (half > 1 || taps->open[2] - taps->open[0] != 4 ||
        2 * ((taps->open[2] - g->origin) % 3) + half != r->phase)
        return SCR_BAD_PHASE;

    const uint32_t expected = taps->word & ~(r->automatic ? 0 : RI_ENABLE);
    const uint32_t first_close = row->mode & SGR_SPACED ? taps->space_close : taps->early_close;
    const uint32_t first_open = row->mode & SGR_SPACED ? taps->space_open : taps->sw_close;
    if (first_close - first_open >= taps->second_open - first_open)
        return SPA_BAD_GUARD;
    r->ri_before = taps->second;
    return (taps->first != expected ? SGR_BAD_FIRST : 0) |
           (taps->second != expected ? SGR_BAD_SECOND : 0);
}

static void sgr_measure(struct sgr_row *row, const struct spa_clock *g, const struct spa_launch *plan)
{
    struct spa_visit *const r = &row->visit;
    const uint32_t guard_time = plan->target - TICKS_FROM_US(500);
    r->target = plan->target;
    r->line = plan->line;
    r->planned[0] = plan->lower;
    r->planned[1] = plan->upper;
    while ((int32_t)(TICKS_READ() - guard_time) < 0) {}
    SCR_LIVE.sample.done = 0;
    row->cause[0] = C0_CAUSE();
    row->mi[0] = refresh_read(0xa4300008u);
    const uint32_t sp = *cbi_sp_status, pi = *PI_STATUS;
    r->flags = !cbi_halted(sp) || (pi & 15) || accu_refresh_devices_busy() ?
               STROBE_CONTEXT_BAD : sgr_arm(row, g);
    row->guard_flags = r->flags;
    if (!(r->flags & ~SGR_BAD_FIRST)) {
        spa_launch_guarded(r, g, plan, SCR_IMEM);
    }
    if (!r->resume_hi) {
        r->resume_lo = TICKS_READ();
        spa_resume();
        r->resume_hi = TICKS_READ();
        r->ri_restored = refresh_read(0xa4700010u);
    }
    row->cause[1] = C0_CAUSE();
    row->mi[1] = refresh_read(0xa4300008u);
    if (((r->ri_restored ^ g->ri) & ~RI_BANK) || spa_armed)
        r->flags |= SCR_BAD_RESTORE;
    if (sp != *cbi_sp_status || pi != *PI_STATUS || ((row->cause[0] ^ row->cause[1]) & ~0x400u) ||
        ((row->mi[0] ^ row->mi[1]) & ~8u) || accu_refresh_devices_busy())
        r->flags |= STROBE_CONTEXT_BAD;
}

static void sgr_capture(struct accu_result *result)
{
    struct sgr_packet *const p = &SGR_PACKET;
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct sgr_packet, rows) + p->clock.visits * sizeof p->rows[0]);
}

static void sgr_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct sgr_packet *const p = &SGR_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SGR_MAGIC, .version = 1, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, sgr_capture))
        return;

    const unsigned bytes = (sgr_image_end - sgr_image) * sizeof(uint32_t);
    if (bytes > SGR_CODE_BYTES) {
        p->header.flags = SCR_BAD_CODE;
        return;
    }
    p->code = SGR_CODE;
    p->store_pc = SGR_CODE + (sgr_store - sgr_image) * sizeof(uint32_t);
    p->next_pc = SGR_CODE + (sgr_next - sgr_image) * sizeof(uint32_t);
    p->spaced_pc = SGR_CODE + (sgr_spaced - sgr_image) * sizeof(uint32_t);
    volatile uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        imem[i] = spa_body[i];

    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &SGR_FIT, &saved, 0x7ff)) {
        p->header.flags |= g->flags;
        return;
    }
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&SGR_FIT, spa_line(g, TICKS_READ(), rate));
    for (unsigned i = 0; i < SGR_ROWS; ++i) {
        const unsigned order = profile == SGR_REVERSE ? SGR_ROWS - 1 - i : i;
        struct sgr_row *const row = &p->rows[g->visits++];
        struct spa_visit *const r = &row->visit;
        row->mode = order % SGR_ARMS;
        r->phase = order / SGR_ARMS;
        r->automatic = !!(row->mode & SGR_AUTOMATIC);
        r->slot = SPA_SLOTS + r->phase;
        sgr_stage(row->mode, bytes);
        for (unsigned j = 0; j < 2; ++j)
            if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                r->flags |= SPA_BAD_WITNESS;
        if (!r->flags) {
            struct spa_launch plan;
            if (spa_schedule(&plan, g, r, &edge, rate, SPM_QUIET_AGE))
                sgr_measure(row, g, &plan);
            else
                r->flags |= SCR_BAD_PHASE;
        }
        if (!(r->flags & SCR_BAD_RESTORE) && r->resume_hi) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                if (!spa_witness(&edge, g, &r->witness[j], SPA_WITNESSES * i + j, rate))
                    r->flags |= SPA_BAD_WITNESS;
            if (!(r->flags & ~SGR_BAD_FIRST))
                spa_grade(r, g, &edge, rate);
            if (!r->automatic)
                while (TICKS_READ() - r->resume_hi < TICKS_FROM_MS(45)) {}
        }
        g->flags |= r->flags;
        if (r->flags & (SCR_BAD_RESTORE | SPA_BAD_WITNESS))
            break;
    }
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (imem[i] != spa_body[i])
            g->flags |= SCR_BAD_CODE;
    p->header.flags |= g->flags;
    refresh_vi_restore_horizontal(&saved);
}
