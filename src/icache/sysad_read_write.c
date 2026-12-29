#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sysad_read_write_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4062, MAGIC = 0x53525731, /* SRW1 */
    FORWARD = 1, REVERSE = 2, PHASES = 6,
    RAM = 0xa01b0a00, DMEM = 0xa4000a00, MI_VERSION_ADDR = 0xa4300004,
    SP_STATUS_ADDR = 0xa4040010, PEER = 0xa0201a00,
    VERSION_WORD = 0x02020102, PEER_SEED = 0x97c26815, RAM_SEED = 0x128a4fc3,
    RI_BANK = 0x10000, RI_NTSC_REFRESH = 0x007e3634, LAST_QUIET_AGE = 752,
    BAD_SETUP = 1, BAD_OPEN = 2, BAD_CACHE = 4, BAD_WORD = 8, BAD_RESTORE = 16,
    BAD_MATCH = 32,
};
enum { TO_RAM, TO_DMEM, SINKS };
enum { ALU, MI, SP, READS };
enum { ISOLATED, EARLY, LATE, WITNESSES };
enum { SHAM, STORE, WRITES };

static const uint8_t gaps[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, SRW_QUIET_GAP};
static const uint8_t compact_gaps[] = {0, 1, SRW_QUIET_GAP};
enum { VISITS = PHASES * READS * (1 + WRITES * (WITNESSES - 1)),
       ROWS = SINKS * sizeof gaps * VISITS };

struct live {
    uint32_t origin, phase, sink, first, prime[2], bank[4], stamp[6], words[2], seeds[2];
    uint32_t tags[SRW_TAG_LINES];
};
struct row {
    uint32_t sink, gap, first, write, witness, phase, flags;
    uint32_t bank[4], stamp[6], words[2], seeds[2], bad_tags, settled[6];
};
struct packet {
    uint32_t magic, version, stride, expected, count, flags, profile, origin;
    uint32_t code, store, early, late, elapsed, pending_before, pending_after, sp_status;
    uint32_t saved_dmem[6], saved_vi[14];
    struct row rows[ROWS];
};

#define CODE ((void *)SRW_CODE)
#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(SRW_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               sizeof LIVE <= ACCU_cop1_zero_live_BYTES && sizeof PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct live, prime) == SRW_PRIME && offsetof(struct live, bank) == SRW_BANK &&
               offsetof(struct live, stamp) == SRW_STAMP && offsetof(struct live, words) == SRW_VALUE &&
               offsetof(struct live, seeds) == SRW_SEEDS && offsetof(struct live, tags) == SRW_TAGS &&
               sizeof(struct row) == 112 && offsetof(struct packet, rows) == 144,
               "SRW1 scratch and packet layout");
_Static_assert((RAM ^ PEER) & 0x100000 &&
               (RAM & 0x7ff) == (PEER & 0x7ff) &&
               (RAM & 0x9fffffffu) - 16 >= ACCU_SCRATCH_BASE &&
               (PEER & 0x9fffffffu) + 16 <= ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES,
               "SRW1 primed scratch rows");

extern const uint32_t accu_srw_image[], accu_srw_end[], accu_srw_store[];
extern const uint32_t accu_srw_early[], accu_srw_late[], accu_srw_ops[];

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const mi_pending = (void *)0xa4300008u;

static volatile uint32_t *word(unsigned address)
{
    return (void *)(uintptr_t)address;
}

static unsigned half(const uint32_t *stamp)
{
    return stamp[1] - stamp[0] - 1;
}

static int clocks(const struct row *r)
{
    return (int)(2 * (r->stamp[3] - r->stamp[0]) + half(r->stamp + 3) - half(r->stamp));
}

static void install(unsigned gap, unsigned first, unsigned write, unsigned witness, unsigned bytes)
{
    enum { OP_STORE, OP_FIRST_SHAM, OP_FIRST_READ, OP_WITNESS_SHAM, OP_WITNESS_READ, OP_CONSUME };
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, accu_srw_image, bytes);
    const ptrdiff_t store = accu_srw_store - accu_srw_image;
    image[store - gap - 1] = accu_srw_ops[first == ALU ? OP_FIRST_SHAM : OP_FIRST_READ];
    if (write == STORE)
        image[store] = accu_srw_ops[OP_STORE];
    const uint32_t *slot = witness == LATE ? accu_srw_late : accu_srw_early;
    image[slot - accu_srw_image] = accu_srw_ops[witness ? OP_WITNESS_READ : OP_WITNESS_SHAM];
    image[slot - accu_srw_image + 1] = accu_srw_ops[OP_CONSUME];
    accu_install_code(CODE, image, bytes);
}

static uint32_t initial_word(unsigned index)
{
    return 0xba91083eu ^ (index * 0x01020304u);
}

