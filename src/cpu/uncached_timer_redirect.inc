#include "uncached_timer_redirect_layout.h"

enum {
    TRD_HOT_HOT_ID = 4181, TRD_HOT_SP_ID = 4182, TRD_SP_HOT_ID = 4183,
    TRD_SP_SP_ID = 4184, TRD_DRAM_HOT_ID = 4185,
    TRD_HOT_HOT = 0, TRD_HOT_SP, TRD_SP_HOT, TRD_SP_SP, TRD_DRAM_HOT,
    TRD_MAGIC = 0x54524431, /* TRD1 */
    TRD_MARK_MASK = (1 << UTRD_MARKERS) - 1, TRD_BD = 0x80000000u,
    TRD_VI_PENDING = 8,
};

static const uint8_t redirect_first[] = {3, 3, 103, 103, 116};
static const uint8_t redirect_compact[] = {6, 10, 8, 14, 8};
static const uint8_t imem_first[] = {60, 59, 61};
static const uint8_t dram_first[] = {67, 69, 68};
static const uint8_t hot_imem_slot[] = {40, 41, 40};
static const uint8_t hot_imem_first_marker[] = {69, 71, 70};
static const uint8_t hot_imem_slot_entry[] = {45, 46, 45};
static const uint8_t hot_imem_target_entry[] = {74, 76, 75};
static const uint8_t hot_imem_total[] = {191, 193, 192};

static unsigned redirect_source_first(unsigned route, unsigned phase)
{
    return (route == TRD_DRAM_HOT ? dram_first : imem_first)[phase % 3];
}

static unsigned redirect_period(unsigned route)
{
    return route == TRD_DRAM_HOT ? 33 : 30;
}

static unsigned compare_at_or_after(unsigned clock, unsigned phase)
{
    return (clock + (phase & 1) + 1) / 2;
}

static unsigned redirect_last(unsigned route, unsigned phase)
{
    switch (route) {
    case TRD_HOT_HOT: return 8;
    case TRD_HOT_SP: return 65;
    case TRD_SP_SP: return 220;
    default:
        /* The seventh clock resumes at the launcher, outside the marked body. */
        return compare_at_or_after(redirect_source_first(route, phase) +
                                   UTRD_BODY_WORDS * redirect_period(route) + 7, phase) - 1;
    }
}

static unsigned redirect_visits(unsigned route, unsigned phase, unsigned profile)
{
    return profile ? redirect_last(route, phase) - redirect_first[route] + 1 :
                     redirect_compact[route];
}

static unsigned redirect_ticks(unsigned route, unsigned phase, unsigned profile, unsigned visit)
{
    if (profile || route == TRD_HOT_HOT)
        return redirect_first[route] + visit;
    if (route == TRD_HOT_SP) {
        if (visit < 4)
            return 4 + visit;
        const unsigned cut = (visit - 4) / 2;
        const unsigned marker = cut ? hot_imem_first_marker[phase % 3] + 30 * (cut - 1) :
                                      hot_imem_slot[phase % 3];
        return compare_at_or_after(marker, phase) - 1 + (visit & 1);
    }
    const unsigned period = redirect_period(route);
    const unsigned jump = redirect_source_first(route, phase) + UTRD_BODY_WORDS * period;
    if (visit < 4)
        return compare_at_or_after(jump - (2 - visit / 2) * period, phase) - 1 + (visit & 1);
    if (visit < 8)
        return compare_at_or_after(jump, phase) + visit - 5;
    return compare_at_or_after(jump + (1 + (visit - 8) / 2) * period, phase) - 1 + (visit & 1);
}

