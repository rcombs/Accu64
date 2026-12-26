#include "test_policy.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_vi.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_bank_progressive_layout.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 1595, MAGIC = 0x52425331, /* RBS1 */
    ANCHORS = 2, TARGETS = 4, PATTERNS = 2, VISITS = 2,
    SHAM = 0, LOAD, STORE, OPERATIONS,
    CELLS = ANCHORS * TARGETS * PATTERNS * OPERATIONS, ROWS = CELLS * VISITS,
    EDGE_CUTS = 3, START_BANKS = 2, EDGE_CELLS = ANCHORS * START_BANKS * 2 * EDGE_CUTS,
    EDGE_ROWS = EDGE_CELLS * VISITS,
    RI = 0xa4700010u, ENABLE = 0x20000, BANK = 0x10000,
    MI = 0xa4300000u, MI_READ = 0x200, MI_SET_READ = 0x2000, MI_CLEAR_READ = 0x1000,
    CHIP = 0xa3f00000u, CHIP_TYPE = 0, CHIP_ID = 4, CHIP_SELECT = 0x20, CHIP_MAKER = 0x24,
    NEC_TYPE = 0xb4190010u, NEC_MAKER = 0x500,
    BAD_SETUP = 1, BAD_TAG = 2, BAD_DATA = 4, BAD_CLOCK = 8, BAD_STATUS = 16,
};

struct bracket { uint32_t lo, word, hi; };
struct sample {
    struct bracket prime, before, op;
    uint32_t drain;
    struct bracket after, reread, final;
    uint32_t i_pre[RBS_READS], i_post[RBS_READS];
};
struct work {
    struct sample sample;
    uint32_t tag[2];
    uint64_t saved[9];
};
struct row {
    uint32_t visit, anchor, target, op, pattern, flags;
    uint32_t ri_before, ri_after, backing, guard;
    struct sample s;
};
struct edge_stamps { uint32_t lo, hi, ri; };
struct edge_sample {
    struct edge_stamps start;
    uint32_t op_lo, drain;
    uint32_t before, before_hi;
    struct edge_stamps edge[2];
    struct bracket after, reread;
    uint32_t end_ri, prime;
};
struct edge_row {
    uint32_t visit, address, op, start_bank, cuts, observed, flags;
    struct edge_sample s;
};
/* Reserve a tail after the original stopped-scanout wire packet. */
#define RBP_TAIL_BYTES 13504
struct packet {
    uint32_t magic, version, stride, count, complete, flags, elapsed;
    uint32_t code, start, access, status, last, port;
    uint32_t memory, type, device, select, maker, mi_before, mi_after;
    uint32_t h_sync, leap, vi_before, vi_after, windows[2];
    uint32_t ri_before, ri_after, busy_before, busy_after;
    uint32_t edge_stride, edge_complete, edge_access, topology;
    struct row rows[ROWS];
    struct edge_row edges[EDGE_ROWS];
    _Alignas(4) uint8_t progressive[RBP_TAIL_BYTES];
};

enum {
    ACCU_bank_status_work_OFFSET = 0x6600, ACCU_bank_status_work_BYTES = 0xc0,
};
#define WORK (*(struct work *)ACCU_SCRATCH(bank_status_work))
#define TRACE (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PHYS(address) ((address) & 0x1fffffffu)
#define PC(symbol) (RBS_CODE + 4 * ((symbol) - rbs_image))

_Static_assert(RBS_CODE == ACCU_SCRATCH_BASE + 0x6000 &&
               RBS_CODE + RBS_CODE_BYTES <= ACCU_SCRATCH_BASE + ACCU_bank_status_work_OFFSET &&
               RBS_ANCHOR >= ACCU_ORIGINAL_OPAQUE_BASE &&
               RBS_ANCHOR + RBS_SCRUB + 16 <= ACCU_ORIGINAL_OPAQUE_BASE + ACCU_ORIGINAL_OPAQUE_BYTES &&
               RBS_OTHER >= ACCU_SCRATCH_BASE &&
               RBS_OTHER + RBS_SCRUB + 16 < ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET &&
               sizeof(struct sample) == 108 && sizeof(struct row) == 148 &&
               offsetof(struct sample, drain) == RBS_DRAIN && offsetof(struct sample, final) == RBS_RETURN_STA &&
               offsetof(struct sample, i_post) == RBS_IPOST && offsetof(struct work, tag) == RBS_SAVE_TAG &&
               offsetof(struct work, saved) == RBS_SAVED && sizeof(WORK) == RBS_WORK_BYTES &&
               RBS_WORK_BYTES <= ACCU_bank_status_work_BYTES && offsetof(struct packet, rows) == 136 &&
               sizeof(struct edge_sample) == RBS_EDGE_BYTES && sizeof(struct edge_row) == 112 &&
               sizeof(TRACE) + 64 <= ACCU_probe_packet_BYTES, "RBS1 fixed sampler, data and packet");