static unsigned inspect(const struct packet *p, const struct row *r)
{
    const uint32_t *s = r->stamp, *b = r->bank;
    unsigned flags = 0;
    if (half(s) > 1 || half(s + 3) > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + half(s)) % PHASES != r->phase ||
        b[1] - b[0] > 96 || b[2] != (RI_NTSC_REFRESH | RI_BANK) ||
        b[2] != b[3] || s[0] - b[1] < SRW_AGE || s[5] - b[0] > LAST_QUIET_AGE ||
        s[3] - s[0] > 128)
        flags |= BAD_OPEN;
    if (r->bad_tags)
        flags |= BAD_CACHE;

    const uint32_t loaded[] = {0, VERSION_WORD, p->sp_status};
    if (r->words[0] != loaded[r->first] || r->words[1] != (r->witness ? VERSION_WORD : 0) ||
        r->seeds[0] != PEER_SEED || r->seeds[1] != RAM_SEED)
        flags |= BAD_WORD;
    for (unsigned i = 0; i < 6; ++i)
        if (r->settled[i] != (i == 2 && r->write == STORE ? SRW_PATTERN : initial_word(i)))
            flags |= BAD_WORD;
    return flags;
}

static void visit(struct packet *p, unsigned sink, unsigned gap, unsigned first, unsigned write,
                  unsigned witness, unsigned phase)
{
    const unsigned address = sink == TO_RAM ? RAM : DMEM;
    const unsigned read = first == SP ? SP_STATUS_ADDR : MI_VERSION_ADDR;
    volatile uint32_t *const words = word(address) - 2;
    for (unsigned i = 0; i < 6; ++i)
        words[i] = initial_word(i);
    LIVE = (struct live){.origin = p->origin, .phase = phase, .sink = address, .first = read,
        .prime = {PEER, RAM + 16}};
    ((void (*)(struct live *))CODE)(&LIVE);

    struct row *const r = &p->rows[p->count++];
    *r = (struct row){.sink = sink, .gap = gap, .first = first, .write = write, .witness = witness,
        .phase = phase};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->words, LIVE.words, sizeof r->words);
    memcpy(r->seeds, LIVE.seeds, sizeof r->seeds);
    const uint32_t code_tag = ((SRW_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < SRW_TAG_LINES; ++i)
        if ((LIVE.tags[i] & 0x0fffff80u) != code_tag)
            r->bad_tags |= 1u << i;
    for (unsigned i = 0; i < 6; ++i)
        r->settled[i] = words[i];
    r->flags = inspect(p, r);
    p->flags |= r->flags;
}

