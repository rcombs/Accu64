#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "vi_handler_cache_layout.h"

#include <libdragon.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    TEST_ID = 1552, MAGIC = 0x56484331, /* VHC1 */
    VISITS = 4, VI_REGS = 14, MI_VI = 8,
};
enum { ARM_WARM = 0, ARM_I, ARM_D, ARM_BOTH, ARM_DIRTY, ARM_COUNT };
enum { BAD_SETUP = 1, BAD_EDGE = 2, BAD_IRQ = 4, BAD_TAG = 8, BAD_DATA = 16, BAD_RESTORE = 32 };
enum { TAG_MASK = 0x0fffffc0, I_VALID = 0x80, D_VALID = 0xc0, GUARD = 0x518ecb6d };

struct stamp {
    uint32_t pre_beam, beam, edge_lo, edge_hi, enable, arm_mi;
    uint32_t entry, saved, dispatch, body_end, eret, resume;
    uint32_t epc, cause, entry_sr, exit_sr, mi_before, mi_after, irq_beam;
    uint32_t checksum, reg_errors, done, timeout, stack;
};

struct live {
    struct stamp repeat, first;
    uint32_t i_before[VHC_I_MAX], i_after[VHC_I_MAX];
    uint32_t d_before[VHC_D_LINES], d_after[VHC_D_LINES];
    uint32_t victim_before[2], victim_after[2], store;
};

struct arm {
    uint32_t visit, mode, flags, ri_before, ri_after, stack_errors, victim_errors;
    struct live live;
};

struct packet {
    uint32_t magic, version, count, completed, flags, stride, arms;
    uint32_t vec, handler, dispatch, runner, spin, spin_end, resume, frame, live;
    uint32_t i_alias, i_sham, d_alias, d_sham, d_sink, i_lines, d_lines, save_lines, anchor, line;
    uint32_t vector_before[2], vector_after[2], mask_before, mask_after, status_before, status_after;
    uint32_t vi[VI_REGS];
    struct arm row[VISITS * ARM_COUNT];
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const mask = (void *)0xa430000cu;
static volatile uint32_t *const vector = (void *)0x80000180u;
static volatile const uint32_t *const sp = (void *)0xa4040010u, *const dp = (void *)0xa410000cu;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
extern const uint32_t accu_vhc_handler[], accu_vhc_handler_end[], accu_vhc_dispatch[];
extern const uint32_t accu_vhc_runner[], accu_vhc_runner_end[], accu_vhc_spin[], accu_vhc_spin_end[], accu_vhc_resume[];

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct live *)VHC_LIVE)
#define RUNNER_PC(sym) (VHC_RUNNER + 4 * ((sym) - accu_vhc_runner))
_Static_assert(sizeof(struct stamp) == VHC_STAMP_BYTES && offsetof(struct stamp, entry) == VHC_ENTRY &&
               offsetof(struct stamp, stack) == VHC_STACK && offsetof(struct live, i_before) == VHC_I_BEFORE &&
               offsetof(struct live, d_after) == VHC_D_AFTER && offsetof(struct live, store) == VHC_STORE &&
               sizeof(struct live) == VHC_LIVE_BYTES && sizeof(struct arm) == 720 &&
               offsetof(struct packet, row) == 192 && sizeof PACKET + 64 <= ACCU_probe_packet_BYTES,
               "VHC assembly and packet layout");
_Static_assert((VHC_HANDLER & 0x3fff) == (VHC_I_ALIAS & 0x3fff) &&
               (VHC_I_SHAM & 0x3fff) == 0x1400 && (VHC_RUNNER & 0x3fff) == 0x2000 &&
               (VHC_HANDLER & 0x3fff) == 0x0400 &&
               (VHC_FRAME & 0x1fff) == (VHC_D_ALIAS & 0x1fff) &&
               (VHC_FRAME & 0x1fff) == 0x0800 && (VHC_D_SHAM & 0x1fff) == 0x1800 &&
               (VHC_D_SINK & 0x1fff) == 0x1000 && (VHC_LIVE & 0x1fff) == 0x1c00 &&
               VHC_FRAME_BYTES < 0x400 && VHC_LIVE_BYTES <= 0x400 &&
               VHC_HANDLER >= ACCU_SCRATCH_BASE &&
               VHC_D_ALIAS + VHC_FRAME_BYTES + 16 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "VHC displacement and live data use disjoint cache indices");

