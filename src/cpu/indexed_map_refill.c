#include "indexed_map_refill_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { ID = 2846, MAGIC = 0x494d5231, PHASES = 6, LINES = 4, GEOMETRIES = 2 };
enum { INTEGER, MTC0, WRITE_TLB, BODIES };
enum { RESIDENT, LAST_COLD, FIRST_FOLLOWER_COLD, FOLLOWERS_COLD, BODY_COLD, RETURN_COLD, STATES };
enum { ROWS = GEOMETRIES * BODIES * STATES * PHASES, RI_ENABLE = 1 << 17, RI_BANK = 1 << 16 };
enum { BAD_SETUP = 1, BAD_REFRESH = 2, BAD_TAG = 4, BAD_STAMP = 8, BAD_CP0 = 16, BAD_RESTORE = 32 };

#define HI_MASK UINT64_C(0xc00000ffffffe0ff)
#define WORK (*(struct work *)IMR_LIVE)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

struct entry {
    uint64_t hi;
    uint32_t lo0, lo1, mask, index;
};

struct work {
    uint32_t origin, hi, restore_hi, edge_lo, edge_hi, ri, prime, ready, taglo, taghi;
    uint32_t before[LINES], after[LINES], open[3], entry[3], leave[3], close[3];
};

struct row {
    uint32_t geometry, body, state, phase, ri_before, flags, stage_index, mapped_hi;
    int32_t to_entry, in_body, to_close, entry_slot, return_slot;
    struct work work;
};

struct packet {
    uint32_t magic, version, parameter, rows, flags, restored, origin, hi, slot;
    uint32_t runner, same, cross, close, elapsed, initial_ri, final_ri;
    struct entry prior_cp0, prior_tlb, final_cp0, final_tlb, failed_cp0, failed_tlb;
    struct row row[ROWS];
};

static const uint8_t warm[] = {15, 11, 13, 9, 8, 7};
static const uint32_t sites[] = {IMR_SAME, IMR_CROSS};
static volatile const uint32_t *const ri = (void *)0xa4700010;
static struct entry caller, original;
static bool borrowed, video_saved;

extern const uint32_t accu_imr_runner[], accu_imr_integer[], accu_imr_cp0[], accu_imr_tlbwi[];
static const uint32_t *const bodies[] = {accu_imr_integer, accu_imr_cp0, accu_imr_tlbwi};

_Static_assert(IMR_RUNNER == ACCU_SCRATCH_BASE + ACCU_cache_probe_arena_OFFSET &&
               IMR_RUNNER + IMR_RUNNER_BYTES < IMR_SAME - IMR_PRIME_OFFSET &&
               IMR_SAME + IMR_BODY_BYTES < IMR_CROSS - IMR_PRIME_OFFSET &&
               IMR_CROSS + IMR_BODY_BYTES < IMR_LIVE &&
               IMR_LIVE + IMR_LIVE_BYTES <= IMR_RUNNER + ACCU_cache_probe_arena_BYTES &&
               IMR_LIVE + IMR_LIVE_BYTES - IMR_RUNNER < 0x4000 &&
               (IMR_CROSS & 0xfff) == 0xfe0 && !(IMR_SAME & 31),
               "All runner and worker lines occupy distinct I-cache indices");
_Static_assert(sizeof(struct work) == IMR_LIVE_BYTES && offsetof(struct work, origin) == IMR_ORIGIN &&
               offsetof(struct work, ri) == IMR_RI && offsetof(struct work, before) == IMR_BEFORE &&
               offsetof(struct work, open) == IMR_OPEN && offsetof(struct work, close) == IMR_CLOSE &&
               sizeof(struct entry) == 24 && sizeof(struct row) == 172 && offsetof(struct packet, row) == 208 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "Indexed-map wire and assembly layout");

static struct entry read_regs(void)
{
    struct entry e;
    __asm__ volatile("dmfc0 %0,$10; mfc0 %1,$2; mfc0 %2,$3; mfc0 %3,$5; mfc0 %4,$0"
                     : "=r"(e.hi), "=r"(e.lo0), "=r"(e.lo1), "=r"(e.mask), "=r"(e.index)
                     :: "memory");
    return e;
}

