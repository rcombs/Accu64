#include "ifetch_younger_refill_layout.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scope_mailbox.h"
#include "scratch_code.h"

#include <rdk.h>

enum {
    YRF_MAGIC = 0x59524631, /* YRF1 */
    YRF_RETAIN = 0, YRF_ZERO, YRF_NONZERO, YRF_MODES,
    YRF_PHASES = 6, YRF_PLACES = 7, YRF_STATES = 2, YRF_VISITS = 2,
    YRF_CELLS = YRF_PLACES * YRF_PHASES * YRF_MODES * YRF_STATES,
    YRF_OLD_COUNT = 0x10004000, YRF_NEW_COUNT = 0x40001234, YRF_TIMER = 0x8000,
    YRF_RI_ENABLE = 0x20000, YRF_RI_BANK = 0x10000,
    YRF_BAD_SETUP = 1, YRF_BAD_PHASE = 2, YRF_BAD_EDGE = 4, YRF_BAD_TAG = 8,
    YRF_BAD_CODE = 16, YRF_BAD_RESTORE = 32, YRF_BAD_MATCH = 64,
};
static const uint8_t yrf_offsets[YRF_PLACES] = {0, 1, 2, 3, 4, 5, 12};
static const uint32_t yrf_donor_image[YRF_LINE_BYTES / 4]
    __attribute__((section(".rodata.yrf_donor_image"))) = {0x340e1294};

struct yrf_sample {
    uint32_t stamps[6], edge[2], ri[2], seed, prime, marker, vi, done;
    uint32_t pre[YRF_LINES], post[YRF_LINES];
};
struct yrf_live {
    struct yrf_sample sample;
    uint32_t taglo, taghi;
    uint64_t saved[8];
};
struct yrf_row {
    uint32_t visit, offset, phase, mode, cold, flags, origin;
    struct yrf_sample s;
};
struct yrf_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, body, target, donor, prime;
    uint32_t count[2], compare[2], cause[2], busy[2];
    struct yrf_row rows[YRF_VISITS * YRF_CELLS];
};

enum {
    ACCU_yrf_runner_OFFSET = ACCU_ifetch_edge_code_OFFSET, ACCU_yrf_runner_BYTES = YRF_CODE_BYTES,
    ACCU_yrf_body_OFFSET = YRF_BODY - ACCU_SCRATCH_BASE, ACCU_yrf_body_BYTES = YRF_BODY_BYTES,
    ACCU_yrf_live_OFFSET = ACCU_ifetch_edge_live_OFFSET, ACCU_yrf_live_BYTES = YRF_LIVE_BYTES,
    ACCU_yrf_donor_OFFSET = YRF_DONOR - ACCU_SCRATCH_BASE, ACCU_yrf_donor_BYTES = YRF_LINE_BYTES,
};
ACCU_SCRATCH_CHECK(yrf_runner, YRF_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(yrf_body, YRF_BODY_BYTES, 32);
ACCU_SCRATCH_CHECK(yrf_live, YRF_LIVE_BYTES, 8);
ACCU_SCRATCH_CHECK(yrf_donor, YRF_LINE_BYTES, 32);
ACCU_SCRATCH_BEFORE(dcr_work, yrf_runner);
ACCU_SCRATCH_BEFORE(yrf_runner, yrf_body);
ACCU_SCRATCH_BEFORE(yrf_body, yrf_live);
ACCU_SCRATCH_BEFORE(yrf_live, yrf_donor);

#define LIVE (*(struct yrf_live *)ACCU_SCRATCH(yrf_live))
#define PACKET (*(struct yrf_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(YRF_RUNNER == ACCU_SCRATCH_BASE + ACCU_yrf_runner_OFFSET &&
               YRF_PRIME >= YRF_BODY + YRF_BODY_BYTES &&
               YRF_PRIME + 16 <= ACCU_SCRATCH_BASE + ACCU_yrf_live_OFFSET &&
               !((YRF_BODY ^ YRF_PRIME) & ~0x7ffu) &&
               !((YRF_TARGET ^ YRF_DONOR) & 0x3fffu),
               "YRF1 cached entry, target-page prime, and same-index donor");
_Static_assert(offsetof(struct yrf_sample, stamps) == YRF_STAMPS &&
               offsetof(struct yrf_sample, edge) == YRF_EDGE &&
               offsetof(struct yrf_sample, seed) == YRF_SEED &&
               offsetof(struct yrf_sample, pre) == YRF_PRE &&
               offsetof(struct yrf_sample, post) == YRF_POST &&
               offsetof(struct yrf_live, taglo) == YRF_TAGLO &&
               offsetof(struct yrf_live, saved) == YRF_SAVED &&
               sizeof LIVE == YRF_LIVE_BYTES && sizeof(struct yrf_row) == 120 &&
               offsetof(struct yrf_packet, rows) == 80 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "YRF1 live and packet layout");

