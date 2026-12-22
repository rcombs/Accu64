#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sp_active_address_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum {
    ID = 2525, MAGIC = 0x53415231, /* SAR1 */
    MODES = 4, VISITS = 2, ROWS = MODES * VISITS,
    BAD_SETUP = 1, BAD_OFFER = 2, BAD_DRAIN = 4, BAD_TERMINAL = 8,
    BAD_RAM = 16, BAD_LOCAL = 32, BAD_CURSOR = 64,
    FIFO = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    START_GUARD = SAR_PRIMARY_RAM - 16, END_GUARD = SAR_NEXT_RAM + SAR_NEXT_BYTES + 16,
    GUARD_WORDS = (END_GUARD - START_GUARD) / 4,
    LOCAL_WORDS = 4096 / 4, NEXT_WORDS = SAR_NEXT_BYTES / 4,
};

#define GUARD UINT32_C(0xa92b4de5)
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const ram = (void *)(0xa0000000u | START_GUARD);
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
extern const uint32_t sar_image[], sar_end[], sar_start[], sar_compact[], sar_mem[], sar_dram[], sar_length[];

struct snapshot {
    uint32_t lo, status, dram, mem, hi;
};
struct trace {
    uint32_t mode, done, launch[2];
    struct snapshot before[3], after;
    uint32_t issue[3][2];
};
struct row {
    uint32_t visit, mode, flags, ri_before, ri_after, drain[2], mi;
    uint32_t terminal[5]; /* STATUS, DRAM, MEM, RD_LEN, WR_LEN */
    uint32_t ram_errors, first_wrong, wrong_word, local_errors, next_tag_addr;
    uint32_t intended[NEXT_WORDS], after_primary[NEXT_WORDS];
    struct trace trace;
};
struct report {
    uint32_t magic, version, parameter, count, expected, stride, flags;
    uint32_t code, primary_pc, compact_pc, mem_pc, dram_pc, length_pc;
    uint32_t first_local, first_ram, first_bytes, next_local, next_ram, next_bytes;
    uint32_t guard_lo, guard_hi, control, horizontal, vertical, initial_ri;
    struct row rows[ROWS];
};
#define SAR_REPORT (*(struct report *)ACCU_SCRATCH(probe_packet))
#define SAR_WORK (*(struct trace *)(uintptr_t)SAR_TRACE)

_Static_assert(sizeof(struct trace) == SAR_TRACE_BYTES &&
               offsetof(struct trace, before[0]) == SAR_BEFORE_MEM &&
               offsetof(struct trace, after) == SAR_AFTER_LENGTH &&
               offsetof(struct trace, issue[2]) == SAR_ISSUE_LENGTH &&
               sizeof(struct row) == 224 && offsetof(struct report, rows) == 100 &&
               sizeof SAR_REPORT <= ACCU_probe_packet_BYTES, "SAR1 packet layout");
_Static_assert(SAR_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               SAR_CODE_BYTES <= ACCU_refresh_field_code_BYTES &&
               SAR_TRACE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET &&
               SAR_TRACE_BYTES <= ACCU_cop1_zero_live_BYTES &&
               0xa0000000u + START_GUARD > SAR_TRACE + 0x20000000u + SAR_TRACE_BYTES &&
               END_GUARD <= (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET &&
               SAR_PRIMARY_LOCAL + SAR_PRIMARY_BYTES < SAR_NEXT_LOCAL &&
               SAR_NEXT_LOCAL + SAR_NEXT_BYTES <= LOCAL_WORDS * 4 &&
               SAR_PRIMARY_RAM + SAR_PRIMARY_BYTES + 16 < SAR_NEXT_RAM,
               "SAR1 worker and disjoint guarded DMA areas");

static uint32_t pc(const uint32_t *label)
{
    return SAR_CODE + (uintptr_t)label - (uintptr_t)sar_image;
}

static uint32_t tag(unsigned index)
{
    return 0x9fa43200u ^ (index * 0x10201u);
}

static void stage(unsigned mode)
{
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | START_GUARD), END_GUARD - START_GUARD);
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        ram[i] = GUARD;
    for (unsigned i = 0; i < LOCAL_WORDS; ++i)
        dmem[i] = tag(i);
    sp[0] = SAR_PRIMARY_LOCAL;
    sp[1] = SAR_PRIMARY_RAM;
    dma_barrier();
    SAR_WORK = (struct trace){.mode = mode};
}