static void regs(const struct entry *e)
{
    __asm__ volatile("dmtc0 %0,$10; mtc0 %1,$2; mtc0 %2,$3; mtc0 %3,$5; mtc0 %4,$0; nop; nop; nop"
                     :: "r"(e->hi), "r"(e->lo0), "r"(e->lo1), "r"(e->mask), "r"(e->index) : "memory");
}

static struct entry read_tlb(unsigned index)
{
    __asm__ volatile("mtc0 %0,$0; nop; nop; nop; tlbr; nop; nop; nop; nop"
                     :: "r"(index) : "memory");
    return read_regs();
}

static void write_tlb(const struct entry *e)
{
    regs(e);
    __asm__ volatile("tlbwi; nop; nop; nop" ::: "memory");
}

static bool same_entry(const struct entry *a, const struct entry *b)
{
    return a->hi == b->hi && a->lo0 == b->lo0 && a->lo1 == b->lo1 &&
           a->mask == b->mask && a->index == b->index;
}

static bool same_mapping(const struct entry *actual, struct entry expected)
{
    /* TLBR can expose power-on VPN bits hidden by PageMask. TLBWI
       canonicalizes those bits. Preserve the effective tag, both
       EntryLo words and PageMask as well as the full CP0 staging state. */
    expected.hi &= ~(uint64_t)expected.mask;
    return same_entry(actual, &expected);
}

static void restore(void)
{
    if (borrowed) {
        borrowed = false;
        write_tlb(&original);
        const struct entry slot = read_tlb(IMR_SLOT);
        regs(&caller);
        const struct entry staged = read_regs();
        PACKET.final_tlb = slot;
        PACKET.final_cp0 = staged;
        PACKET.restored = same_mapping(&slot, original) && same_entry(&staged, &caller);
        if (!PACKET.restored)
            PACKET.flags |= BAD_RESTORE;
    }
    if (video_saved) {
        video_saved = false;
        accu_probe_restore_video();
    }
}

static uint32_t vacant_hi(void)
{
    /* The largest pair spans 32 MiB. Among 33 candidates on distinct
       32 MiB boundaries, 32 entries cannot cover every candidate.
       Exclude matches even for invalid entries and unrelated ASIDs. */
    const uint32_t base = 0x04000000, stride = 0x02000000;
    uint64_t occupied = 0;
    for (unsigned i = 0; i < 32; ++i) {
        const struct entry e = read_tlb(i);
        if (i == IMR_SLOT)
            original = e;
        const uint64_t tag = ~((uint64_t)e.mask | UINT64_C(0x1fff));
        for (unsigned candidate = 0; candidate <= 32; ++candidate)
            if (!((e.hi ^ (base + (uint64_t)candidate * stride)) & tag))
                occupied |= UINT64_C(1) << candidate;
    }
    for (unsigned i = 0; i <= 32; ++i)
        if (!(occupied & (UINT64_C(1) << i)))
            return (base + i * stride) | (caller.hi & 0xffu);
    return 0;
}

static bool tag_matches(uint32_t tag, uint32_t address)
{
    return (tag & 0xffffffc0u) == (((address & 0x1ffff000u) >> 4) | 0x80u);
}

static int32_t clocks(uint32_t start, unsigned start_half, uint32_t stop, unsigned stop_half)
{
    return 2 * (int32_t)(stop - start) + (int32_t)stop_half - (int32_t)start_half;
}

