#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "vi_idle_wakeup_layout.h"

#include <rdk.h>
#include <string.h>

enum {
    MAGIC = 0x56495731, /* VIW1 */
    CONTROL = 0x13016, EMPTY = 0x03ff0000, H_SYNC = 3093, V_SYNC = 525,
    MI_VI = 8, IP2 = 0x0400, IP7 = 0x8000, BD = 0x80000000u,
    TRIALS = 6, ROWS = TRIALS + 1, VI_REGS = 14,
    BAD_SETUP = 1, BAD_ANCHOR = 2, BAD_LAUNCH = 4, BAD_SOURCE = 8,
    BAD_FRAME = 16, BAD_ACK = 32, BAD_RESTORE = 64,
};
enum { IDLE, ACTIVE, WATCHDOG };

struct edge_read { uint32_t lo, line, hi; };
struct stamps {
    struct edge_read last, first;
    uint32_t arm_mi, arm_cause, watch, enable, launch;
    uint32_t entry, cause, epc, status, work, mi, beam, ack_mi, ack_cause;
    uint32_t resume, resume_status, complete;
};
struct row { uint32_t mode, compare, flags; struct stamps time; };
struct packet {
    uint32_t magic, version, stride, completed, flags, idle_pc, active_pc;
    uint32_t status[2], mask[2], vector_before[2], vector_after[2], timer[2], cause[2];
    uint32_t vi_before[VI_REGS], vi_after[VI_REGS];
    struct row rows[ROWS];
};

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct stamps *)VIW_LIVE)
_Static_assert(VIW_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               VIW_LIVE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_live_OFFSET &&
               (VIW_CODE & 0x3fff) == 0x2000 && VIW_CODE_BYTES <= 0x1000 &&
               VIW_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               !(VIW_LIVE & 15) && VIW_LIVE_BYTES <= ACCU_cache_pressure_live_BYTES,
               "VI wakeup image and the general vector have disjoint I-cache indices");
_Static_assert(sizeof LIVE == VIW_LIVE_BYTES && offsetof(struct stamps, first) == VIW_FIRST_LO &&
               offsetof(struct stamps, entry) == VIW_ENTRY && offsetof(struct stamps, resume) == VIW_RESUME &&
               offsetof(struct stamps, complete) == VIW_COMPLETE && sizeof(struct row) == 104 &&
               offsetof(struct packet, rows) == 188 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "VI wakeup live record and RAW packet");