static void guard_payload(struct row *r)
{
    for (unsigned i = 0; i < GUARD_WORDS; ++i) {
        const unsigned address = START_GUARD + 4 * i;
        uint32_t expected = GUARD;
        if (address >= SAR_PRIMARY_RAM && address < SAR_PRIMARY_RAM + SAR_PRIMARY_BYTES)
            expected = tag((SAR_PRIMARY_LOCAL + address - SAR_PRIMARY_RAM) / 4);
        if (address >= SAR_NEXT_RAM && address < SAR_NEXT_RAM + SAR_NEXT_BYTES)
            expected = tag((SAR_NEXT_LOCAL + address - SAR_NEXT_RAM) / 4);

        const uint32_t actual = ram[i];
        if (actual == tag(SAR_NEXT_LOCAL / 4))
            r->next_tag_addr = address;
        if (actual != expected) {
            if (!r->ram_errors) {
                r->first_wrong = address;
                r->wrong_word = actual;
            }
            ++r->ram_errors;
        }
    }

    for (unsigned i = 0; i < LOCAL_WORDS; ++i)
        r->local_errors += dmem[i] != tag(i);
    for (unsigned i = 0; i < NEXT_WORDS; ++i) {
        r->intended[i] = ram[(SAR_NEXT_RAM - START_GUARD) / 4 + i];
        r->after_primary[i] = ram[(SAR_PRIMARY_RAM + SAR_PRIMARY_BYTES - START_GUARD) / 4 + i];
    }
    if (r->ram_errors || r->next_tag_addr != SAR_NEXT_RAM)
        r->flags |= BAD_RAM;
    if (r->local_errors)
        r->flags |= BAD_LOCAL;
}

static bool has_owner(const struct snapshot *s, unsigned fifo)
{
    return (s->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | FIFO)) ==
           (SP_STATUS_HALTED | fifo);
}

static bool primary_cursor(const struct snapshot *s, bool drained)
{
    if (drained)
        return s->dram == SAR_PRIMARY_RAM + SAR_PRIMARY_BYTES &&
               s->mem == SAR_PRIMARY_LOCAL + SAR_PRIMARY_BYTES;
    /* DRAM and MEM are separate reads. A parcel can advance between them. */
    return s->dram - SAR_PRIMARY_RAM <= SAR_PRIMARY_BYTES &&
           s->mem - SAR_PRIMARY_LOCAL <= SAR_PRIMARY_BYTES &&
           !((s->dram | s->mem) & 7u);
}

static bool advances(const struct snapshot *previous, const struct snapshot *next)
{
    return next->dram > previous->dram && next->mem > previous->mem;
}

/* Compare the cursor with the active transfer when a new address is offered. An
 * address intended for a later request must be distinguished from progress of the
 * current one. */
static void check_offer(struct row *r)
{
    const bool compact = r->mode == SAR_COMPACT;
    const bool drained = r->mode == SAR_DRAINED;
    const bool queued = r->mode < SAR_LATE_LENGTH;
    const unsigned busy = SP_STATUS_DMA_BUSY;
    const struct trace *t = &r->trace;
    if (!t->done || t->mode != r->mode || !has_owner(&t->before[0], drained ? 0 : busy) ||
        (!compact && (!has_owner(&t->before[1], drained ? 0 : busy) ||
                      !has_owner(&t->before[2], queued ? busy : 0))) ||
        (queued && !has_owner(&t->after, FIFO)) ||
        (!queued && (t->after.status & SP_STATUS_DMA_FULL)))
        r->flags |= BAD_OFFER;

    if (!primary_cursor(&t->before[0], drained) ||
        (!compact && (!primary_cursor(&t->before[1], drained) ||
                      !primary_cursor(&t->before[2], !queued))) ||
        (!compact && !drained && !advances(&t->before[0], &t->before[1])) ||
        (r->mode == SAR_SPREAD && !advances(&t->before[1], &t->before[2])) ||
        (queued && !primary_cursor(&t->after, false)))
        r->flags |= BAD_CURSOR;
}