static unsigned ordered(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static void sweep(struct packet *p, unsigned bytes)
{
    const bool reverse = p->profile == REVERSE;
    const uint8_t *const visits = p->profile ? gaps : compact_gaps;
    const unsigned count = p->profile ? sizeof gaps : sizeof compact_gaps;
    for (unsigned s = 0; s < SINKS; ++s)
        for (unsigned g = 0; g < count; ++g)
            for (unsigned f = 0; f < READS; ++f)
                for (unsigned w = 0; w < WRITES; ++w)
                    for (unsigned t = 0; t < WITNESSES; ++t) {
                        const unsigned sink = ordered(s, SINKS, reverse);
                        const unsigned gap = visits[ordered(g, count, reverse)];
                        const unsigned first = ordered(f, READS, reverse);
                        const unsigned write = ordered(w, WRITES, reverse);
                        const unsigned witness = ordered(t, WITNESSES, reverse);
                        if (witness == ISOLATED && write == STORE)
                            continue;
                        install(gap, first, write, witness, bytes);
                        for (unsigned phase = 0; phase < PHASES; ++phase)
                            visit(p, sink, gap, first, write, witness, ordered(phase, PHASES, reverse));
                    }
}

static int mi_penalty(unsigned phase)
{
    return phase == 2 ? 10 : 11;
}

/* A store with an immediate MI witness pays the store-to-read cost
   observed by SWR1. A witness issued after the store has drained
   pays the isolated MI latency plus the immediate use penalty.
   Charge the first read at its own slot phase and rotate later
   slots by its standalone penalty. */
static int expected_clocks(const struct row *r)
{
    const unsigned first_phase = (r->phase + SRW_STORE_SLOT - r->gap - 1) % 3;
    const int first_cost = r->first == ALU ? 0 : r->first == MI ? mi_penalty(first_phase) :
                           21 + (first_phase == 1);
    const unsigned store_phase = (r->phase + SRW_STORE_SLOT + first_cost) % 3;
    int witness_cost = 0;
    if (r->witness == EARLY && r->write == STORE)
        witness_cost = (r->sink == TO_RAM ? 26 : 20) + (store_phase == 2);
    else if (r->witness != ISOLATED)
        witness_cost = 1 + mi_penalty((store_phase + 1) % 3);
    return SRW_ALU_CLOCKS + first_cost + witness_cost;
}

static bool matched(const struct row *const rows[], const int shifts[], unsigned count)
{
    int low = 0, high = 2 * LAST_QUIET_AGE;
    const uint32_t bank = rows[0]->bank[2];
    for (unsigned i = 0; i < count; ++i) {
        const struct row *const r = rows[i];
        if (r->bank[2] != bank)
            return false;
        /* Project the BANK-age bracket onto the same slot and retain
           the unknown half of the sampled RI transition. */
        const int shift = (int)half(r->stamp) + shifts[i];
        const int lo = (int)(2 * (r->stamp[0] - r->bank[1])) + shift - 1;
        const int hi = (int)(2 * (r->stamp[0] - r->bank[0])) + shift;
        if (lo > low)
            low = lo;
        if (hi < high)
            high = hi;
    }
    return low <= high;
}

static void score(struct accu_result *result, struct packet *p)
{
    for (unsigned i = 0; i < p->count; i += VISITS) {
        const struct row *cells[READS][WRITES][WITNESSES][PHASES] = {0};
        for (unsigned j = i; j < i + VISITS; ++j) {
            const struct row *const r = &p->rows[j];
            const int expected = expected_clocks(r);
            accu_timing_check(result, clocks(r), expected, expected);
            cells[r->first][r->write][r->witness][r->phase] = r;
        }
        for (unsigned read = MI; read < READS; ++read)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                const struct row *const isolated[] = {
                    cells[ALU][SHAM][ISOLATED][phase], cells[read][SHAM][ISOLATED][phase],
                };
                const int cost = clocks(isolated[1]) - clocks(isolated[0]);
                const int same_start[] = {0, 0};
                if (cost < 0 || !matched(isolated, same_start, 2)) {
                    p->flags |= BAD_MATCH;
                    continue;
                }
                /* A load can move the subsequent store to a different
                   RCP phase or Count half. Match the inferred issue by
                   reindexing the ALU controls with the standalone cost. */
                const unsigned control = (phase + cost) % PHASES;
                const int shifts[] = {0, 0, cost, cost};
                for (unsigned witness = EARLY; witness < WITNESSES; ++witness) {
                    const struct row *const quartet[] = {
                        cells[ALU][SHAM][witness][control], cells[ALU][STORE][witness][control],
                        cells[read][SHAM][witness][phase], cells[read][STORE][witness][phase],
                    };
                    if (!matched(quartet, shifts, 4)) {
                        p->flags |= BAD_MATCH;
                        continue;
                    }
                    const int interaction = clocks(quartet[3]) - clocks(quartet[2]) -
                                            clocks(quartet[1]) + clocks(quartet[0]);
                    accu_timing_check(result, interaction, 0, 0);
                }
            }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void restore(void)
{
    const struct packet *const p = &PACKET;
    for (unsigned i = 0; i < 6; ++i)
        (word(DMEM) - 2)[i] = p->saved_dmem[i];
    accu_probe_restore_video();
}

static void finish(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    for (unsigned i = 0; i < 6; ++i)
        if ((word(DMEM) - 2)[i] != p->saved_dmem[i])
            p->flags |= BAD_RESTORE;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4 && vi[i] != p->saved_vi[i])
            p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;

    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            score(result, p);
    }
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof(struct row));
}

static void sysad_read_write(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct packet *const p = &PACKET;
    const unsigned profile = accu_test_argument();
    const unsigned bytes = 4 * (accu_srw_end - accu_srw_image);
    *p = (struct packet){.magic = MAGIC, .version = 1, .stride = sizeof(struct row), .profile = profile,
        .expected = profile ? ROWS : SINKS * sizeof compact_gaps * VISITS, .elapsed = TICKS_READ(),
        .code = SRW_CODE, .store = SRW_CODE + 4 * (accu_srw_store - accu_srw_image),
        .early = SRW_CODE + 4 * (accu_srw_early - accu_srw_image),
        .late = SRW_CODE + 4 * (accu_srw_late - accu_srw_image)};
    if (bytes > ACCU_cop1_zero_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_NTSC_REFRESH || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(ID, p, offsetof(struct packet, rows));
        return;
    }

    for (unsigned i = 0; i < 14; ++i)
        p->saved_vi[i] = vi[i];
    for (unsigned i = 0; i < 6; ++i)
        p->saved_dmem[i] = (word(DMEM) - 2)[i];
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->pending_before = *mi_pending;
    p->sp_status = *word(SP_STATUS_ADDR);
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 32);
    *word(RAM + 16) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    sweep(p, bytes);
    p->pending_after = *mi_pending;
    if (accu_refresh_devices_busy() || p->pending_after != p->pending_before ||
        *word(SP_STATUS_ADDR) != p->sp_status || vi[0])
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {
    {FORWARD, REVERSE, 1, "SRW1 full read-to-store sweep in reciprocal orders"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4062 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sysad_read_write_tests) = {
    {ID, "cpu.read-to-store-handback (CPU clocks)", sysad_read_write,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4062},
    {0},
};
