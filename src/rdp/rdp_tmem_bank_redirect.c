#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../../tests/rdp_tmem_upload_order/tmem_upload.h"
/* Observe both TMEM destination banks before and after one changed command
 * slot. Each bank's seed LoadTile retires before the next seed submission. */
#include <string.h>

enum {
    FIRST_ONLY, IMAGE_ONLY, TILE_ONLY, SECOND_ONLY,
    DOUBLE_NOP, DOUBLE_PIPE, DOUBLE_LOAD, DOUBLE_TILE, PROBES
};
enum { SPLIT_MAGIC = 0x54505331, TEXELS = PIXELS * PIXELS, BAD_RESEED = 16 };

static _Alignas(64) uint16_t sentinel[2][TEXELS];

struct completion {
    uint32_t length, status;
    struct interval fetched, interrupt;
};

struct split_probe {
    uint32_t stage, source_before[4], source_after[4];
    uint32_t seed_errors[2], seed_guards[2], output_guards[2];
    struct completion upload;
    uint16_t bank[2][TEXELS];
};

struct rdp_tmem_bank_redirect_report {
    uint32_t magic, version, ready, failed, completed, physical[4], reserved;
    struct split_probe probes[PROBES];
};
#define report (*(struct rdp_tmem_bank_redirect_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");

_Static_assert(sizeof(struct split_probe) == 1108, "Split arm wire format");
_Static_assert(sizeof report == 8904, "Split packet wire format");

#include "../../tests/rdp_tmem_bank_redirect/tmem_bank_readback.h"
static void select_upload(unsigned arm)
{
    static const uint32_t barrier[PROBES] = {
        [DOUBLE_PIPE] = 0xe7000000,
        [DOUBLE_LOAD] = 0xe6000000,
        [DOUBLE_TILE] = 0xe8000000,
    };
    /* Keep the original SETTIMG/SETTILE/LoadSync/LoadBlock positions after
     * one inserted qword. All eight arms retain the same list extent. */
    prime();
    memmove(commands + 14, commands + 12, (words - 12) * sizeof *commands);
    words += 2;
    commands[12] = barrier[arm];
    commands[13] = 0;
    if (arm >= DOUBLE_NOP)
        return;
    if (arm != IMAGE_ONLY)
        erase(7);

    if (arm != TILE_ONLY)
        erase(8);
    if (arm == SECOND_ONLY)
        commands[21] = 0x060ff200;
    else
        erase(10);
}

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
    if (!submit(&upload, false))
        return BAD_SERVICE;
    p->upload = (struct completion){upload.length, upload.flags, upload.fetched, upload.interrupt};
    p->stage++;

    for (unsigned bank = 0; bank < 2; ++bank) {
        if (!copy_bank(bank, p->bank[bank], NULL, &p->output_guards[bank]))
            return BAD_SERVICE;
        p->stage++;
    }
    inspect_sources(p->source_after);
    const bool redirect = arm == TILE_ONLY || arm == DOUBLE_NOP;
    const unsigned bank1_before = arm <= TILE_ONLY ? 3 : arm == SECOND_ONLY ? 0 : 1;
    const unsigned bank1_after = arm == TILE_ONLY ? 0 : bank1_before;
    return check_banks(p, redirect, bank1_before, bank1_after) ? 0 : BAD_PIXELS;
}

/* The selected bank changes which texture data the draw consumes. Distinct source
 * patterns make a redirect observable in the result. */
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
    report.version = 1;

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
    accu_probe_capture(ACCU_RDP_TMEM_BANK_REDIRECT, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_rdp_tmem_bank_redirect_tests) = {
    {ACCU_RDP_TMEM_BANK_REDIRECT, "rdp.tmem-bank-redirect", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