static void trial(struct row *r)
{
    if ((sp[4] & (SP_STATUS_HALTED | SP_STATUS_BROKE | FIFO)) != SP_STATUS_HALTED || (*mi & 1u)) {
        r->flags = BAD_SETUP;
        return;
    }
    stage(r->mode);
    r->ri_before = *ri;
    typedef void (*worker)(struct trace *);
    ((worker)SAR_CODE)(&SAR_WORK);

    const uint32_t start = TICKS_READ();
    uint32_t status;
    do {
        status = sp[4];
        if (!(status & FIFO))
            break;
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    r->drain[0] = start;
    r->drain[1] = TICKS_READ();
    r->ri_after = *ri;
    r->trace = SAR_WORK;
    r->terminal[0] = status;
    r->terminal[1] = sp[1];
    r->terminal[2] = sp[0];
    r->terminal[3] = sp[2];
    r->terminal[4] = sp[3];
    r->mi = *mi;

    if (((r->ri_before ^ r->ri_after) & ~RI_BANK) || !(r->ri_before & RI_ENABLE))
        r->flags |= BAD_SETUP;
    check_offer(r);
    if (status & FIFO) {
        r->flags |= BAD_DRAIN;
        return;
    }
    if ((status & (SP_STATUS_HALTED | SP_STATUS_BROKE)) != SP_STATUS_HALTED || (r->mi & 1u) ||
        r->terminal[1] != SAR_NEXT_RAM + SAR_NEXT_BYTES ||
        r->terminal[2] != SAR_NEXT_LOCAL + SAR_NEXT_BYTES ||
        r->terminal[3] != 0xff8 || r->terminal[4] != 0xff8)
        r->flags |= BAD_TERMINAL;
    guard_payload(r);
}

static void active_address(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();

    C0_WRITE_STATUS(status & ~1u);
    struct report *const p = &SAR_REPORT;
    *p = (struct report){
        .magic = MAGIC, .version = 1, .parameter = accu_test_argument(), .expected = ROWS,
        .stride = sizeof(struct row), .code = SAR_CODE, .primary_pc = pc(sar_start),
        .compact_pc = pc(sar_compact), .mem_pc = pc(sar_mem), .dram_pc = pc(sar_dram), .length_pc = pc(sar_length),
        .first_local = SAR_PRIMARY_LOCAL, .first_ram = SAR_PRIMARY_RAM, .first_bytes = SAR_PRIMARY_BYTES,
        .next_local = SAR_NEXT_LOCAL, .next_ram = SAR_NEXT_RAM, .next_bytes = SAR_NEXT_BYTES,
        .guard_lo = START_GUARD, .guard_hi = END_GUARD,
    };

    const size_t bytes = (uintptr_t)sar_end - (uintptr_t)sar_image;
    if (accu_refresh_devices_busy() || bytes > SAR_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->control = vi[0];
    p->horizontal = vi[9];
    p->vertical = vi[10];
    p->initial_ri = *ri;

    if (p->control || p->horizontal || p->vertical != 0x03ff0000 || !(p->initial_ri & RI_ENABLE)) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    accu_install_code((void *)SAR_CODE, sar_image, bytes);
    for (unsigned i = 0; i < ROWS; ++i) {
        const unsigned visit = (i / MODES) ^ p->parameter;
        const unsigned j = i % MODES;
        struct row *const r = &p->rows[p->count++];
        r->visit = visit;
        r->mode = visit ? MODES - 1 - j : j;
        trial(r);
        p->flags |= r->flags;

        if (r->flags & (BAD_SETUP | BAD_DRAIN))
            break;
    }
finish:
    accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, p, offsetof(struct report, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Reverse visit first"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2525 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_active_address_tests) = {
    {ID, "rsp.dma.active-address-retention", active_address, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2525},
    {0},
};