static unsigned redirect_timing(unsigned route, const struct row *r)
{
    const unsigned phase = r->phase % 3;
    const unsigned first = redirect_source_first(route, r->phase);
    if (r->masked) {
        const unsigned total[] = {19, hot_imem_total[phase], first + 248, first + 422, first + 272};
        return r->exit_clocks == total[route] ? 0 : BAD_CONTROL_CLOCK;
    }

    /* Match is in CPU clocks from the open tap. Its half-clock in Count
       units is fixed by the packet's independently checked DPC phase. */
    const unsigned match = 2 * r->ticks - (r->phase & 1);
    unsigned retired, entry;
    bool bd;
    if (route == TRD_HOT_HOT || (route == TRD_HOT_SP && match < 11)) {
        retired = match - (match < 11 ? 2 : 3);
        entry = match + 6;
        bd = match == 11;
    } else if (route == TRD_HOT_SP) {
        const unsigned slot = hot_imem_slot[phase];
        bd = match < slot;
        if (bd) {
            retired = UTRD_BODY_WORDS;
            entry = hot_imem_slot_entry[phase];
        } else {
            const unsigned marker = hot_imem_first_marker[phase];
            const unsigned target_words = match < marker ? 0 : 1 + (match - marker) / 30;
            retired = UTRD_BODY_WORDS + 1 + target_words;
            entry = hot_imem_target_entry[phase] + 30 * target_words;
        }
    } else {
        const unsigned period = redirect_period(route);
        const unsigned jump = first + UTRD_BODY_WORDS * period;
        if (match < jump) {
            retired = 1 + (match - first) / period;
            entry = first + 5 + retired * period;
            bd = false;
        } else {
            const unsigned after_jump = match - jump;
            const unsigned after_jump_words = route == TRD_SP_SP ? after_jump / period : after_jump;
            retired = UTRD_BODY_WORDS + after_jump_words;
            if (retired > UTRD_MARKERS)
                retired = UTRD_MARKERS;
            entry = route == TRD_SP_SP ? jump + 5 + (after_jump_words + 1) * period : match + 6;
            bd = after_jump_words == 0 || after_jump_words == UTRD_MARKERS - UTRD_BODY_WORDS + 1;
        }
    }
    return (r->retired == retired && !!(r->time.cause & TRD_BD) == bd ? 0 : BAD_RETIRE) |
           (r->entry_clocks == entry ? 0 : BAD_ENTRY_CLOCK);
}

struct redirect_live {
    struct live base;
    uint32_t target;
};

struct fetch_row {
    uint32_t phase, lead, pattern, direct, flags, clocks;
    struct sample time;
    uint32_t tap[UTRD_TARGET_WORDS];
};
enum { FETCH_MAX_ROWS = 252 };

struct redirect_packet {
    uint32_t magic, version, id, profile, count, expected, flags, origin, source, target;
    uint32_t status, compare, restored_status, restored_compare;
    uint32_t mi_before, mi_after, sp_state[4], sp_after[4];
    union {
        struct row row[MAX_ROWS];
        struct fetch_row fetch[FETCH_MAX_ROWS];
    };
};

static volatile const uint32_t *const redirect_mi = (void *)0xa4300000u;
static volatile const uint32_t *const redirect_sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const redirect_vi = (void *)0xa4400000u;
extern const uint32_t utrd_image[];
#define REDIRECT_PACKET (*(struct redirect_packet *)ACCU_SCRATCH(probe_packet))
#define REDIRECT_LIVE (*(struct redirect_live *)UTR_LIVE)

_Static_assert(UTRD_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof REDIRECT_LIVE <= ACCU_cache_pressure_live_BYTES &&
               offsetof(struct redirect_live, target) == UTRD_TARGET &&
               sizeof REDIRECT_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct redirect_packet, row) == 96 &&
               UTRD_CODE_BYTES - UTR_STREAM_OFFSET == sizeof saved.sp,
               "Fixed redirect launch, two targets, live input and capture envelope");

static void redirect_sp_state(uint32_t state[4])
{
    state[0] = sp[4];
    state[1] = sp[0];
    state[2] = sp[1];
    state[3] = *redirect_sp_pc;
}

static void redirect_cleanup(void)
{
    struct redirect_packet *const p = &REDIRECT_PACKET;
    p->flags |= restore_timer(p->status, p->compare, &p->restored_status, &p->restored_compare);
    if (p->mi_before & TRD_VI_PENDING)
        accu_probe_restore_sp_video_preserve_vi_irq();
    else
        accu_probe_restore_sp_video();
    if (saved.sp_installed)
        for (unsigned i = 0; i < sizeof saved.sp / sizeof *saved.sp; ++i)
            if (sp_image[i] != saved.sp[i])
                p->flags |= BAD_RESTORE;
    p->mi_after = redirect_mi[2];
    redirect_sp_state(p->sp_after);
    if (p->mi_before != p->mi_after || memcmp(p->sp_state, p->sp_after, sizeof p->sp_state))
        p->flags |= BAD_RESTORE;
}

static unsigned redirect_prefix(const struct redirect_packet *p, struct row *r)
{
    const struct sample *const s = &r->time;
    const uint32_t work = s->retire[0] | s->retire[1];
    while (r->retired < UTRD_MARKERS && (work & (1u << r->retired)))
        ++r->retired;
    const unsigned prefix = (1u << r->retired) - 1;
    const uint32_t pc = r->retired <= UTRD_BODY_WORDS ? p->source + 4 * r->retired :
                        p->target + 4 * (r->retired - UTRD_BODY_WORDS - 1);
    const bool at_jump = r->retired == UTRD_BODY_WORDS || r->retired == UTRD_MARKERS;
    return s->retire[0] == (prefix & EVEN_BITS) && s->retire[1] == (prefix & ODD_BITS) &&
           s->epc == pc && (!(s->cause & TRD_BD) || at_jump) ? 0 : BAD_PREFIX;
}