static struct {
    uint32_t status, mask, vector[2], epc, taglo, taghi;
    bool armed;
} saved;

static uint32_t status_read(void)
{
    uint32_t result;
    __asm__ volatile("mfc0 %0,$12" : "=r"(result) :: "memory");
    return result;
}

static void status_write(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static void set_mask(uint32_t sources)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (sources & (1u << i) ? 2u : 1u) << (2 * i);
    *mask = command;
    dma_barrier();
}

static void set_vector(uint32_t head, uint32_t slot)
{
    vector[0] = head;
    vector[1] = slot;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
    dma_barrier();
}

static void restore_cpu(void)
{
    if (!saved.armed)
        return;
    status_write(saved.status & ~0xff01u);
    set_mask(0);
    vi[3] = 1023;
    vi[4] = 0;
    set_vector(saved.vector[0], saved.vector[1]);
    __asm__ volatile("mtc0 %0,$14; mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop"
                     :: "r"(saved.epc), "r"(saved.taglo), "r"(saved.taghi) : "memory");
    set_mask(saved.mask);
    saved.armed = false;
    status_write(saved.status);
}

static bool quiet(void)
{
    return (*sp & 0xd) == 1 && !(*dp & 0x742) && !ai[1] &&
        !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool configure_video(struct packet *p)
{
    static const uint32_t mode[VI_REGS] = {
        0x13016, 0, 320, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[0] & 3) && vi[9] && !accu_vi_start_scanout(vi[0], 0, 0x03ff0000))
        return false;
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    if (!accu_vi_start_scanout(mode[0], 0, mode[10]))
        return false;
    vi[3] = VHC_LINE;
    vi[4] = 0;
    dma_barrier();
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->vi[i] = vi[i];
    return true;
}

static uint32_t backing_word(uint32_t base, unsigned word)
{
    return (base & 0x1fffffffu) ^ (0x31a70a13u + word * 53u);
}

static void seed(uint32_t base)
{
    volatile uint32_t *const ram = UncachedAddr((void *)(uintptr_t)base);
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(base - 16), VHC_FRAME_BYTES + 32);
    for (unsigned i = 0; i < VHC_FRAME_BYTES / 4; ++i)
        ram[i] = backing_word(base, i);
    for (int i = 1; i <= 4; ++i) {
        ram[-i] = GUARD;
        ram[VHC_FRAME_BYTES / 4 + i - 1] = GUARD;
    }
}

static uint32_t tag(uint32_t base, unsigned state)
{
    return ((base & 0x1ffff000u) >> 4) | state;
}

static bool footprint_tags(const struct arm *r, const struct packet *p, uint32_t i_peer, uint32_t d_peer)
{
    const uint32_t i_start = i_peer == VHC_I_ALIAS ? VHC_I_ALIAS : VHC_HANDLER;
    const uint32_t d_start = d_peer == VHC_D_ALIAS ? VHC_D_ALIAS : VHC_FRAME;
    for (unsigned i = 0; i < p->i_lines; ++i)
        if ((r->live.i_before[i] & TAG_MASK) != tag(i_start + 32 * i, I_VALID) ||
                (r->live.i_after[i] & TAG_MASK) != tag(VHC_HANDLER + 32 * i, I_VALID))
            return false;
    for (unsigned i = 0; i < VHC_D_LINES; ++i)
        if ((r->live.d_before[i] & TAG_MASK) != tag(d_start + 16 * i, D_VALID) ||
                (r->live.d_after[i] & TAG_MASK) != tag(VHC_FRAME + 16 * i, D_VALID))
            return false;
    return true;
}

