#include "accu64.h"
#include "contention/device_overlap.h"
#include "probe_capture.h"
#include "report.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <rdk.h>

#define AIE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.124.ai_admission")))

enum { AIE_MAGIC = 0x41494531 }; /* AIE1 */
enum { AIE_EMPTY, AIE_MASKED, AIE_QUEUED, AIE_MODES };
enum {
    AIE_ROWS = 2 * AIE_MODES * (AIE_MAX_GAP + 1), AIE_PCM_BYTES = 256,
    AIE_FIRST = 0x40, AIE_SECOND = 0x2040, AIE_RI_AGE = 512,
    AIE_BAD_SETUP = 1, AIE_BAD_DELIVERY = 2, AIE_BAD_FIFO = 4,
    AIE_BAD_RESUME = 8, AIE_BAD_DRAIN = 16, AIE_BAD_PCM = 32, AIE_BAD_RI = 64,
};
enum { AI_ADDRESS, AI_LEN, AI_CONTROL, AI_STATUS, AI_DACRATE, AI_BITRATE };
#define AI_BUSY UINT32_C(0x40000000)
#define AI_FULL UINT32_C(0x80000000)
#define MI_AI UINT32_C(4)
#define CPU_IP2 UINT32_C(0x400)

struct aie_sample {
    uint32_t pre, after, runway, resume;
    uint32_t entry, cause, epc, status, saved_after, mi_lo, mi, mi_hi, acked, before_eret;
};
struct aie_row {
    uint32_t mode, nops, pc, error;
    uint32_t before_mi, before_status, before_len, beam;
    struct aie_sample sample;
    uint32_t after_mi, after_status, after_len, end_beam;
};
struct aie_report {
    uint32_t magic, version, ready, complete, errors, code, offer, close;
    uint32_t rate, bitrate, pcm, bytes, elapsed, vi_control, saved_status, saved_mask;
    struct aie_row rows[AIE_ROWS];
    struct accu_result grade;
    uint32_t ri_edges[AIE_ROWS][2];
};
struct aie_work {
    struct aie_sample sample;
    uint32_t ri[2];
};
struct aie_context {
    uint32_t status, mask, vector[2], epc, taglo, taghi;
    bool armed;
};
#define trace (*(struct aie_report *)ACCU_SCRATCH(probe_packet))
#define live (*(struct aie_work *)ACCU_SCRATCH(ai_admission_live))
#define saved (*(struct aie_context *)ACCU_SCRATCH(ai_admission_context))