static unsigned redirect_opening(const struct redirect_packet *p, const struct sample *s,
                                 unsigned phase, unsigned ticks, uint32_t *clocks, bool paused)
{
    const unsigned open_half = s->open[1] - s->open[0] - 1;
    const unsigned age = UTR_BANK_AGE + (p->profile == 2 ? UTR_AGE_STEP : 0) +
                         (paused ? UTR_PAUSE_LEAD : 0);
    const uint32_t expected_ri = paused ? RI_CONFIG & ~RI_ENABLE : RI_CONFIG;
    unsigned flags = 0;
    if (!interval(s->open, s->exit, clocks) ||
        accu_count_phase_elapsed(s->open[2], p->origin, open_half) != phase ||
        s->open[2] != s->goal || s->compare - s->open[2] != ticks ||
        s->compare != s->readback || (s->arm_cause & UTR_IP7) ||
        s->bank[1] - s->bank[0] > 96 || s->open[2] - s->bank[1] - age > 2 ||
        (s->ri_before & ~BANK) != expected_ri || (!paused && !(s->ri_before & BANK)) ||
        s->ri_after != s->ri_before || s->ri_end - s->bank[0] >= (paused ? PAUSED_BANK_MAX : BANK_MAX))
        flags |= BAD_PHASE;
    return flags;
}

static unsigned redirect_inspect(const struct redirect_packet *p, struct row *r)
{
    const struct sample *const s = &r->time;
    const uint32_t masked = p->status & ~STATUS_IM_IE;
    unsigned flags = redirect_opening(p, s, r->phase, r->ticks, &r->exit_clocks, p->id == TRD_DRAM_HOT_ID);
    const uint32_t armed_status = r->masked ? masked : masked | UTR_IP7 | 1;
    if (s->done != 1 || s->final_work[0] != (TRD_MARK_MASK & EVEN_BITS) ||
        s->final_work[1] != (TRD_MARK_MASK & ODD_BITS) ||
        s->final_status != (s->hit ? masked : armed_status) || (s->ack_cause & UTR_IP7))
        flags |= BAD_RESUME;
    if (r->masked)
        return flags | (s->hit || !(s->final_cause & UTR_IP7) ? BAD_FRAME : 0);
    if (s->hit != 1 || (s->cause & (0x7c | UTR_IP7)) != UTR_IP7 ||
        s->status != (armed_status | EXL) || s->final_cause & UTR_IP7 ||
        !interval(s->open, s->entry, &r->entry_clocks))
        flags |= BAD_FRAME;
    return flags | redirect_prefix(p, r);
}

static void redirect_finish(struct accu_result *result)
{
    const struct redirect_packet *const p = &REDIRECT_PACKET;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags | (p->count == p->expected ? 0 : BAD_SETUP), 0);
    accu_probe_capture(p->id, p, offsetof(struct redirect_packet, row) + p->count * sizeof(struct row));
}

static bool redirect_prepare(struct accu_result *result, struct redirect_packet *p,
                             const uint32_t *image, bool sp_code, bool paused, void (*restore)(void))
{
    p->mi_before = redirect_mi[2];
    redirect_sp_state(p->sp_state);
    if (!accu_probe_claim_sp_video(result))
        return false;
    saved.vector_installed = saved.sp_installed = false;
    accu_on_cleanup(restore);
    accu_after_cleanup(redirect_finish);
    p->status = C0_STATUS();
    redirect_vi[3] = 1023;
    if ((p->status & STATUS_REJECT) || !accu_guard_rcp_origin(&p->origin) ||
        !accu_probe_quiet_ntsc_video() || (*ri & ~BANK) != RI_CONFIG ||
        (sp[4] & 0xd) != 1 || sp[5] || sp[6]) {
        p->flags = BAD_SETUP;
        return false;
    }

    if (paused && !accu_refresh_begin_horizontal(result, 3093)) {
        p->flags = BAD_SETUP;
        return false;
    }
    if (sp_code) {
        const uint32_t *const stream = image + UTR_STREAM_OFFSET / 4;
        const unsigned words = sizeof saved.sp / sizeof *saved.sp;
        for (unsigned i = 0; i < words; ++i) {
            saved.sp[i] = sp_image[i];
            sp_image[i] = stream[i];
        }
        saved.sp_installed = true;
        __asm__ volatile("sync" ::: "memory");
        for (unsigned i = 0; i < words; ++i)
            if (sp_image[i] != stream[i]) {
                p->flags |= BAD_SETUP;
                return false;
            }
    }
    accu_install_code((void *)UTR_CODE, image, UTRD_CODE_BYTES);
    C0_WRITE_STATUS(p->status & ~STATUS_IM_IE);
    p->compare = C0_COMPARE();
    memcpy(saved.vector, VECTOR, sizeof saved.vector);
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    accu_install_code(VECTOR, utr_vector, UTR_VECTOR_BYTES);
    saved.vector_installed = true;
    return true;
}