static unsigned backing_errors(uint32_t base, bool dirty)
{
    const volatile uint32_t *const ram = UncachedAddr((void *)(uintptr_t)base);
    unsigned errors = 0;
    for (unsigned i = 0; i < VHC_FRAME_BYTES / 4; ++i) {
        uint32_t expected = backing_word(base, i);
        if (base == VHC_FRAME && i / 4 < VHC_REGS) {
            if (i % 4 == 0)
                expected = 0;
            else if (i % 4 == 1)
                expected = VHC_LINE_FIRST + i / 4;
        }
        if (dirty && i % 4 == 2)
            expected = VHC_DIRTY_WORD;
        errors += ram[i] != expected;
    }
    for (int i = 1; i <= 4; ++i)
        errors += ram[-i] != GUARD || ram[VHC_FRAME_BYTES / 4 + i - 1] != GUARD;
    return errors;
}

static unsigned check_stamp(const struct stamp *s, const struct packet *p, uint32_t checksum)
{
    if (!s->done || s->timeout)
        return BAD_EDGE;
    unsigned flags = 0;
    if (s->pre_beam != VHC_ANCHOR - 2 || s->beam != VHC_ANCHOR || s->edge_hi - s->edge_lo > 96 ||
            s->enable - s->edge_hi > 128 || s->entry - s->enable >= VHC_WAIT_LIMIT ||
            (s->irq_beam & 0x3fe) < VHC_LINE || (s->irq_beam & 0x3fe) > VHC_LINE + 4)
        flags |= BAD_EDGE;
    if (s->epc < p->spin || s->epc >= p->spin_end || (s->cause & 0x47c) != 0x400 ||
            (s->entry_sr & 0xff07) != 0x403 || (s->exit_sr & 0xff07) ||
            (s->arm_mi & MI_VI) || !(s->mi_before & MI_VI) || (s->mi_after & MI_VI))
        flags |= BAD_IRQ;
    if (s->checksum != checksum || s->reg_errors || s->stack != VHC_FRAME ||
            s->saved - s->entry >= VHC_WAIT_LIMIT || s->dispatch - s->saved >= VHC_WAIT_LIMIT ||
            s->body_end - s->dispatch >= VHC_WAIT_LIMIT || s->eret - s->body_end >= VHC_WAIT_LIMIT ||
            s->resume - s->eret >= VHC_WAIT_LIMIT)
        flags |= BAD_DATA;
    return flags;
}

static void measure(struct arm *r, const struct packet *p, uint32_t sr, uint32_t checksum)
{
    const bool dirty = r->mode == ARM_DIRTY;
    const uint32_t i_peer = r->mode == ARM_I || r->mode >= ARM_BOTH ? VHC_I_ALIAS : VHC_I_SHAM;
    const uint32_t d_peer = r->mode >= ARM_D ? VHC_D_ALIAS : VHC_D_SHAM;
    seed(VHC_FRAME);
    seed(VHC_D_ALIAS);
    seed(VHC_D_SHAM);
    seed(VHC_D_SINK);
    memset(&LIVE, 0, sizeof LIVE);
    LIVE.store = dirty ? VHC_D_ALIAS : VHC_D_SINK;
    dma_barrier();
    r->ri_before = *ri;
    ((void (*)(struct live *, uint32_t, uint32_t, uint32_t))VHC_RUNNER)(&LIVE, sr, i_peer, d_peer);
    r->ri_after = *ri;
    r->live = LIVE;
    r->flags = check_stamp(&r->live.first, p, checksum) | check_stamp(&r->live.repeat, p, checksum);
    if (!(r->ri_before & r->ri_after & 0x20000))
        r->flags |= BAD_SETUP;
    if (r->flags & BAD_EDGE)
        return;
    if (!footprint_tags(r, p, i_peer, d_peer))
        r->flags |= BAD_TAG;
    data_cache_hit_writeback((void *)VHC_FRAME, VHC_FRAME_BYTES);
    r->stack_errors = backing_errors(VHC_FRAME, false);
    r->victim_errors = backing_errors(VHC_D_ALIAS, dirty);
    const unsigned sample[] = {2, 4 * (VHC_D_LINES - 1) + 2};
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t original = backing_word(VHC_D_ALIAS, sample[i]);
        r->victim_errors += r->live.victim_before[i] != original ||
            r->live.victim_after[i] != (dirty ? VHC_DIRTY_WORD : original);
    }
    if (r->stack_errors || r->victim_errors)
        r->flags |= BAD_DATA;
}