extern const uint32_t rbs_image[], rbs_end[], rbs_sample[], rbs_access[], rbs_status[], rbs_last[];
extern const uint32_t rbs_edge_access[];
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static uint32_t mi_restore;

static void restore_mi(void)
{
    refresh_write(MI, mi_restore);
}

static uint32_t read_chip(unsigned offset, uint32_t mode)
{
    uint32_t value;
    /* Same guarded unicast read sequence as the memory-map fixture.
       Restore normal MI mode before touching stack or report memory. */
    __asm__ volatile("sw %[select],0(%[mi])\n\tsync\n\tlw %[word],0(%[reg])\n\t"
                     "sw %[restore],0(%[mi])\n\tsync"
                     : [word] "=&r"(value)
                     : [select] "r"((mode & 0x7f) | MI_SET_READ), [mi] "r"(MI),
                       [reg] "r"(CHIP + offset), [restore] "r"(mi_restore) : "memory");
    return value;
}

static uint32_t word(unsigned offset)
{
    static const uint32_t data[] = {0x28531c7a, 0x137ee2b5, 0xd59ca386, 0xc522798a};
    return data[offset / sizeof(uint32_t)];
}

static void seed_line(unsigned address)
{
    data_cache_hit_writeback_invalidate((void *)address, 16);
    volatile uint32_t *const ram = UncachedAddr((void *)address);
    for (unsigned i = 0; i < 4; ++i)
        ram[i] = word(i * sizeof *ram);
}

static void install(unsigned pc, uint32_t instruction)
{
    *(volatile uint32_t *)UncachedAddr((void *)pc) = instruction;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)pc, 4);
}

static unsigned check_row(const struct row *r)
{
    const struct sample *const s = &r->s;
    const unsigned offset = r->pattern * 8;
    const uint32_t expected = word(offset);
    unsigned flags = 0;
    for (unsigned i = 0; i < RBS_READS; ++i) {
        const uint32_t pc = TRACE.start + 32 * i;
        const uint32_t tag = ((PHYS(pc) & ~0xfffu) >> 4) | 0x80;

        if ((s->i_pre[i] & 0x0fffffc0u) != tag || (s->i_post[i] & 0x0fffffc0u) != tag)
            flags |= BAD_TAG;
    }
    if (s->prime.word != expected || s->op.word != (r->op == LOAD ? expected : RBS_SENTINEL) ||
        s->reread.word != expected || r->backing != expected || r->guard != word(12))
        flags |= BAD_DATA;
    if (s->prime.hi - s->prime.lo > 256 || s->before.hi - s->before.lo > 128 ||
        s->op.hi - s->op.lo > 256 || s->drain - s->op.hi > 256 ||
        s->after.hi - s->after.lo > 128 || s->reread.hi - s->reread.lo > 256 ||
        s->final.hi - s->final.lo > 128 || s->final.hi - s->prime.lo > 1024)
        flags |= BAD_CLOCK;

    if (((r->ri_after ^ r->ri_before) & ~BANK) || !(r->ri_before & ENABLE))
        flags |= BAD_SETUP;
    return flags;
}

static unsigned dirty_bit(uint32_t physical)
{
    /* AddressSelect zero on the captured version-1 device. The pilot
       establishes these two address bits by writing identical RAM data. */
    return 0x100u << ((physical >> 20) & 1);
}

/* Follow changes in the live bank bit separately from the register write tests. A
 * transition during readback can otherwise look like a successful write. */