static void redirect_run(struct accu_result *result, unsigned route, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct redirect_packet *const p = &REDIRECT_PACKET;
    memset(p, 0, offsetof(struct redirect_packet, row));
    p->magic = TRD_MAGIC;
    p->version = 1;
    p->id = id;
    p->profile = accu_test_argument();
    const bool paused = route == TRD_DRAM_HOT;
    const bool sp_source = route == TRD_SP_HOT || route == TRD_SP_SP;
    const bool sp_target = route == TRD_HOT_SP || route == TRD_SP_SP;
    p->source = (sp_source ? UTR_SP : UTR_CODE + UTR_STREAM_OFFSET) | (paused ? 0x20000000u : 0);
    p->target = sp_target ? UTRD_SP_TARGET : UTR_CODE + UTRD_TARGET_OFFSET;
    unsigned visits[PHASES], longest = 0;
    for (unsigned phase = 0; phase < PHASES; ++phase) {
        visits[phase] = redirect_visits(route, phase, p->profile);
        p->expected += visits[phase] + 1;
        if (visits[phase] > longest)
            longest = visits[phase];
    }
    if (!redirect_prepare(result, p, utrd_image, sp_source || sp_target, paused, redirect_cleanup))
        return;

    /* Reuse the warmed launch and its independent BANK and DPC
       witnesses. The only live input added by the redirect is the
       fixed destination loaded before the exact launch gate. */
    void (*const worker)(struct redirect_live *, uint32_t, uintptr_t, unsigned) = (void *)UTR_CODE;
    const unsigned cells = PHASES * (longest + 1);
    for (unsigned i = 0; i < cells; ++i) {
        const unsigned cell = p->profile == 2 ? cells - 1 - i : i;
        const unsigned phase = cell % PHASES;
        const unsigned visit = cell / PHASES;
        if (visit > visits[phase])
            continue;
        struct row *const r = &p->row[p->count++];
        r->phase = phase;
        r->masked = visit == visits[phase];
        r->ticks = r->masked ? 1 : redirect_ticks(route, phase, p->profile, visit);
        r->flags = r->retired = r->entry_clocks = r->exit_clocks = 0;
        REDIRECT_LIVE.target = p->target;
        LIVE.origin = p->origin;
        LIVE.ticks = r->ticks;
        memset(&LIVE.sample, 0, sizeof LIVE.sample);
        if (paused) {
            struct accu_refresh_edge edge;
            if (!accu_refresh_rising_window(result, false, &edge)) {
                p->flags |= BAD_SETUP;
                break;
            }
            LIVE.sample.bank[0] = edge.lower;
            LIVE.sample.bank[1] = edge.upper;
        }
        const unsigned control = r->phase | (r->masked ? UTR_MASKED : 0) |
                                 (p->profile == 2 ? UTR_LATE_BANK : 0) | (paused ? UTR_PAUSED : 0);
        worker(&REDIRECT_LIVE, p->status & ~STATUS_IM_IE, p->source, control);
        const bool resumed = !paused || accu_refresh_resume(result);
        r->time = LIVE.sample;
        r->flags = redirect_inspect(p, r) | redirect_timing(route, r);
        p->flags |= r->flags;
        if (!resumed) {
            p->flags |= BAD_RESTORE;
            break;
        }
    }
}

static void redirect_hot_hot(struct accu_result *r) { redirect_run(r, TRD_HOT_HOT, TRD_HOT_HOT_ID); }
static void redirect_hot_sp(struct accu_result *r) { redirect_run(r, TRD_HOT_SP, TRD_HOT_SP_ID); }
static void redirect_sp_hot(struct accu_result *r) { redirect_run(r, TRD_SP_HOT, TRD_SP_HOT_ID); }
static void redirect_sp_sp(struct accu_result *r) { redirect_run(r, TRD_SP_SP, TRD_SP_SP_ID); }
static void redirect_dram_hot(struct accu_result *r) { redirect_run(r, TRD_DRAM_HOT, TRD_DRAM_HOT_ID); }

ACCU_TEST_TABLE(accu_uncached_timer_redirect_tests) = {
    {TRD_HOT_HOT_ID, "cpu.ip7.redirect-hot-to-hot", redirect_hot_hot,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {TRD_HOT_SP_ID, "cpu.ip7.redirect-hot-to-imem", redirect_hot_sp,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {TRD_SP_HOT_ID, "cpu.ip7.redirect-imem-to-hot", redirect_sp_hot,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {TRD_SP_SP_ID, "cpu.ip7.redirect-imem-to-imem", redirect_sp_sp,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {TRD_DRAM_HOT_ID, "cpu.ip7.redirect-uncached-dram-to-hot", redirect_dram_hot,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {0},
};