static void vi_handler_cache(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const unsigned handler_bytes = 4 * (accu_vhc_handler_end - accu_vhc_handler);
    const unsigned runner_bytes = 4 * (accu_vhc_runner_end - accu_vhc_runner);
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .count = VISITS * ARM_COUNT, .stride = sizeof(struct arm), .arms = ARM_COUNT,
        .vec = (uintptr_t)vector, .handler = VHC_HANDLER,
        .dispatch = VHC_HANDLER + 4 * (accu_vhc_dispatch - accu_vhc_handler),
        .runner = VHC_RUNNER, .spin = RUNNER_PC(accu_vhc_spin), .spin_end = RUNNER_PC(accu_vhc_spin_end),
        .resume = RUNNER_PC(accu_vhc_resume), .frame = VHC_FRAME, .live = VHC_LIVE,
        .i_alias = VHC_I_ALIAS, .i_sham = VHC_I_SHAM, .d_alias = VHC_D_ALIAS, .d_sham = VHC_D_SHAM,
        .d_sink = VHC_D_SINK, .i_lines = handler_bytes / 32, .d_lines = VHC_D_LINES,
        .save_lines = VHC_REGS, .anchor = VHC_ANCHOR, .line = VHC_LINE,
    };
    saved.status = status_read();
    if ((saved.status & 0x40001e) || runner_bytes > VHC_RUNNER_BYTES || handler_bytes > VHC_I_BYTES || !quiet()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const uint32_t sr = saved.status & ~0xff01u;
    status_write(sr);
    saved.vector[0] = vector[0];
    saved.vector[1] = vector[1];
    saved.mask = *mask & 0x3f;
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                     : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
    saved.armed = true;
    accu_on_cleanup(restore_cpu);
    p->status_before = saved.status;
    p->mask_before = saved.mask;
    memcpy(p->vector_before, saved.vector, sizeof saved.vector);
    set_mask(0);
    if (!configure_video(p)) {
        p->flags = BAD_EDGE;
    } else {
        accu_install_code((void *)VHC_RUNNER, accu_vhc_runner, runner_bytes);
        accu_install_code((void *)VHC_HANDLER, accu_vhc_handler, handler_bytes);
        accu_install_code((void *)VHC_I_ALIAS, accu_vhc_handler, handler_bytes);
        accu_install_code((void *)VHC_I_SHAM, accu_vhc_handler, handler_bytes);
        set_vector(0x08000000 | ((VHC_HANDLER >> 2) & 0x03ffffff), 0x401b4800);
        set_mask(MI_VI);
        uint32_t checksum = 0;
        for (unsigned i = VHC_REGS; i < VHC_D_LINES; ++i)
            checksum += backing_word(VHC_FRAME, i * 4);
        for (unsigned visit = 0; visit < VISITS && !(p->flags & (BAD_SETUP | BAD_IRQ | BAD_EDGE)); ++visit)
            for (unsigned i = 0; i < ARM_COUNT; ++i) {
                struct arm *const r = &p->row[p->completed++];
                r->visit = visit;
                r->mode = visit & 1 ? ARM_COUNT - 1 - i : i;
                measure(r, p, sr, checksum);
                p->flags |= r->flags;
                if (r->flags & (BAD_SETUP | BAD_IRQ | BAD_EDGE))
                    break;
            }
    }
    restore_cpu();
    p->vector_after[0] = vector[0];
    p->vector_after[1] = vector[1];
    p->mask_after = *mask & 0x3f;
    p->status_after = status_read();
    if (memcmp(p->vector_before, p->vector_after, sizeof p->vector_before) ||
            p->mask_before != p->mask_after || p->status_before != p->status_after)
        p->flags |= BAD_RESTORE;
done:
    accu_probe_capture(TEST_ID, p, offsetof(struct packet, row) + p->completed * sizeof(struct arm));
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->completed, p->count);
}

ACCU_TEST_TABLE(accu_vi_handler_cache_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "vi.handler-cache-displacement", vi_handler_cache,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