extern const uint32_t viw_image[], viw_handler[], viw_idle[], viw_active[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile uint32_t *const vector = (void *)VIW_VECTOR;

#define VI_IRQ_SAVE_STORAGE (VIW_LIVE + 0x80)
#include "vi_irq_vector.inc"
_Static_assert(VIW_LIVE_BYTES <= 0x80 && 0x80 + sizeof saved <= ACCU_cache_pressure_live_BYTES,
               "VI wakeup CPU state fits outside the live record");

static uintptr_t installed(const uint32_t *pc)
{
    return VIW_CODE + ((uintptr_t)pc - (uintptr_t)viw_image);
}

static void snapshot_video(uint32_t regs[VI_REGS])
{
    for (unsigned i = 0; i < VI_REGS; ++i)
        regs[i] = i == 4 ? 0 : vi[i];
}

static bool configure_video(void)
{
    static const uint32_t setup[VI_REGS] = {
        CONTROL, 0, 320, 1023, 0, 0x03e52239, V_SYNC, H_SYNC,
        0x0c150c15, 0, EMPTY, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = setup[i];
    return accu_vi_start_scanout(CONTROL, 0, EMPTY) && vi[0] == CONTROL &&
           vi[6] == V_SYNC && vi[7] == H_SYNC && vi[8] == setup[8] && vi[9] == 0 && vi[10] == EMPTY;
}

static void restore(void)
{
    struct packet *const p = &PACKET;
    /* Keep delivery masked until the vector, timer and VI setup are back. */
    saved.status &= ~0xff01u;
    restore_cpu();
    C0_WRITE_COMPARE(p->timer[0]);
    accu_probe_restore_video();
    snapshot_video(p->vi_after);
    p->timer[1] = C0_COMPARE();
    p->cause[1] = C0_CAUSE();
    p->vector_after[0] = vector[0];
    p->vector_after[1] = vector[1];
    p->mask[1] = *mask;
    status_write(p->status[0]);
    p->status[1] = status_read();
    if (p->status[0] != p->status[1] || p->mask[0] != p->mask[1] || p->timer[0] != p->timer[1] ||
        memcmp(p->vector_before, p->vector_after, sizeof p->vector_before) ||
        memcmp(p->vi_before, p->vi_after, sizeof p->vi_before))
        p->flags |= BAD_RESTORE;
}

static unsigned inspect(const struct packet *p, const struct row *r)
{
    const struct stamps *const s = &r->time;
    const unsigned masked = p->status[0] & ~0xff01u;
    const unsigned source = r->mode == WATCHDOG ? IP7 : IP2;
    const unsigned epc = r->mode == ACTIVE ? p->active_pc : p->idle_pc;
    const bool at_body = s->epc == epc && (r->mode != ACTIVE || !(s->cause & BD));
    const bool at_backedge = r->mode == ACTIVE && s->epc == epc + 4;
    unsigned flags = 0;
    if ((s->last.line & 0x3fe) != VIW_ANCHOR - 2 || (s->first.line & 0x3fe) != VIW_ANCHOR ||
        s->last.hi - s->last.lo > 32 || s->first.hi - s->first.lo > 32 ||
        s->first.lo - s->last.hi > 32 || s->first.hi - s->last.lo > 64)
        flags |= BAD_ANCHOR;
    if (r->compare != (r->mode == WATCHDOG ? 1023 : VIW_COMPARE) || (s->arm_mi & MI_VI) ||
        (s->arm_cause & (IP2 | IP7)) || s->watch != s->first.hi + VIW_WATCH_AGE ||
        s->enable - s->first.hi - VIW_LAUNCH_AGE > 8 || s->launch - s->enable - 3 > 5)
        flags |= BAD_LAUNCH;
    if ((s->cause & (IP2 | IP7)) != source || (s->mi & MI_VI) != (source == IP2 ? MI_VI : 0) ||
        (s->beam & 0x3fe) != VIW_COMPARE)
        flags |= BAD_SOURCE;
    if (!s->complete || s->status != (masked | VIW_ENABLED | 2u) || s->resume_status != masked ||
        (s->cause & 0x7c) || !(at_body || at_backedge))
        flags |= BAD_FRAME;
    if (r->mode == ACTIVE ? !s->work : s->work != 0)
        flags |= BAD_FRAME;
    if ((s->ack_mi & MI_VI) || (s->ack_cause & (IP2 | IP7)))
        flags |= BAD_ACK;
    return flags;
}

static void finish(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->completed, ROWS);
        accu_exact(result, p->flags, 0);
        for (unsigned i = 0; !p->flags && i < p->completed; ++i) {
            const struct row *const r = &p->rows[i];
            const struct stamps *const s = &r->time;
            if (r->mode == WATCHDOG) {
                accu_timing_check(result, (int32_t)(s->entry - s->watch), 0, 12);
            } else {
                /* The preceding CURRENT edge brackets one regular NTSC
                   line before compare. Include VI/IP2 crossing, Count
                   quantization and the cached exception entry. */
                const unsigned width = s->first.hi - s->last.lo;
                accu_timing_check(result, (int32_t)(s->entry - s->last.lo), 2968, 3004 + width);
                if (r->mode == ACTIVE) {
                    const uint32_t overhead = 2 * (s->entry - s->launch) - 3 * s->work;
                    if (overhead > 32)
                        accu_exact(result, BAD_FRAME, 0);
                }
            }
        }
    }
    accu_probe_capture(ACCU_VI_IDLE_WAKEUP, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct packet *const p = &PACKET;
    memset(p, 0, sizeof *p);
    p->magic = MAGIC;
    p->version = 1;
    p->stride = sizeof(struct row);
    p->idle_pc = installed(viw_idle);
    p->active_pc = installed(viw_active);
    accu_after_cleanup(finish);
    saved.status = status_read();
    if ((saved.status & 0x0040001e) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->status[0] = saved.status;
    const unsigned masked = saved.status & ~0xff01u;
    status_write(masked);
    p->timer[0] = C0_COMPARE();
    p->cause[0] = C0_CAUSE();
    p->mask[0] = saved.mask = *mask;
    saved.vector[0] = p->vector_before[0] = vector[0];
    saved.vector[1] = p->vector_before[1] = vector[1];
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    snapshot_video(p->vi_before);
    accu_probe_save_video();
    saved.armed = true;
    accu_on_cleanup(restore);
    set_mask(0);
    if (!configure_video()) {
        p->flags = BAD_SETUP;
        return;
    }

    accu_install_code((void *)VIW_CODE, viw_image, VIW_CODE_BYTES);
    /* mfc0 k1,Count in the vector's jump delay slot. */
    set_vector(0x08000000 | ((installed(viw_handler) >> 2) & 0x03ffffff), 0x401b4800);
    set_mask(MI_VI);
    if (*mask != MI_VI) {
        p->flags = BAD_SETUP;
        return;
    }
    void (*const run)(struct stamps *, unsigned, uintptr_t) = (void *)VIW_CODE;
    for (unsigned i = 0; i < ROWS; ++i) {
        struct row *const r = &p->rows[p->completed++];
        /* Swap pair order on adjacent pairs. The final field verifies
           the watchdog while the VI compare is outside the field. */
        r->mode = i == TRIALS ? WATCHDOG : ((i + 1) / 2) % 2;
        vi[3] = r->mode == WATCHDOG ? 1023 : VIW_COMPARE;
        vi[4] = 0;
        dma_barrier();
        r->compare = vi[3];
        memset(&LIVE, 0, sizeof LIVE);
        run(&LIVE, masked, r->mode == ACTIVE ? p->active_pc : p->idle_pc);
        r->time = LIVE;
        r->flags = inspect(p, r);
        p->flags |= r->flags;
        if (!r->time.complete)
            break;
    }
}

ACCU_TEST_TABLE(accu_vi_idle_wakeup_tests) = {
    {ACCU_VI_IDLE_WAKEUP, "vi.compare-idle-wakeup", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
