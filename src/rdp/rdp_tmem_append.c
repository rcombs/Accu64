#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/rdp_tmem_upload_order/tmem_upload.h"
/* Observe both TMEM destination banks before and after one changed command
 * slot. Each bank's seed LoadTile retires before the next seed submission. */
#include <string.h>

enum { PROBES = 13, SPLIT_MAGIC = 0x54504131, TEXELS = PIXELS * PIXELS,
       BAD_RESEED = 16 };

struct append_edge {
    uint32_t target, base, prefix_end, current, status, pending;
    struct interval prefix, cursor, suffix;
};

static _Alignas(64) uint16_t sentinel[2][TEXELS];

struct completion {
    uint32_t length, status;
    struct interval fetched, interrupt;
};

struct split_probe {
    uint32_t stage, source_before[4], source_after[4];
    uint32_t seed_errors[2], seed_guards[2], output_guards[2];
    struct completion upload;
    struct append_edge edge;
    uint16_t bank[2][TEXELS];
};

struct rdp_tmem_append_report {
    uint32_t magic, version, ready, failed, completed, physical[4], reserved;
    struct split_probe probes[PROBES];
};
#define report (*(struct rdp_tmem_append_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

_Static_assert(sizeof(struct split_probe) == 1156, "Split arm wire format");
_Static_assert(sizeof report == 15068, "Split packet wire format");

#include "../../tests/rdp_tmem_bank_redirect/tmem_bank_readback.h"
/* Leave the first width-one block as the last command of the first END.
 * Later publish just the SetTile/SetTextureImage suffix and FullSync. */
/* An append planned at 192 Count can still redirect the last eight texels
 * on a cold batch. Place the first late arm clear of that transition. */
static const unsigned spacing[] = {0, 96, 288, 384};

static void select_upload(unsigned arm)
{
    prime();
    /* The original bulk SetTile-only control and every append use the
     * same 12 qwords. The changed SetTile is always in slot 8. */
    memmove(commands + 14, commands + 12, (words - 12) * sizeof *commands);
    words += 2;
    erase(6);
    erase(10);
    const unsigned target = arm ? (arm - 1) % 3 : 0;
    if (target != 1)
        erase(7);
    if (target == 1)
        erase(8);

    if (target == 2)
        commands[17] = 6u << 24;  /* Unrelated preconfigured load tile. */
}

static bool submit_append(struct trial *r, struct append_edge *edge, unsigned delay)
{
    const unsigned base = PhysicalAddr(commands);
    const unsigned prefix = base + 6 * 8;
    const unsigned end = base + 4 * words;
    data_cache_hit_writeback(commands, 4 * words);
    sync_bus();
    dpc[START] = base;
    sync_bus();

    const uint32_t origin = TICKS_READ();
    edge->target = delay;
    edge->base = base;
    edge->prefix_end = prefix;
    edge->prefix.lo = TICKS_READ() - origin;
    dpc[END] = prefix;
    sync_bus();
    edge->prefix.hi = TICKS_READ() - origin;

    while (TICKS_READ() - origin < edge->prefix.hi + delay) {}
    edge->cursor.lo = TICKS_READ() - origin;
    edge->current = dpc[CURRENT];
    edge->status = dpc[STATUS];
    edge->pending = *mi;
    edge->cursor.hi = TICKS_READ() - origin;
    edge->suffix.lo = TICKS_READ() - origin;
    dpc[END] = end;
    sync_bus();
    edge->suffix.hi = TICKS_READ() - origin;

    r->length = end - base;
    r->fetched.lo = r->interrupt.lo = edge->suffix.lo;
    do {
        const uint32_t before_current = TICKS_READ() - origin;
        watch(&r->fetched, dpc[CURRENT] == end, before_current, origin);
        const uint32_t before_irq = TICKS_READ() - origin;
        watch(&r->interrupt, (*mi & MI_DP) != 0, before_irq, origin);
        if (r->fetched.hi && r->interrupt.hi)
            break;
    } while (TICKS_READ() - origin < LIMIT);

    r->flags = dpc[STATUS];
    r->remaining = end - dpc[CURRENT];
    r->pending = *mi;
    *mi_mode = CLEAR_DP;
    sync_bus();
    r->ack = *mi;
    return !(edge->pending & (MI_SP | MI_DP)) && dpc[END] == end &&
           r->fetched.hi && r->interrupt.hi && !r->remaining &&
           (r->pending & (MI_SP | MI_DP)) == MI_DP && !(r->ack & (MI_SP | MI_DP)) &&
           !(r->flags & 0x742) && (*sp & 0xd) == 1;
}