ACCU_SCRATCH_CHECK(ai_admission_code, AIE_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(ai_admission_live, AIP_WORK_BYTES, 16);
ACCU_SCRATCH_CHECK(ai_admission_context, sizeof saved, 16);
ACCU_SCRATCH_BEFORE(ai_admission_code, ai_admission_live);
ACCU_SCRATCH_BEFORE(ai_admission_live, ai_admission_context);
ACCU_SCRATCH_BEFORE(ai_admission_context, ai_pcm);
_Static_assert((ACCU_ai_admission_code_OFFSET & 0x3fff) >= 0x1a0 &&
               (ACCU_ai_admission_code_OFFSET & 0x3fff) + AIE_CODE_BYTES <= 0x4000 &&
               AIE_SECOND + AIE_PCM_BYTES + 4 <= ACCU_ai_pcm_BYTES &&
               sizeof trace <= ACCU_probe_packet_BYTES &&
               offsetof(struct aie_sample, entry) == AIE_ENTRY &&
               offsetof(struct aie_sample, epc) == AIE_EPC &&
               offsetof(struct aie_sample, before_eret) == AIE_BEFORE_ERET &&
               sizeof live.sample == AIE_SAMPLE_BYTES && offsetof(struct aie_work, ri) == AIE_RI_OPEN &&
               sizeof live <= ACCU_ai_admission_live_BYTES && offsetof(struct aie_row, sample) == 32 &&
               sizeof(struct aie_row) == 104 && offsetof(struct aie_report, rows) == 64,
               "AI admission image, workspace, and wire layout");

static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const vector = (void *)0x80000180u;
extern const uint32_t accu_aie_image[], accu_aie_handler[], accu_aie_close[];
extern const uint32_t accu_aie_setup_patch[], accu_aie_refresh[];
extern void inthandler(void);

static inline __attribute__((always_inline)) void status_write(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static AIE_CODE void set_vector(uint32_t head, uint32_t slot)
{
    vector[0] = head;
    vector[1] = slot;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
    __asm__ volatile("sync" ::: "memory");
}

static AIE_CODE void restore(void)
{
    if (!saved.armed)
        return;
    status_write(saved.status & ~0xff01u);
    *mask = 0x555;
    set_vector(saved.vector[0], saved.vector[1]);
    __asm__ volatile("mtc0 %0,$14; mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop"
                     :: "r"(saved.epc), "r"(saved.taglo), "r"(saved.taghi) : "memory");
    accu_overlap_ai_restore();

    unsigned command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= ((saved.mask & (1u << i)) ? 2u : 1u) << (2 * i);
    *mask = command;
    saved.armed = false;
    status_write(saved.status);
}

static AIE_CODE void prepare_pcm(void)
{
    uint8_t *const pcm = ACCU_SCRATCH(ai_pcm);
    const unsigned offsets[] = {AIE_FIRST, AIE_SECOND};
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t *const buffer = (void *)(pcm + offsets[i]);
        buffer[-1] = 0x41694952u;
        memset(buffer, 0, AIE_PCM_BYTES);
        buffer[AIE_PCM_BYTES / 4] = ~0x41694952u;

        data_cache_hit_writeback(buffer - 1, AIE_PCM_BYTES + 8);
    }
}

static AIE_CODE unsigned check_pcm(void)
{
    const uint8_t *const pcm = ACCU_SCRATCH(ai_pcm);
    const unsigned offsets[] = {AIE_FIRST, AIE_SECOND};
    for (unsigned i = 0; i < 2; ++i) {
        const volatile uint32_t *const buffer = UncachedAddr(pcm + offsets[i]);
        if (buffer[-1] != 0x41694952u || buffer[AIE_PCM_BYTES / 4] != ~0x41694952u)
            return AIE_BAD_PCM;
        for (unsigned word = 0; word < AIE_PCM_BYTES / 4; ++word)
            if (buffer[word])
                return AIE_BAD_PCM;
    }
    return 0;
}

static AIE_CODE unsigned check(const struct aie_row *row)
{
    const struct aie_sample *const s = &row->sample;
    const bool queued = row->mode == AIE_QUEUED;
    const bool delivered = row->mode == AIE_EMPTY;
    unsigned error = 0;
    if ((row->before_mi & MI_AI) ||
        (row->before_status & (AI_BUSY | AI_FULL)) != (queued ? AI_BUSY : 0) ||
        !!row->before_len != queued)
        error |= AIE_BAD_SETUP;

    if ((row->after_status & (AI_BUSY | AI_FULL)) != (AI_BUSY | (queued ? AI_FULL : 0)) ||
        !row->after_len)
        error |= AIE_BAD_FIFO;
    if (!!(row->after_mi & MI_AI) != (row->mode == AIE_MASKED) || !!s->epc != delivered)
        error |= AIE_BAD_DELIVERY;
    if (s->runway - s->pre >= 2048 || s->after - s->pre >= s->runway - s->pre)
        error |= AIE_BAD_RESUME;
    if (!delivered || !s->epc)
        return error;

    if ((s->cause & 0x8000047cu) != CPU_IP2 || (s->status & 0xff07u) != (CPU_IP2 | 3u) ||
        s->epc < trace.offer + 4 || s->epc > trace.close || (s->epc & 3u) ||
        !(s->mi & MI_AI) || (s->acked & MI_AI))
        error |= AIE_BAD_DELIVERY;
    const uint32_t resumed = s->resume - s->pre;
    const uint32_t entry = s->entry - s->pre;
    const uint32_t after = s->after - s->pre;
    if (entry > s->mi_lo - s->pre || s->mi_hi - s->pre < s->mi_lo - s->pre ||
        s->before_eret - s->pre < s->mi_hi - s->pre ||
        resumed < s->before_eret - s->pre || resumed > s->runway - s->pre ||
        (s->epc <= row->pc ? s->saved_after != UINT32_MAX || after < resumed :
                            s->saved_after != s->after || after > entry))
        error |= AIE_BAD_RESUME;
    return error;
}

/* The same AI_LEN store can start playback or enqueue behind an active
 * descriptor. Only the interrupting case should divert the CPU here. Use EPC to
 * locate the interrupted instruction, then remove the time in the handler before
 * comparing the store paths in CPU clocks. */
static AIE_CODE void grade(struct accu_result *result)
{
    accu_exact(result, trace.errors, 0);
    if (trace.errors)
        return;
    for (unsigned i = 0; i < AIE_ROWS; ++i) {
        const struct aie_row *const row = &trace.rows[i];
        const struct aie_sample *const s = &row->sample;
        /* Count has two CPU clocks per tick (VR4300 UM §6.3.3).
           The restart slot uses the same clock scale because the
           measured EPC is on the one-clock warmed NOP runway. */
        accu_timing_check(result, 2 * (s->after - s->pre),
                          2 * (1 + row->nops / 2), 2 * (1 + (row->nops + 1) / 2));
        if (row->mode == AIE_EMPTY) {
            accu_timing_check(result, (s->epc - trace.offer) / 4, 21, 22);
            accu_timing_check(result, 2 * (s->entry - s->pre), 28, 30);
            accu_timing_check(result, 2 * (s->resume - s->entry), 72, 76);
        }
    }
    for (unsigned first = 0; first < AIE_ROWS; first += AIE_MODES) {
        const bool reverse = first >= AIE_ROWS / 2;

        const struct aie_sample *const empty = &trace.rows[first + (reverse ? 2 : 0)].sample;
        const struct aie_sample *const masked = &trace.rows[first + 1].sample;
        const struct aie_sample *const queued = &trace.rows[first + (reverse ? 0 : 2)].sample;
        const int32_t enabled_count = empty->after - empty->pre;
        /* The visits can start on opposite halves of a Count tick. */
        accu_timing_check(result, 2 * (enabled_count - (int32_t)(masked->after - masked->pre)), -2, 2);
        accu_timing_check(result, 2 * (enabled_count - (int32_t)(queued->after - queued->pre)), -2, 2);
    }
}

static AIE_CODE void measure(struct aie_row *row, uint32_t masked, unsigned mode, unsigned nops)
{
    row->mode = mode;
    row->nops = nops;
    row->pc = trace.offer + (nops + 1) * 4;
    uint32_t line[8] = {accu_aie_image[AIE_OFFER_OFFSET / 4]};
    line[nops + 1] = 0x400d4800; /* mfc0 t5, Count */
    accu_install_code((void *)trace.offer, line, sizeof line);
    memset(&live, 0, sizeof live);
    live.ri[0] = AIE_RI_AGE;
    ai[AI_CONTROL] = 1;
    ai[AI_STATUS] = 0;
    __asm__ volatile("sync" ::: "memory");
    if (mode == AIE_QUEUED) {
        ai[AI_ADDRESS] = trace.pcm;
        ai[AI_LEN] = AIE_PCM_BYTES;

        const uint32_t start = TICKS_READ();
        while (!(*mi & MI_AI)) {
            if (TICKS_READ() - start > 4096) {
                row->error = AIE_BAD_SETUP;
                return;
            }
        }
        ai[AI_STATUS] = 0;
        __asm__ volatile("sync" ::: "memory");
    }
    ai[AI_ADDRESS] = trace.pcm + AIE_SECOND - AIE_FIRST;
    row->before_mi = *mi;
    row->before_status = ai[AI_STATUS];
    row->before_len = ai[AI_LEN];
    row->beam = vi[4];
    ((void (*)(struct aie_work *, unsigned, uint32_t, uint32_t))trace.code)(
        &live, AIE_PCM_BYTES, masked | (mode != AIE_MASKED), masked);
    row->after_mi = *mi;
    row->after_status = ai[AI_STATUS];
    row->after_len = ai[AI_LEN];
    row->end_beam = vi[4];
    row->sample = live.sample;

    memcpy(trace.ri_edges[row - trace.rows], live.ri, sizeof live.ri);
    row->error = check(row);
    const uint32_t age = row->sample.pre - live.ri[1];
    if ((!live.ri[0] && !live.ri[1]) || live.ri[1] - live.ri[0] > 128 ||
        age < AIE_RI_AGE || age > AIE_RI_AGE + 32)
        row->error |= AIE_BAD_RI;
}

AIE_CODE void accu_ai_admission_epc(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&trace, 0, sizeof trace);
    trace.magic = AIE_MAGIC;
    trace.version = 3;
    trace.code = (uintptr_t)ACCU_SCRATCH(ai_admission_code);
    trace.offer = trace.code + AIE_OFFER_OFFSET;
    trace.close = trace.code + 4 * (accu_aie_close - accu_aie_image);
    trace.pcm = PhysicalAddr(ACCU_SCRATCH(ai_pcm) + AIE_FIRST);
    trace.bytes = AIE_PCM_BYTES;
    trace.rate = 1520;
    trace.bitrate = 15;
    trace.vi_control = vi[0];
    trace.saved_status = C0_STATUS();
    trace.saved_mask = *mask & 0x3fu;

    const uint32_t original = 0x08000000u | (((uintptr_t)inthandler >> 2) & 0x03ffffffu);
    if ((trace.vi_control & 3u) || (trace.saved_status & 0x0040001eu) ||
        vector[0] != original || vector[1]) {
        trace.errors = AIE_BAD_SETUP;
    } else if (!accu_overlap_ai_claim(result)) {
        return;
    } else {
        saved.status = trace.saved_status;
        saved.mask = trace.saved_mask;
        saved.vector[0] = vector[0];
        saved.vector[1] = vector[1];
        __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                         : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
        saved.armed = true;
        accu_on_cleanup(restore);

        const uint32_t masked = (saved.status & ~0xff07u) | CPU_IP2;
        status_write(masked);
        *mask = 0x565; /* Only MI.AI may reach CPU IP2. */
        accu_install_code((void *)trace.code, accu_aie_image, AIE_CODE_BYTES);
        const uint32_t branch[] = {
            0x10000000u | ((accu_aie_refresh - accu_aie_setup_patch - 1) & 0xffffu), 0,
        };
        accu_install_code((void *)(trace.code + 4 * (accu_aie_setup_patch - accu_aie_image)),
                          branch, sizeof branch);
        set_vector(0x08000000u | (((trace.code + 4 * (accu_aie_handler - accu_aie_image)) >> 2) &
                                 0x03ffffffu),
                   0x401b4800); /* mfc0 k1, Count */
        ai[AI_DACRATE] = trace.rate;
        ai[AI_BITRATE] = trace.bitrate;
        prepare_pcm();
        for (unsigned i = 0; i < AIE_ROWS; ++i) {
            const unsigned pair = i < AIE_ROWS / 2 ? i : AIE_ROWS - 1 - i;
            struct aie_row *const row = &trace.rows[i];
            measure(row, masked, pair % AIE_MODES, pair / AIE_MODES);
            ++trace.complete;
            if (!accu_overlap_ai_drain())
                row->error |= AIE_BAD_DRAIN;
            trace.errors |= row->error;
            if (row->error & AIE_BAD_DRAIN)
                break;
        }
        trace.errors |= check_pcm();
        restore();
    }
    grade(result);
    trace.grade = *result;
    trace.elapsed = TICKS_READ() - start;
    trace.ready = 1;

    accu_probe_capture(AIE_ID, &trace, sizeof trace);
}

#include "ai_admission_ip2.inc"