static void observe_edges(void)
{
    struct edge_sample *const work = (void *)&WORK;
    unsigned previous_op = OPERATIONS;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned index = 0; index < EDGE_CELLS; ++index) {
            unsigned position = visit ? EDGE_CELLS - 1 - index : index;
            struct edge_row *const row = &TRACE.edges[TRACE.edge_complete];
            memset(row, 0, sizeof *row);
            row->visit = visit;
            row->cuts = position % EDGE_CUTS;
            position /= EDGE_CUTS;
            row->op = LOAD + (position & 1);
            position /= 2;
            row->start_bank = position % START_BANKS;
            row->address = PHYS(position < START_BANKS ? RBS_ANCHOR : RBS_OTHER);
            if (row->op != previous_op) {
                install(TRACE.edge_access, row->op == STORE ? 0xac870000u : 0x8c870000u);
                previous_op = row->op;
            }
            row->observed = ((unsigned (*)(unsigned, struct edge_sample *, unsigned, uint32_t))(RBS_CODE + RBS_EDGE))
                (row->address | 0xa0000000u, work, row->cuts | (row->start_bank << 2), word(0));
            if (row->observed) {
                row->s = *work;
                const struct edge_sample *const s = &row->s;
                if (s->prime != word(0) || s->reread.word != word(0))
                    row->flags |= BAD_DATA;
                if (!!(s->start.ri & BANK) != row->start_bank ||
                    (((s->start.ri ^ s->end_ri) & BANK) != (row->cuts & 1u) * BANK))
                    row->flags |= BAD_CLOCK;
                for (unsigned edge = 0; edge < row->cuts; ++edge) {
                    const uint32_t prior = edge ? s->edge[edge - 1].ri : s->start.ri;
                    if ((prior ^ s->edge[edge].ri) != BANK)
                        row->flags |= BAD_CLOCK;
                }
                /* An intervening refresh at a sample boundary is reported
                   as a phase mismatch. Data corruption is a functional failure. */
                TRACE.flags |= row->flags & BAD_DATA;
            }
            TRACE.edge_complete++;
        }
    }
}

#include "ri_bank_progressive.inc"

_Static_assert(sizeof(struct rbp_packet) <= RBP_TAIL_BYTES, "RBS1 progressive packet tail");

#define PROGRESSIVE (*(struct rbp_packet *)TRACE.progressive)

static void restore(void)
{
    restore_mi();
    accu_probe_restore_video();
    TRACE.vi_after = vi[0];
}

static void capture(struct accu_result *result)
{
    TRACE.elapsed = TICKS_READ() - TRACE.elapsed;
    if (TRACE.vi_before != TRACE.vi_after || TRACE.mi_before != TRACE.mi_after ||
        ((TRACE.ri_before ^ TRACE.ri_after) & ~BANK))
        TRACE.flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, TRACE.flags, 0);
    size_t size = TRACE.complete == ROWS ?
        offsetof(struct packet, edges) + TRACE.edge_complete * sizeof(struct edge_row) :
        offsetof(struct packet, rows) + TRACE.complete * sizeof(struct row);

    if (TRACE.version == 3) {
        const size_t extra = offsetof(struct rbp_packet, rows) + PROGRESSIVE.count * sizeof(struct rbp_row);
        memmove((uint8_t *)&TRACE + size, &PROGRESSIVE, extra);
        size += extra;
    }
    accu_probe_capture(ID, &TRACE, size);
}