static unsigned grade(struct row *r, bool taglo_witness)
{
    const struct work *s = &r->work;
    unsigned flags = 0;
    if (!s->ready || s->prime != IMR_PRIME || s->edge_hi - s->edge_lo > 96 ||
            s->open[0] - s->edge_hi < IMR_AGE || s->open[0] - s->edge_hi > IMR_AGE + 128 ||
            (s->ri & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
            ((s->ri ^ r->ri_before) & ~(uint32_t)RI_BANK))
        flags |= BAD_REFRESH;

    for (unsigned i = 0; i < LINES; ++i) {
        const uint32_t address = i == 3 ? IMR_RUNNER + IMR_CLOSE_OFF : sites[r->geometry] + 32 * i;
        if (tag_matches(s->before[i], address) != ((warm[r->state] >> i) & 1) ||
                !tag_matches(s->after[i], address))
            flags |= BAD_TAG;
    }

    const unsigned opening = s->open[1] - s->open[0];
    const unsigned entry = s->entry[1] - s->entry[0];
    const unsigned leave = s->leave[1] - s->leave[0];
    const unsigned closing = s->close[1] - s->close[0];
    if (opening < 1 || opening > 2 || entry > 1 || leave > 1 || closing > 1 ||
            s->entry[2] - s->entry[0] != 1 || s->close[2] - s->close[0] != 1 ||
            s->entry[0] - s->open[0] > 1024 || s->leave[0] - s->entry[0] > 1024 ||
            s->close[0] - s->leave[0] > 1024 || s->open[2] - s->open[0] > 1024 ||
            (!taglo_witness && s->leave[2] - s->leave[0] > 1024) ||
            2 * ((s->open[0] + 4 - s->origin) % 3) + opening - 1 != r->phase)
        return flags | BAD_STAMP;

    /* Infer halves using only reads on an already entered line. Cold
       targets can delay the execution or publication of a delay-slot
       read itself. Retain the slot discrepancies without using those
       reads to date either nominal branch departure. */
    r->to_entry = clocks(s->open[0], opening - 1, s->entry[0], entry) - 8;
    r->in_body = clocks(s->entry[0], entry, s->leave[0], leave) + 3;
    r->to_close = clocks(s->leave[0], leave, s->close[0], closing) - 3;
    r->entry_slot = (int32_t)(s->open[2] - (s->open[0] + 4));
    if (!taglo_witness)
        r->return_slot = (int32_t)(s->leave[2] - (s->leave[0] + (leave + 3) / 2));
    return flags;
}

static void measure(struct row *r)
{
    const uint32_t address = sites[r->geometry];
    write_tlb(&original);
    regs(&caller);
    r->ri_before = *ri;
    WORK = (struct work){.origin = PACKET.origin, .hi = PACKET.hi, .restore_hi = caller.hi};
    ((void (*)(struct work *, uint32_t, uint32_t, uint32_t))IMR_RUNNER)(&WORK, address, warm[r->state], r->phase);
    r->work = WORK;
    r->flags = grade(r, false);

    const struct entry staged = read_regs();
    const struct entry mapped = read_tlb(IMR_SLOT);
    const struct entry installed = {.hi = PACKET.hi, .lo0 = IMR_LO, .lo1 = IMR_LO, .index = IMR_SLOT};
    const struct entry expected = r->body == INTEGER ? caller : (struct entry){
        .hi = (uint64_t)(int64_t)(int32_t)caller.hi & HI_MASK, .lo0 = IMR_LO, .lo1 = IMR_LO, .index = IMR_SLOT,
    };
    if (!same_entry(&staged, &expected) || !same_mapping(&mapped, r->body == WRITE_TLB ? installed : original)) {
        if (!(PACKET.flags & BAD_CP0)) {
            PACKET.failed_cp0 = staged;
            PACKET.failed_tlb = mapped;
        }
        r->flags |= BAD_CP0;
    }
    r->stage_index = staged.index;
    r->mapped_hi = mapped.hi;
}

static void score(struct accu_result *result, const struct row *r)
{
    /* Extra body clocks relative to the resident sequence. These
       include the phase feedback of a cold entry or follower on
       the next fetch. TLBWI uses the same cuts as the MTC0 body. */
    static const uint8_t refill[GEOMETRIES][2][STATES][3] = {
        [0][0] = {
            [LAST_COLD] = {44, 43, 43}, [FIRST_FOLLOWER_COLD] = {43, 43, 44},
            [FOLLOWERS_COLD] = {86, 86, 87}, [BODY_COLD] = {86, 86, 86},
        },
        [0][1] = {
            [LAST_COLD] = {43, 44, 43}, [FIRST_FOLLOWER_COLD] = {43, 43, 44},
            [FOLLOWERS_COLD] = {87, 86, 88}, [BODY_COLD] = {86, 87, 87},
        },
        [1][0] = {
            [LAST_COLD] = {51, 50, 51}, [FIRST_FOLLOWER_COLD] = {50, 51, 51},
            [FOLLOWERS_COLD] = {93, 94, 94}, [BODY_COLD] = {94, 93, 93},
        },
        [1][1] = {
            [LAST_COLD] = {51, 51, 50}, [FIRST_FOLLOWER_COLD] = {50, 51, 51},
            [FOLLOWERS_COLD] = {93, 95, 94}, [BODY_COLD] = {95, 93, 93},
        },
    };
    const bool cp0 = r->body != INTEGER;
    const unsigned phase = r->phase % 3;
    const int entry_fill = r->state == BODY_COLD ? 43 + (phase == 1) : 0;
    const int return_fill = r->state == RETURN_COLD ? 50 + (phase != 2) : 0;
    const int entry = 1 + entry_fill;
    const int body = 23 + 6 * cp0 + refill[r->geometry][cp0][r->state][phase];
    const int close = 1 + return_fill;
    const int entry_slot = (entry_fill + (r->phase & 1)) / 2;
    const int return_slot = (return_fill + ((r->phase + entry + body) & 1)) / 2;

    accu_timing_check(result, r->to_entry, entry, entry);
    accu_timing_check(result, r->in_body, body, body);
    accu_timing_check(result, r->to_close, close, close);
    accu_timing_check(result, 2 * r->entry_slot, 2 * entry_slot, 2 * entry_slot);
    accu_timing_check(result, 2 * r->return_slot, 2 * return_slot, 2 * return_slot);
}

#include "indexed_map_issue.inc"

static void indexed_map_refill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned parameter = accu_test_argument();
    if (parameter == IMC_FORWARD || parameter == IMC_REVERSE) {
        imc_test(result, parameter);
        return;
    }
    const uint32_t started = TICKS_READ();
    struct packet *p = &PACKET;
    memset(p, 0, sizeof *p);
    p->magic = MAGIC;
    p->version = 2;
    p->parameter = parameter;
    p->slot = IMR_SLOT;
    p->runner = IMR_RUNNER;
    p->same = IMR_SAME;
    p->cross = IMR_CROSS;
    p->close = IMR_RUNNER + IMR_CLOSE_OFF;
    p->initial_ri = *ri;
    accu_on_cleanup(restore);
    accu_probe_save_video();
    video_saved = true;
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    caller = read_regs();
    p->hi = vacant_hi();
    borrowed = true;
    p->prior_cp0 = caller;
    p->prior_tlb = original;
    if (!p->hi) {
        p->flags = BAD_SETUP;
        goto done;
    }

    accu_install_code((void *)IMR_RUNNER, accu_imr_runner, IMR_RUNNER_BYTES);
    for (unsigned i = 0; i < ROWS; ++i) {
        const unsigned cell = p->parameter ? ROWS - 1 - i : i;
        struct row *const r = &p->row[p->rows++];
        r->phase = cell % PHASES;
        r->state = cell / PHASES % STATES;
        r->geometry = cell / (PHASES * STATES) % GEOMETRIES;
        r->body = cell / (PHASES * STATES * GEOMETRIES);

        if (i % (PHASES * STATES) == 0) {
            const uint32_t address = sites[r->geometry];
            *(volatile uint32_t *)UncachedAddr(address - IMR_PRIME_OFFSET) = IMR_PRIME;
            accu_install_code((void *)address, bodies[r->body], IMR_BODY_BYTES);
        }
        measure(r);
        p->flags |= r->flags;
    }

done:
    restore();
    p->final_ri = *ri;
    p->elapsed = TICKS_READ() - started;
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->rows * sizeof *p->row);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->rows; ++i)
            score(result, &p->row[i]);
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Reverse the complete phase and residency matrix"},
    {IMC_FORWARD, IMC_REVERSE, 1, "Isolated and paired resident MTC0 issue in reciprocal orders"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2846 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_indexed_map_refill_tests) = {
    {ID, "cpu.cp0.indexed-map-refill (CPU clocks)", indexed_map_refill,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2846},
    {0},
};
