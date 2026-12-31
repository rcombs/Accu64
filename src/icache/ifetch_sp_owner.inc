/* Compare halted SP instruction supply while other endpoints hold
   useful configuration or a pending command without transferring. */
#include "rdp/rdp_vi.h"
#include <malloc.h>

enum {
    OWNER_FORWARD = 0x188, OWNER_REVERSE,
    OWNER_MAGIC = 0x53504f31, /* SPO1 */
    OWNER_OFF = 0, OWNER_HORIZONTAL, OWNER_BLANK, OWNER_FROZEN, OWNER_MODES,
    OWNER_PORTS = 2, OWNER_CUTS = 2, OWNER_STORES = 2,
    OWNER_SHORT = 8, OWNER_LONG = 24, OWNER_STORE_SLOT = 6,
    OWNER_WORDS = SCR_BODY_BYTES / sizeof(uint32_t),
    OWNER_ROWS = OWNER_MODES * OWNER_PORTS * OWNER_CUTS * OWNER_STORES * SCR_PHASES,
    OWNER_CMDBYTES = 576, OWNER_STORE_ADDR = 0xa4000c20,
    OWNER_V_WINDOW = 0x004401d4,
    OWNER_PIPE_BUSY = 0x20, OWNER_TMEM_BUSY = 0x10, OWNER_FREEZE = 2,
    OWNER_FREEZE_SET = 8, OWNER_FREEZE_CLEAR = 4, OWNER_FLUSH_SET = 32,
    OWNER_DPC_BUSY_BIT = 2,
    OWNER_BAD_DISPLAY = 0x10000, OWNER_BAD_DPC = 0x20000,
};

struct owner_state {
    uint32_t count, current, control, h_start, v_start, origin, h_sync, leap;
    uint32_t v_sync, width, x_scale, y_scale;
    uint32_t dp_status, dp_start, dp_current, dp_end, dp_bufbusy, dp_pipebusy, dp_tmem;
    uint32_t mi, busy, sp;
};

struct owner_row {
    uint32_t ordinal, flags, clocks, data[3];
    struct scr_sample s;
    struct owner_state before, after;
};

struct owner_packet {
    uint32_t magic, version, profile, flags, complete, expected, stride;
    uint32_t origin, framebuffer, commands;
    uint32_t video[2][14], status[2], restored_dpc, saved;
    struct owner_row rows[OWNER_ROWS];
};

struct owner_case { unsigned mode, port, store, length, phase; };

#define OWNER_PACKET (*(struct owner_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct owner_row) == 272 && offsetof(struct owner_packet, rows) == 168 &&
               sizeof OWNER_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               OWNER_LONG + 2 <= OWNER_WORDS && OWNER_STORE_SLOT + 1 < OWNER_SHORT &&
               OWNER_STORE_ADDR - 4 > SCR_LEDGER + 4,
               "SPO1 captured layout and disjoint SP sink");

extern const uint32_t owner_image[], owner_tail[], owner_store[];
static volatile uint32_t *const owner_sink = (void *)OWNER_STORE_ADDR;
static void *owner_buffer;
static uint32_t owner_pending;

static struct owner_case owner_coordinates(unsigned ordinal)
{
    struct owner_case c;
    c.phase = ordinal % SCR_PHASES;
    ordinal /= SCR_PHASES;
    c.length = (ordinal % OWNER_CUTS) ? OWNER_LONG : OWNER_SHORT;
    ordinal /= OWNER_CUTS;
    c.store = ordinal % OWNER_STORES;
    ordinal /= OWNER_STORES;
    c.port = ordinal % OWNER_PORTS;
    c.mode = ordinal / OWNER_PORTS;
    return c;
}

static void owner_fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool owner_drain(void)
{
    if (!owner_pending)
        return true;
    dpc[DPC_STATUS] = OWNER_FREEZE_CLEAR;
    owner_fence();
    if (!accu_rdp_wait_dp())
        return false;
    const uint32_t start = TICKS_READ();
    while (dpc[DPC_STATUS] & (DPC_BUSY | OWNER_PIPE_BUSY | OWNER_TMEM_BUSY))
        if (TICKS_READ() - start > TICKS_FROM_MS(2))
            return false;
    if (dpc[DPC_CURRENT] != owner_pending)
        return false;
    *mi_mode = 0x800;
    owner_fence();
    owner_pending = 0;
    return !(*mi_interrupt & MI_DP);
}