extern const uint32_t yrf_runner[], yrf_body[], yrf_write[];

static void write_count(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$9; nop; nop; nop" :: "r"(value) : "memory");
}

static void restore(void)
{
    accu_rdp_restore();
    accu_probe_restore_video();
    /* The cold mailbox is terminal. Restore the startup epoch and
       entry timer state for the mailbox transfer and its timeouts. */
    write_count(PACKET.count[0]);
    if (!(PACKET.cause[0] & YRF_TIMER) && (C0_CAUSE() & YRF_TIMER))
        C0_WRITE_COMPARE(PACKET.compare[0]);
    PACKET.count[1] = C0_COUNT();
    PACKET.compare[1] = C0_COMPARE();
    PACKET.cause[1] = C0_CAUSE();
}

static void capture(struct accu_result *result)
{
    if (PACKET.compare[0] != PACKET.compare[1] || ((PACKET.cause[0] ^ PACKET.cause[1]) & YRF_TIMER))
        PACKET.flags |= YRF_BAD_RESTORE;
    if (PACKET.flags && result->kind != ACCU_FAULT)
        accu_exact(result, PACKET.flags, 0);
    accu_probe_capture(ACCU_IFETCH_UNCACHED, &PACKET,
                       offsetof(struct yrf_packet, rows) + PACKET.complete * sizeof(struct yrf_row));
}

static uint32_t instruction_tag(uintptr_t address)
{
    return ((address & 0x1ffff000u) >> 4) | 0x80u;
}

static void measure(struct yrf_row *row)
{
    uint32_t words[YRF_BODY_BYTES / 4];
    memcpy(words, yrf_body, sizeof words);
    if (row->mode != YRF_RETAIN)
        words[(YRF_TARGET - YRF_BODY) / 4 - row->offset] = *yrf_write;
    accu_install_code((void *)YRF_BODY, words, sizeof words);

    /* A common old epoch keeps the new seeds distinct. Qualify the DPC
       phase again before warming and displacing the instruction line. */
    write_count(YRF_OLD_COUNT);
    if (!accu_rdp_entry_phase(&row->origin)) {
        row->flags = YRF_BAD_PHASE;
        return;
    }
    LIVE.sample = (struct yrf_sample){.seed = row->mode == YRF_NONZERO ? YRF_NEW_COUNT : 0};
    ((void (*)(struct yrf_live *, uintptr_t, uint32_t, unsigned))YRF_RUNNER)
        (&LIVE, row->cold ? YRF_TARGET : YRF_DONOR, row->origin, row->phase);
    row->s = LIVE.sample;
    const struct yrf_sample *const s = &row->s;
    if (!s->done) {
        row->flags = YRF_BAD_EDGE;
        return;
    }

    const uint32_t *const stamp = s->stamps;
    const unsigned open_half = stamp[1] - stamp[0] - 1, close_half = stamp[4] - stamp[3] - 1;
    if (open_half > 1 || close_half > 1 || stamp[2] - stamp[0] != 4 || stamp[5] - stamp[3] != 3 ||
        2 * ((stamp[2] - row->origin) % 3) + open_half != row->phase)
        row->flags |= YRF_BAD_PHASE;
    if (s->edge[1] - s->edge[0] > 96 || stamp[2] - s->edge[1] < YRF_AGE ||
        stamp[2] - s->edge[0] > YRF_AGE + 128 ||
        (s->ri[0] & (YRF_RI_ENABLE | YRF_RI_BANK)) != (YRF_RI_ENABLE | YRF_RI_BANK) ||
        s->ri[0] != s->ri[1] || s->vi || s->prime != YRF_PRIME_WORD)
        row->flags |= YRF_BAD_EDGE;
    for (unsigned i = 0; i < YRF_LINES; ++i) {
        const uint32_t address = YRF_BODY + i * YRF_LINE_BYTES;
        const uint32_t before = row->cold && i == YRF_COLD_LINE ? YRF_DONOR : address;
        if ((s->pre[i] & 0xffffffc0u) != instruction_tag(before) ||
            (s->post[i] & 0xffffffc0u) != instruction_tag(address))
            row->flags |= YRF_BAD_TAG;
    }
    const volatile uint32_t *const body = UncachedAddr((void *)YRF_BODY);
    for (unsigned i = 0; i < YRF_BODY_BYTES / 4; ++i)
        if (body[i] != words[i])
            row->flags |= YRF_BAD_CODE;
    if (s->marker != YRF_MARK ||
        *(const volatile uint32_t *)UncachedAddr((void *)YRF_DONOR) != yrf_donor_image[0])
        row->flags |= YRF_BAD_CODE;
}