/* Seed and read back both texture banks before the trial. Arm zero submits the
 * whole list. The others pause between the prefix and suffix, then copy both
 * banks out again to identify which upload took effect. */
static unsigned run_probe(unsigned arm, struct split_probe *p)
{
    struct trial upload = {0};
    inspect_sources(p->source_before);
    for (unsigned bank = 0; bank < 2; ++bank) {
        if (!reseed(bank))
            return BAD_PRIME;
        p->stage++;
    }

    for (unsigned bank = 0; bank < 2; ++bank) {
        if (!copy_bank(bank, NULL, &p->seed_errors[bank], &p->seed_guards[bank]))
            return BAD_SERVICE;
        if (p->seed_errors[bank] || p->seed_guards[bank])
            return BAD_RESEED;
        p->stage++;
    }
    select_upload(arm);
    const bool finished = arm
        ? submit_append(&upload, &p->edge, spacing[(arm - 1) / 3])
        : submit(&upload, false);

    if (!finished)
        return BAD_SERVICE;
    p->upload = (struct completion){upload.length, upload.flags, upload.fetched, upload.interrupt};
    p->stage++;
    for (unsigned bank = 0; bank < 2; ++bank) {
        if (!copy_bank(bank, p->bank[bank], NULL, &p->output_guards[bank]))
            return BAD_SERVICE;
        p->stage++;
    }
    inspect_sources(p->source_after);

    const bool redirect = !arm || (arm <= 6 && (arm - 1) % 3 == 0);
    return check_banks(p, redirect, 3, 0) ? 0 : BAD_PIXELS;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = SPLIT_MAGIC;
    report.version = 2;

    for (unsigned bank = 0; bank < 2; ++bank) {
        report.physical[bank] = PhysicalAddr(source[bank]);
        report.physical[bank + 2] = PhysicalAddr(sentinel[bank]);
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (get_tv_type() != TV_NTSC || (*sp & 0xd) != 1 || (*mi & (MI_SP | MI_DP)) ||
        (dpc[STATUS] & 0x742) || (*pi & 3) || (*si & 3) || ai[1] || (ai[3] & 0x80000000u)) {
        report.failed = BAD_ENTRY;
    } else {
        const uint32_t hstart = vi[9];
        vi[9] = 0;
        ai[2] = 0;
        dpc[STATUS] = 0x15;

        for (unsigned i = 0; i < TEXELS; ++i)
            for (unsigned bank = 0; bank < 2; ++bank) {
                source[bank][i] = value(bank, i);
                sentinel[bank][i] = value(bank + 2, i);
            }
        data_cache_hit_writeback(source, sizeof source);
        data_cache_hit_writeback(sentinel, sizeof sentinel);
        sync_bus();
        for (unsigned arm = 0; arm < PROBES && !report.failed; ++arm) {
            report.failed = run_probe(arm, &report.probes[arm]);
            if (!report.failed)
                report.completed++;
        }
        vi[9] = hstart;
        sync_bus();
    }

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(ACCU_RDP_TMEM_APPEND, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_rdp_tmem_append_tests) = {
    {ACCU_RDP_TMEM_APPEND, "rdp.tmem-append", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