static void owner_restore(void)
{
    struct owner_packet *const p = &OWNER_PACKET;
    if (!owner_drain()) {
        p->flags |= SCR_BAD_RESTORE;
        dpc[DPC_STATUS] = OWNER_FREEZE_CLEAR | OWNER_FLUSH_SET;
        owner_fence();
    }
    owner_pending = 0;
    accu_probe_restore_rdp_sp_video();
    p->restored_dpc = dpc[DPC_STATUS];
    if (!(p->restored_dpc & DPC_BUSY))
        free(owner_buffer);
    owner_buffer = NULL;
}

static bool owner_video(unsigned mode)
{
    if (mode == OWNER_BLANK)
        return accu_vi_start_scanout(VI_CONTROL, H_VISIBLE, OWNER_V_WINDOW);
    accu_vi_stop_scanout();
    vi[9] = mode == OWNER_HORIZONTAL ? H_VISIBLE : 0;
    vi[10] = OWNER_V_WINDOW;
    owner_fence();
    return true;
}

static bool owner_wait_blank(void)
{
    const uint32_t start = TICKS_READ();
    do {
        const uint32_t current = vi[4] & 0x3ffu;
        if (current >= 8 && current <= 16)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool owner_wait_frozen(uint32_t end)
{
    const uint32_t start = TICKS_READ();
    uint32_t stable = start, previous = dpc[DPC_CURRENT];
    do {
        const uint32_t current = dpc[DPC_CURRENT];
        const uint32_t status = dpc[DPC_STATUS];
        const uint32_t now = TICKS_READ();
        if (!(status & OWNER_FREEZE) || current >= end)
            return false;
        if (current != previous)
            stable = now;
        else if (now - stable >= TICKS_FROM_US(64))
            return true;
        previous = current;
    } while (TICKS_READ() - start < TICKS_FROM_MS(2));
    return false;
}

static bool owner_prepare_dp(const struct owner_packet *p, unsigned mode)
{
    /* The drained and frozen treatments both finish the same prefix.
       The remaining range contains NOPs and a final FullSync. */
    owner_pending = p->commands + 8;
    dpc[DPC_START] = p->commands;
    dpc[DPC_END] = owner_pending;
    owner_fence();
    if (!owner_drain())
        return false;
    if (mode == OWNER_FROZEN) {
        dpc[DPC_STATUS] = OWNER_FREEZE_SET;
        owner_pending = p->commands + OWNER_CMDBYTES;
        dpc[DPC_START] = p->commands + 8;
        dpc[DPC_END] = owner_pending;
        owner_fence();
        return owner_wait_frozen(owner_pending);
    }
    return true;
}

static struct owner_state owner_snapshot(void)
{
    struct owner_state s;
    s.count = TICKS_READ();
    s.control = vi[0];
    s.current = vi[4] & 0x3ffu;
    s.h_start = vi[9];
    s.v_start = vi[10];
    s.origin = vi[1];
    s.h_sync = vi[7];
    s.leap = vi[8];
    s.v_sync = vi[6];
    s.width = vi[2];
    s.x_scale = vi[12];
    s.y_scale = vi[13];
    s.dp_status = dpc[DPC_STATUS];
    s.dp_start = dpc[DPC_START];
    s.dp_current = dpc[DPC_CURRENT];
    s.dp_end = dpc[DPC_END];
    s.dp_bufbusy = dpc[5];
    s.dp_pipebusy = dpc[6];
    s.dp_tmem = dpc[7];
    s.mi = *mi_interrupt;
    s.busy = accu_refresh_devices_busy();
    s.sp = *sp_status;
    return s;
}

static uint32_t owner_state_flags(const struct owner_packet *p, const struct owner_row *r, struct owner_case c)
{
    const struct owner_state *const a = &r->before, *const b = &r->after;
    const bool visible = c.mode == OWNER_BLANK, frozen = c.mode == OWNER_FROZEN;
    const uint32_t h_start = visible || c.mode == OWNER_HORIZONTAL ? H_VISIBLE : 0;
    uint32_t flags = 0;
    if (a->control != (visible ? VI_CONTROL : 0) || a->control != b->control ||
        a->control != r->s.vi || a->h_start != h_start || b->h_start != h_start ||
        a->v_start != OWNER_V_WINDOW || b->v_start != OWNER_V_WINDOW ||
        a->origin != p->framebuffer || b->origin != p->framebuffer ||
        a->h_sync != 3093 || b->h_sync != a->h_sync || a->leap != 0x0c150c15 || b->leap != a->leap ||
        a->v_sync != 525 || b->v_sync != a->v_sync || a->width != WIDTH || b->width != a->width ||
        a->x_scale != 0x200 || b->x_scale != a->x_scale || a->y_scale != 0x400 || b->y_scale != a->y_scale)
        flags |= OWNER_BAD_DISPLAY;
    /* Keep the entire timed interval well before the first visible
       half-line. The Count bound also excludes a field wrap. */
    if (visible && (a->current < 8 || b->current < a->current || b->current > 32 ||
                    b->count - a->count > TICKS_FROM_US(500)))
        flags |= OWNER_BAD_DISPLAY;

    const unsigned activity = OWNER_TMEM_BUSY | OWNER_FREEZE | 1;
    const uint32_t pivot = p->commands + 8;
    if ((a->dp_status & activity) != (frozen ? OWNER_FREEZE : 0) ||
        (b->dp_status & activity) != (a->dp_status & activity) ||
        ((a->dp_status ^ b->dp_status) & (START_VALID | END_VALID | DMA_BUSY)) ||
        a->dp_start != (frozen ? pivot : p->commands) || b->dp_start != a->dp_start ||
        a->dp_end != (frozen ? p->commands + OWNER_CMDBYTES : pivot) || b->dp_end != a->dp_end ||
        b->dp_current != a->dp_current || (a->mi | b->mi) & MI_DP || a->dp_tmem != b->dp_tmem ||
        (frozen ? a->dp_current < pivot || a->dp_current >= a->dp_end || (a->dp_current & 7) :
                  a->dp_current != pivot || (a->dp_status | b->dp_status) & (OWNER_PIPE_BUSY | DMA_BUSY) ||
                  a->dp_pipebusy != b->dp_pipebusy))
        flags |= OWNER_BAD_DPC;
    if (((a->busy | b->busy) & ~(frozen ? OWNER_DPC_BUSY_BIT : 0)) ||
        a->sp != b->sp || !cbi_halted(a->sp))
        flags |= SCR_BAD_SETUP;
    return flags;
}

static uint32_t owner_sample_flags(const struct owner_packet *p, struct owner_row *r, struct owner_case c)
{
    uint32_t flags = owner_state_flags(p, r, c);
    const struct scr_sample *const s = &r->s;
    if (!s->done || s->edge[1] - s->edge[0] > 96 ||
        s->open[2] - s->edge[1] < SCR_AGE || s->close[2] - s->edge[0] > 1600 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) || s->ri[0] != s->ri[1] ||
        s->open[0] - r->before.count > TICKS_FROM_US(500) ||
        r->after.count - s->close[2] > TICKS_FROM_US(500))
        flags |= SCR_BAD_EDGE;
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    if (!accu_count_phase_cycles(stamps, &r->clocks) ||
        2 * ((s->open[2] - p->origin) % 3) + (s->open[1] - s->open[0] - 1) != c.phase)
        flags |= SCR_BAD_PHASE;
    if (s->marker != SCR_TAG || s->prime != SCR_PRIME_WORD || s->early != SCR_SENTINEL ||
        s->gpr != 0x2718 || s->late != 0xba93)
        flags |= SCR_BAD_WORD;
    for (unsigned i = 0; i < 3; ++i)
        if (r->data[i] != (i == 1 && c.store ? SCR_PRIME_WORD : scs_word(i)))
            flags |= SCR_BAD_WORD;
    return flags;
}

static void owner_visit(struct owner_packet *p, struct owner_row *r, struct owner_case c)
{
    if (!owner_prepare_dp(p, c.mode)) {
        r->before = owner_snapshot();
        r->flags |= OWNER_BAD_DPC;
        return;
    }
    const uint32_t address = c.port ? SCR_IMEM : SCR_DMEM;
    volatile uint32_t *const code = (void *)address;
    uint32_t image[OWNER_WORDS] = {0};
    memcpy(image, owner_image, OWNER_LONG * sizeof *image);
    memcpy(image + c.length, owner_tail, 2 * sizeof *image);
    if (c.store)
        image[OWNER_STORE_SLOT] = *owner_store;
    for (unsigned i = 0; i < OWNER_WORDS; ++i)
        code[i] = image[i];
    for (int i = -1; i <= 1; ++i)
        owner_sink[i] = scs_word(i + 1);
    scr_ledger[0] = SCR_SENTINEL;
    SCR_LIVE.sample = (struct scr_sample){.seed = OWNER_STORE_ADDR};
    owner_fence();

    if (c.mode == OWNER_BLANK && !owner_wait_blank()) {
        r->flags |= OWNER_BAD_DISPLAY;
        return;
    }
    r->before = owner_snapshot();
    scs_launch(address, p->origin, c.phase);
    r->after = owner_snapshot();
    r->s = SCR_LIVE.sample;
    for (int i = -1; i <= 1; ++i)
        r->data[i + 1] = owner_sink[i];
    r->flags |= owner_sample_flags(p, r, c);
    for (unsigned i = 0; i < OWNER_WORDS; ++i)
        if (code[i] != image[i])
            r->flags |= SCR_BAD_CODE;
    if (!owner_drain())
        r->flags |= OWNER_BAD_DPC;
}

static void owner_grade(struct accu_result *result, const struct owner_packet *p)
{
    static const unsigned bias[] = {0, 2, 1};
    accu_exact(result, p->flags, 0);
    for (unsigned i = 0; !p->flags && i < p->complete; ++i) {
        const struct owner_row *const r = &p->rows[i];
        const struct owner_case c = owner_coordinates(r->ordinal);
        /* The short return exposes one extra clock of the same local
           SW. The quiet ALU prefix costs 30 clocks per added word. */
        const unsigned store = c.store ? (c.length == OWNER_SHORT ? 4 : 3) : 0;
        const unsigned expected = 62 + 30 * c.length + bias[c.phase % 3] + store;
        accu_timing_check(result, r->clocks, expected, expected);
    }
}

static void owner_capture(struct accu_result *result)
{
    struct owner_packet *const p = &OWNER_PACKET;
    p->status[1] = C0_STATUS();
    for (unsigned i = 0; i < 14; ++i) {
        p->video[1][i] = vi[i];
        if (p->saved && i != 4 && p->video[1][i] != p->video[0][i])
            p->flags |= SCR_BAD_RESTORE;
    }
    if (p->complete != p->expected || p->status[0] != p->status[1])
        p->flags |= SCR_BAD_RESTORE;
    if (result->kind != ACCU_FAULT)
        owner_grade(result, p);
    accu_probe_capture(PROBE_ID, p, offsetof(struct owner_packet, rows) + p->complete * p->stride);
}

static void owner_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct owner_packet *const p = &OWNER_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = OWNER_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->stride = sizeof p->rows[0];
    p->expected = OWNER_ROWS;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    p->status[0] = C0_STATUS();
    for (unsigned i = 0; i < 14; ++i)
        p->video[0][i] = vi[i];
    p->saved = true;
    owner_pending = 0;
    owner_buffer = NULL;
    accu_on_cleanup(owner_restore);
    accu_after_cleanup(owner_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= SCR_BAD_SETUP;
        return;
    }

    owner_buffer = memalign(64, OWNER_CMDBYTES + 2 * WIDTH * HEIGHT);
    if (!owner_buffer) {
        p->flags |= SCR_BAD_SETUP;
        return;
    }
    memset(owner_buffer, 0, OWNER_CMDBYTES + 2 * WIDTH * HEIGHT);
    uint32_t *const commands = owner_buffer;
    commands[0] = commands[OWNER_CMDBYTES / 4 - 2] = 0xe9000000u;
    data_cache_hit_writeback(owner_buffer, OWNER_CMDBYTES + 2 * WIDTH * HEIGHT);
    p->commands = PhysicalAddr(commands);
    p->framebuffer = p->commands + OWNER_CMDBYTES;
    vi[1] = p->framebuffer;
    vi[2] = WIDTH;
    vi[3] = 1023;
    vi[11] = 0x000e0204u;
    vi[12] = 0x200;
    vi[13] = 0x400;
    owner_fence();
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;

    unsigned mode = OWNER_MODES;
    for (unsigned i = 0; i < p->expected; ++i) {
        struct owner_row *const r = &p->rows[p->complete++];
        r->ordinal = profile == OWNER_FORWARD ? i : p->expected - 1 - i;
        const struct owner_case c = owner_coordinates(r->ordinal);
        if (mode != c.mode && !owner_video(c.mode)) {
            p->flags |= OWNER_BAD_DISPLAY;
            break;
        }
        mode = c.mode;
        owner_visit(p, r, c);
        p->flags |= r->flags;
        if (owner_pending)
            break;
    }
}