static void bank_status(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t memory = get_memory_size();
    if (accu_test_selected_argument == 1 && memory != 0x800000) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&TRACE, 0, offsetof(struct packet, rows));
    TRACE.magic = MAGIC;
    TRACE.version = 2;
    TRACE.stride = sizeof(struct row);
    TRACE.count = ROWS;
    TRACE.elapsed = start;
    TRACE.code = RBS_CODE;
    TRACE.start = PC(rbs_sample);
    TRACE.access = PC(rbs_access);
    TRACE.status = PC(rbs_status);
    TRACE.last = PC(rbs_last);
    TRACE.edge_stride = sizeof(struct edge_row);
    TRACE.edge_access = PC(rbs_edge_access);
    TRACE.port = PHYS(RBS_PORT);
    TRACE.memory = memory;
    TRACE.ri_before = refresh_read(RI);
    TRACE.busy_before = accu_refresh_devices_busy();
    TRACE.vi_before = vi[0];
    TRACE.mi_before = refresh_read(MI) & (0x7f | MI_READ);

    if (TRACE.busy_before || !(TRACE.ri_before & ENABLE)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    mi_restore = (TRACE.mi_before & 0x7f) | (TRACE.mi_before & MI_READ ? MI_SET_READ : MI_CLEAR_READ);
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);
    if (!accu_probe_quiet_ntsc_video() || 4 * (rbs_end - rbs_image) != RBS_CODE_BYTES) {
        TRACE.flags |= BAD_SETUP;
        goto done;
    }
    TRACE.h_sync = vi[7];
    TRACE.leap = vi[8];
    TRACE.windows[0] = vi[9];
    TRACE.windows[1] = vi[10];

    if (vi[0] || TRACE.h_sync != REFRESH_NTSC_TOTAL || TRACE.windows[0] || TRACE.windows[1] != 0x03ff0000u) {
        TRACE.flags |= BAD_SETUP;
        goto done;
    }
    TRACE.type = read_chip(CHIP_TYPE, TRACE.mi_before);
    TRACE.device = read_chip(CHIP_ID, TRACE.mi_before);
    TRACE.select = read_chip(CHIP_SELECT, TRACE.mi_before);
    TRACE.maker = read_chip(CHIP_MAKER, TRACE.mi_before);
    TRACE.topology = TRACE.memory == 0x800000 && TRACE.type == NEC_TYPE && TRACE.maker == NEC_MAKER &&
        TRACE.device == 0 && TRACE.select == 0;
    static const unsigned addresses[] = {
        RBS_ANCHOR, RBS_ANCHOR + RBS_ROW, RBS_OTHER, RBS_OTHER + RBS_ROW,
    };

    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i)
        seed_line(addresses[i]);
    seed_line(RBS_ANCHOR + RBS_SCRUB);
    seed_line(RBS_OTHER + RBS_SCRUB);
    __asm__ volatile("sync" ::: "memory");
    accu_install_code((void *)RBS_CODE, rbs_image, RBS_CODE_BYTES);
    static const uint32_t operations[] = {0, 0x8cd50000u, 0xacc70000u};
    unsigned previous_op = OPERATIONS;
    unsigned observed_stores = 0;

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned index = 0; index < CELLS; ++index) {
            const unsigned position = visit ? CELLS - 1 - index : index;
            const unsigned pattern = position % PATTERNS;
            const unsigned op = position / PATTERNS % OPERATIONS;
            const unsigned target = position / (PATTERNS * OPERATIONS) % TARGETS;
            const unsigned anchor = position / (PATTERNS * OPERATIONS * TARGETS);
            const unsigned anchor_line = addresses[anchor * 2];
            const unsigned target_line = addresses[target ^ (anchor * 2)];
            const unsigned prime = 0xa0000000u | PHYS(anchor_line + pattern * 8);
            const unsigned pointer = 0xa0000000u | PHYS(target_line + pattern * 8);
            struct row *const r = &TRACE.rows[TRACE.complete];
            r->visit = visit;
            r->anchor = PHYS(prime);
            r->target = PHYS(pointer);
            r->op = op;
            r->pattern = pattern;
            r->flags = 0;
            if (op != previous_op) {
                install(TRACE.access, operations[op]);
                previous_op = op;
            }
            r->ri_before = refresh_read(RI);
            ((void (*)(unsigned, struct work *, unsigned, uint32_t))RBS_CODE)
                (prime, &WORK, pointer, word(pattern * 8));
            r->ri_after = refresh_read(RI);
            r->s = WORK.sample;
            r->backing = refresh_read(pointer);
            r->guard = refresh_read((pointer & ~15u) + 12);
            r->flags = check_row(r);
            if (TRACE.topology) {
                const unsigned dirty = dirty_bit(r->target);
                const unsigned set = ~r->s.before.word & r->s.after.word;
                if (op == STORE && (set & dirty))
                    observed_stores |= 1u << (anchor * TARGETS + target);
                if (op != STORE && (set & 0x300u))
                    r->flags |= BAD_STATUS;
            }
            TRACE.flags |= r->flags;
            TRACE.complete++;
        }
    }

    if (TRACE.topology) {
        if (observed_stores != (1u << (ANCHORS * TARGETS)) - 1)
            TRACE.flags |= BAD_STATUS;
        observe_edges();
    }
    if (TRACE.memory == 0x800000) {
        TRACE.version = 3;
        observe_progressive(&PROGRESSIVE, accu_test_selected_argument == 1);
        TRACE.flags |= PROGRESSIVE.flags;
    }
done:
    TRACE.busy_after = accu_refresh_devices_busy();
    TRACE.ri_after = refresh_read(RI);
    TRACE.mi_after = refresh_read(MI) & (0x7f | MI_READ);

    if (TRACE.busy_after)
        TRACE.flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Progressive successor read controls"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_ri_bank_status = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ri_bank_status_tests) = {
    {ID, "ri.bank-status-read-only", bank_status, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_ri_bank_status},
    {0},
};