static void grade(struct accu_result *result, struct yrf_packet *p)
{
    for (unsigned i = 0; i < p->complete; i += YRF_MODES * YRF_STATES) {
        int32_t clocks[YRF_MODES][YRF_STATES];
        uint32_t young = 0, old = UINT32_MAX;
        const unsigned offset = p->rows[i].offset;
        const unsigned phase = p->rows[i].phase % 3;
        /* The no-write aperture and the new Count epoch round on
           different halves. Use the distant refill as the reference
           for the full penalty surviving the Count write. */
        const int32_t retain_penalty = 43 + (phase == 0);
        const int32_t write_penalty = offset >= 4 ? 43 + (phase == 2) : 0;
        for (unsigned j = 0; j < YRF_MODES * YRF_STATES; ++j) {
            const struct yrf_row *const row = &p->rows[i + j];
            const struct yrf_sample *const s = &row->s;
            const uint32_t lo = s->stamps[2] - s->edge[1], hi = s->stamps[2] - s->edge[0];
            young = lo > young ? lo : young;
            old = hi < old ? hi : old;

            const int32_t closing_half = s->stamps[4] - s->stamps[3] - 1;
            const int32_t elapsed = row->mode == YRF_RETAIN ?
                2 * (int32_t)(s->stamps[3] - s->stamps[2]) + closing_half - (int32_t)(row->phase & 1) :
                2 * (int32_t)(s->stamps[3] - s->seed) + closing_half;
            clocks[row->mode][row->cold] = elapsed;
            const int32_t expected = row->mode == YRF_RETAIN ?
                36 + row->cold * retain_penalty : 14 + offset + row->cold * write_penalty;
            accu_timing_check(result, elapsed, expected, expected);
        }
        if (young > old)
            p->flags |= YRF_BAD_MATCH;
        for (unsigned mode = 0; mode < YRF_MODES; ++mode) {
            const int32_t expected = mode == YRF_RETAIN ? retain_penalty : write_penalty;
            const int32_t penalty = clocks[mode][1] - clocks[mode][0];
            accu_timing_check(result, penalty, expected, expected);
        }
    }
}

void accu_ifetch_younger_refill(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != ACCU_IFETCH_UNCACHED || selection.parameter != profile ||
        sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    struct yrf_packet *const p = &PACKET;
    memset(p, 0, offsetof(struct yrf_packet, rows));
    p->magic = YRF_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = YRF_VISITS * YRF_CELLS;
    p->stride = sizeof(struct yrf_row);
    p->runner = YRF_RUNNER;
    p->body = YRF_BODY;
    p->target = YRF_TARGET;
    p->donor = YRF_DONOR;
    p->prime = YRF_PRIME;
    if (!accu_probe_claim_rdp_video(result)) {
        accu_probe_capture(ACCU_IFETCH_UNCACHED, p, offsetof(struct yrf_packet, rows));
        return;
    }

    p->count[0] = C0_COUNT();
    p->compare[0] = C0_COMPARE();
    p->cause[0] = C0_CAUSE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = YRF_BAD_SETUP;
    } else {
        p->busy[0] = accu_refresh_devices_busy();
        if (!p->busy[0]) {
            accu_install_code((void *)YRF_RUNNER, yrf_runner, YRF_CODE_BYTES);
            accu_install_code((void *)YRF_DONOR, yrf_donor_image, sizeof yrf_donor_image);
            *(volatile uint32_t *)UncachedAddr((void *)YRF_PRIME) = YRF_PRIME_WORD;
            __asm__ volatile("sync" ::: "memory");
            for (unsigned visit = 0; visit < YRF_VISITS; ++visit)
                for (unsigned i = 0; i < YRF_CELLS; ++i) {
                    unsigned cell = ((visit != 0) != (profile == YRF_REVERSE)) ? YRF_CELLS - 1 - i : i;
                    struct yrf_row row = {.visit = visit, .cold = cell % YRF_STATES};
                    cell /= YRF_STATES;
                    row.mode = cell % YRF_MODES;
                    cell /= YRF_MODES;
                    row.phase = cell % YRF_PHASES;
                    row.offset = yrf_offsets[cell / YRF_PHASES];
                    measure(&row);
                    p->flags |= row.flags;
                    p->rows[p->complete++] = row;
                }
        }
        p->busy[1] = accu_refresh_devices_busy();
        if (p->busy[0] || p->busy[1])
            p->flags |= YRF_BAD_SETUP;
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        grade(result, p);
}
