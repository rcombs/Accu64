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
    FORWARD = 1, REVERSE = 2, FILL_FORWARD = 3, FILL_REVERSE = 4,
    PORT_FORWARD = 5, PORT_REVERSE = 6, VICTIM_FORWARD = 7, VICTIM_REVERSE = 8, PHASES = 6,
    LOCAL_FORWARD = 0x0d, LOCAL_REVERSE = 0x0e,
    POST_FORWARD = 0x0f, POST_REVERSE = 0x10,
    DIRTY_PEER_FORWARD = 0x17, DIRTY_PEER_REVERSE, DIRTY_OWN_FORWARD, DIRTY_OWN_REVERSE,
    FETCH_SW_PEER_FORWARD = 0x1b, FETCH_SW_PEER_REVERSE, FETCH_SW_OWN_FORWARD, FETCH_SW_OWN_REVERSE,
    FETCH_LW_PEER_FORWARD, FETCH_LW_PEER_REVERSE, FETCH_LW_OWN_FORWARD, FETCH_LW_OWN_REVERSE,
    RAM = 0xa01b0a00, DMEM = 0xa4000a00, MI_VERSION_ADDR = 0xa4300004,
    SP_STATUS_ADDR = SRF_SP_STATUS, PEER = 0xa0201a00, PEER_STORE = PEER + 32,
    PEER_WORD = 0x74e8c361, VICTIM_PEER_WORD = 0x335a6f0c,
    VERSION_WORD = 0x02020102, PEER_SEED = 0x97c26815, RAM_SEED = 0x128a4fc3,
    RI_BANK = 0x10000, RI_NTSC_REFRESH = 0x007e3634, LAST_QUIET_AGE = 752,
    BAD_SETUP = 1, BAD_OPEN = 2, BAD_CACHE = 4, BAD_WORD = 8, BAD_RESTORE = 16,
    BAD_MATCH = 32,
};
enum { TO_RAM, TO_DMEM, SINKS };
enum { ALU, MI, SP, RAM_LW, RAM_LD, HIT_FIRST, HIT_LAST, FILL_FIRST, FILL_LAST, FILL_LD, READS };
enum { ISOLATED, EARLY, LATE, ADJACENT, ADJACENT_SP, ADJACENT_RAM, WITNESSES,
       ADJACENT_VICTIM = WITNESSES, ADJACENT_INTR, ADJACENT_MASK, ADJACENT_RI, VICTIM_PORTS };
enum { SHAM, STORE, STORE_DOUBLE, WRITES };
enum { INVALID, CLEAN, DIRTY = SRV_DIRTY, HIT = SRV_HIT, VICTIM_STATES };
enum { FETCH_HOT = 3, FETCH_COLD, FETCH_FOLLOWERS };

static const uint8_t gaps[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, SRW_QUIET_GAP};
static const uint8_t compact_gaps[] = {0, 1, SRW_QUIET_GAP};
static const uint8_t fill_gaps[] = {0, 1, 2, 3, 4, 5, SRW_QUIET_GAP};
static const uint8_t port_gaps[] = {0, 1, 2, 3, SRW_QUIET_GAP};
static const uint8_t port_reads[] = {ALU, HIT_FIRST, FILL_FIRST, FILL_LD};
static const uint8_t victim_gaps[] = {0, 1, 3, 25, 26, 28, 29, SRW_QUIET_GAP};
static const uint8_t victim_ports[] = {ISOLATED, ADJACENT, ADJACENT_SP, ADJACENT_RAM, ADJACENT_VICTIM};
static const uint8_t local_gaps[] = {0, 25, 26, 27, 28, 29, 30, SRW_QUIET_GAP};
static const uint8_t local_ports[] = {ISOLATED, ADJACENT, ADJACENT_INTR, ADJACENT_MASK, ADJACENT_SP, ADJACENT_RI};
static const uint8_t own_row_gaps[] = {0, 17, 18, 19, 20, 21, 22, 25, SRW_QUIET_GAP};
static const uint8_t own_row_ports[] = {ISOLATED, ADJACENT, ADJACENT_SP};
static const uint32_t line_data[] = {0xe27fa621u, 0x49b10d53u, 0x768c15e4u, 0x385dab79u};
static const uint32_t victim_words[] = {0x980f62b1u, 0x6a4128d3u, 0x55d3ae23u, 0x165bf4d7u};
enum {
    REG_READS = RAM_LW, FILL_READS = FILL_LD,
    VISITS_PER_READ = PHASES * (1 + STORE_DOUBLE * (ADJACENT - 1)),
    REGISTER_ROWS = SINKS * sizeof gaps * REG_READS * VISITS_PER_READ,
    FILL_ROWS = FILL_READS * (sizeof fill_gaps * VISITS_PER_READ + PHASES),
    PORT_ARMS = SINKS + (STORE_DOUBLE + WRITES) * (ADJACENT - EARLY) + WITNESSES - ADJACENT,
    PORT_ROWS = sizeof port_reads * sizeof port_gaps * PHASES * PORT_ARMS,
    VICTIM_ROWS = VICTIM_STATES * sizeof victim_gaps * 2 * sizeof victim_ports * PHASES,
    LOCAL_ROWS = 2 * 2 * PHASES *
                 (sizeof local_gaps * sizeof local_ports + sizeof own_row_gaps * sizeof own_row_ports),
    POST_ROWS = 7 * 3 * (1 + 3 * 3) * PHASES,
    DIRTY_ROWS = 1360,
    FETCH_DENSE = 33,
    FETCH_ROWS = ((FETCH_DENSE + 5) * FETCH_FOLLOWERS + 1) * PHASES,
    DIRTY_CODE_BYTES = ACCU_refresh_field_code_BYTES + 0x100,
    ROWS = FILL_ROWS, BEFORE_GUARD = 0x912db3f7, AFTER_GUARD = 0x6dabb27a,
};

struct data_witness {
    uint32_t tag_before, tag_after, first_high;
};
struct victim_witness {
    struct data_witness data;
    uint32_t backing_before, cached_before, prime;
};
struct post_witness {
    struct victim_witness victim;
    uint32_t dmem[6], demand[6], backing, cached;
};
struct fetch_witness {
    struct post_witness post;
    uint32_t ibefore[2], iafter[2], redirect_tap;
};
struct live {
    uint32_t origin, phase, sink, first, prime[2], bank[4], stamp[6], words[2], seeds[2];
    uint32_t tags[SRW_TAG_LINES];
    uint32_t cache_hit;
    struct victim_witness victim;
    union {
        uint64_t saved_fpr;
        struct { uint32_t post_backing, post_cached; };
    };
    uint32_t settle_tags[SRQ_EXTRA_TAGS];
    uint32_t fetch_cold, ibefore[2], iafter[2], redirect_tap;
};
struct row {
    /* Victim profiles make no store. The local-return profile uses write for the same-row primer. */
    uint32_t sink, gap, first, write, witness, phase, flags;
    uint32_t bank[4], stamp[6], words[2], seeds[2], bad_tags, settled[6];
};
struct packet {
    uint32_t magic, version, stride, expected, count, flags, profile, origin;
    uint32_t code, store, early, late, elapsed, pending_before, pending_after, sp_status;
    uint32_t saved_dmem[6], saved_vi[14];
    union {
        struct {
            struct row rows[ROWS];
            struct data_witness data[ROWS];
        };
        struct {
            struct row victim_rows[VICTIM_ROWS];
            struct victim_witness victim[VICTIM_ROWS];
            uint32_t local_mask[2];
        };
        struct {
            struct row post_rows[POST_ROWS];
            struct post_witness post[POST_ROWS];
        };
        struct {
            struct row dirty_rows[DIRTY_ROWS];
            struct post_witness dirty_post[DIRTY_ROWS];
        };
        struct {
            struct row fetch_rows[FETCH_ROWS];
            struct fetch_witness fetch[FETCH_ROWS];
        };
    };
};

#define CODE ((void *)SRW_CODE)
#define LIVE (*(struct live *)ACCU_SCRATCH(cop1_zero_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(SRW_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               sizeof LIVE <= ACCU_cop1_zero_live_BYTES && sizeof PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct live, prime) == SRW_PRIME && offsetof(struct live, bank) == SRW_BANK &&
               offsetof(struct live, stamp) == SRW_STAMP && offsetof(struct live, words) == SRW_VALUE &&
               offsetof(struct live, seeds) == SRW_SEEDS && offsetof(struct live, tags) == SRW_TAGS &&
               offsetof(struct live, cache_hit) == SRF_CACHE_HIT && offsetof(struct live, settle_tags) == SRQ_TAGS &&
               offsetof(struct live, victim.data.tag_before) == SRF_D_BEFORE &&
               offsetof(struct live, victim.data.tag_after) == SRF_D_AFTER &&
               offsetof(struct live, victim.data.first_high) == SRF_FIRST_HIGH &&
               offsetof(struct live, victim.backing_before) == SRV_BACKING &&
               offsetof(struct live, victim.cached_before) == SRV_CACHED &&
               offsetof(struct live, victim.prime) == SRV_PRIMED && sizeof(struct victim_witness) == 24 &&
               offsetof(struct live, post_backing) == SRP_BACKING && offsetof(struct live, post_cached) == SRP_CACHED &&
               offsetof(struct live, fetch_cold) == SRI_COLD &&
               offsetof(struct live, ibefore) == SRI_I_BEFORE && offsetof(struct live, iafter) == SRI_I_AFTER &&
               offsetof(struct live, redirect_tap) == SRI_REDIRECT_TAP && sizeof(struct fetch_witness) == 100 &&
               ROWS >= REGISTER_ROWS && ROWS >= PORT_ROWS && sizeof(struct data_witness) == 12 &&
               (int)LOCAL_ROWS <= (int)VICTIM_ROWS &&
               sizeof(struct row) == 112 && sizeof(struct post_witness) == 80 &&
               offsetof(struct packet, rows) == 144,
               "SRW1 scratch and packet layout");
_Static_assert((RAM ^ PEER) & 0x100000 &&
               (RAM & 0x7ff) == (PEER & 0x7ff) &&
               (RAM & 0x9fffffffu) - 16 >= ACCU_SCRATCH_BASE &&
               (PEER & 0x9fffffffu) + 48 <= ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES &&
               (PEER & 0x7ffu) + 48 < 0x800 && (PEER_STORE & 7) == 0 &&
               SRF_PEER_WORD < PEER_STORE - 8,
               "SRW1 primed scratch rows");
_Static_assert((SRF_LINE & 15) == 0 &&
               (SRF_LINE & 0x1ffff800u) == (RAM & 0x1ffff800u) &&
               (SRF_LINE & 0x1fffu) + 16 <=
                   ((ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET) & 0x1fffu),
               "SRW1 demand and live D-cache indexes");
_Static_assert((SRV_VICTIM & 0x1fffu) == (SRF_LINE & 0x1fffu) &&
               ((SRV_VICTIM ^ SRV_VICTIM_PEER) & 0x700000u) == 0 &&
               ((SRV_VICTIM ^ SRV_VICTIM_PEER) & 0xff800u) != 0 &&
               ((SRV_VICTIM ^ SRV_VICTIM_OWN) & 0x7ff800u) == 0 &&
               ((SRV_VICTIM ^ SRF_LINE) & 0x700000u) != 0 &&
               ((SRV_VICTIM ^ SRF_PEER_WORD) & 0x700000u) != 0 &&
               SRV_CODE >= ACCU_SCRATCH_BASE &&
               SRV_CODE + SRV_CODE_BYTES == SRW_CODE + ACCU_cop1_zero_code_BYTES,
               "SRW1 replacement index, bank roles and code envelope");

extern const uint32_t accu_srw_image[], accu_srw_end[], accu_srw_store[];
extern const uint32_t accu_srw_early[], accu_srw_late[], accu_srw_ops[];
extern const uint32_t accu_srf_image[], accu_srf_end[], accu_srf_store[];
extern const uint32_t accu_srf_early[], accu_srf_late[], accu_srf_doubleword[];
extern const uint32_t accu_srf_store_doubleword[], accu_srf_witness_address[];
extern const uint32_t accu_srf_sp_address[], accu_srf_ram_address[];
extern const uint32_t accu_srv_image[], accu_srv_end[], accu_srv_store[];
extern const uint32_t accu_srq_image[], accu_srq_end[], accu_srq_demand[], accu_srq_close[];
extern const uint32_t accu_sri_image[], accu_sri_end[], accu_sri_demand[], accu_sri_close[];
extern const uint32_t accu_srv_early[], accu_srv_late[], accu_srv_witness_address[], accu_srv_peer_address[];
extern const uint32_t accu_srv_prime_address[], accu_srv_own_prime[];
extern const uint32_t accu_srv_intr_address[], accu_srv_mask_address[], accu_srv_ri_address[];

struct sampler {
    const uint32_t *image, *end, *store, *early, *late;
    unsigned base;
};
static const struct sampler register_sampler = {
    accu_srw_image, accu_srw_end, accu_srw_store, accu_srw_early, accu_srw_late, SRW_CODE,
};
static const struct sampler fill_sampler = {
    accu_srf_image, accu_srf_end, accu_srf_store, accu_srf_early, accu_srf_late, SRW_CODE,
};
static const struct sampler victim_sampler = {
    accu_srv_image, accu_srv_end, accu_srv_store, accu_srv_early, accu_srv_late, SRV_CODE,
};
static const struct sampler settle_sampler = {
    accu_srq_image, accu_srq_end, accu_srq_demand, accu_srq_demand, accu_srq_close, SRV_CODE,
};
static const struct sampler fetch_sampler = {
    accu_sri_image, accu_sri_end, accu_sri_demand, accu_sri_demand, accu_sri_close, SRI_CODE,
};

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

static bool fill_scope(const struct packet *p)
{
    return p->version > 1;
}

static bool port_scope(const struct packet *p)
{
    return p->version == 4;
}

static bool victim_scope(const struct packet *p)
{
    return p->version == 5 || p->version == 7;
}

static bool doubleword(unsigned first)
{
    return first == RAM_LD || first == FILL_LD;
}

static void install(const struct sampler *sampler, unsigned gap, unsigned first, unsigned write,
                    unsigned witness, bool own_row, unsigned bytes)
{
    enum { OP_STORE, OP_FIRST_SHAM, OP_FIRST_READ, OP_WITNESS_SHAM, OP_WITNESS_READ, OP_CONSUME };
    uint32_t image[SRV_CODE_BYTES / 4];
    memcpy(image, sampler->image, bytes);
    const ptrdiff_t store = sampler->store - sampler->image;
    const uint32_t load = doubleword(first) ? *accu_srf_doubleword :
                          accu_srw_ops[first == ALU ? OP_FIRST_SHAM : OP_FIRST_READ];
    image[store - gap - 1] = load;
    if (write == STORE)
        image[store] = accu_srw_ops[OP_STORE];
    if (write == STORE_DOUBLE)
        image[store] = *accu_srf_store_doubleword;
    if (witness >= ADJACENT_SP) {
        static const uint32_t *const ports[VICTIM_PORTS] = {
            [ADJACENT_SP] = accu_srf_sp_address, [ADJACENT_RAM] = accu_srf_ram_address,
            [ADJACENT_VICTIM] = accu_srv_peer_address, [ADJACENT_INTR] = accu_srv_intr_address,
            [ADJACENT_MASK] = accu_srv_mask_address, [ADJACENT_RI] = accu_srv_ri_address,
        };
        const uint32_t *const address = sampler == &victim_sampler ? accu_srv_witness_address : accu_srf_witness_address;
        memcpy(image + (address - sampler->image), ports[witness], 2 * sizeof *address);
    }
    if (own_row)
        memcpy(image + (accu_srv_prime_address - sampler->image), accu_srv_own_prime, 2 * sizeof *image);
    const uint32_t *slot = witness >= ADJACENT ? sampler->store : witness == LATE ? sampler->late : sampler->early;
    image[slot - sampler->image] = accu_srw_ops[witness ? OP_WITNESS_READ : OP_WITNESS_SHAM];
    image[slot - sampler->image + 1] = accu_srw_ops[OP_CONSUME];
    accu_install_code((void *)(uintptr_t)sampler->base, image, bytes);
}

static uint32_t initial_word(unsigned index)
{
    return 0xba91083eu ^ (index * 0x01020304u);
}

static bool cached_hit(unsigned first)
{
    return first == HIT_FIRST || first == HIT_LAST;
}

static bool demand_tag(uint32_t tag, bool present)
{
    const uint32_t expected = ((SRF_LINE & 0x1ffff000u) >> 4) | 0xc0u;
    return present ? (tag & 0x0fffffc0u) == expected : !(tag & 0xc0u);
}

static bool srw_aperture(uint32_t origin, unsigned phase, const uint32_t *s, const uint32_t *b)
{
    return half(s) <= 1 && half(s + 3) <= 1 && s[2] - s[0] == 3 && s[5] - s[3] == 3 &&
           (2 * ((s[0] - origin) % 3) + half(s)) % PHASES == phase &&
           b[1] - b[0] <= 96 && b[2] == (RI_NTSC_REFRESH | RI_BANK) && b[2] == b[3] &&
           s[0] - b[1] >= SRW_AGE && s[5] - b[0] <= LAST_QUIET_AGE && s[3] - s[0] <= 128;
}

static uint32_t srw_bad_code_tags(void)
{
    const uint32_t code_tag = ((SRW_CODE & 0x1ffff000) >> 4) | 0x80;
    uint32_t wrong = 0;
    for (unsigned i = 0; i < SRW_TAG_LINES; ++i)
        if ((LIVE.tags[i] & 0x0fffff80u) != code_tag)
            wrong |= 1u << i;
    return wrong;
}

static unsigned inspect_window(const struct packet *p, const struct row *r)
{
    unsigned flags = srw_aperture(p->origin, r->phase, r->stamp, r->bank) ? 0 : BAD_OPEN;
    if (r->bad_tags)
        flags |= BAD_CACHE;
    return flags;
}

static unsigned inspect(const struct packet *p, const struct row *r)
{
    unsigned flags = inspect_window(p, r);
    const uint32_t loaded[] = {
        0, VERSION_WORD, p->sp_status, line_data[0], line_data[1],
        line_data[0], line_data[3], line_data[0], line_data[3], line_data[1],
    };
    const uint32_t successor = r->witness == ADJACENT_SP ? p->sp_status :
                               r->witness == ADJACENT_RAM ? PEER_WORD : r->witness ? VERSION_WORD : 0;
    if (r->words[0] != loaded[r->first] || r->words[1] != successor ||
        r->seeds[0] != PEER_SEED || r->seeds[1] != RAM_SEED)
        flags |= BAD_WORD;
    if (fill_scope(p)) {
        const struct data_witness *d = &p->data[r - p->rows];
        const uint32_t high = doubleword(r->first) ? line_data[0] :
                              (loaded[r->first] & 0x80000000u) ? UINT32_MAX : 0;
        if (d->first_high != high)
            flags |= BAD_WORD;
        if (!demand_tag(d->tag_before, cached_hit(r->first)) ||
            !demand_tag(d->tag_after, r->first >= HIT_FIRST))
            flags |= BAD_CACHE;
    }
    for (unsigned i = 0; i < 6; ++i) {
        uint32_t expected = initial_word(i);
        if (i == 2 && r->write)
            expected = r->write == STORE_DOUBLE ? 0 : SRW_PATTERN;
        if (i == 3 && r->write == STORE_DOUBLE)
            expected = SRW_PATTERN;
        if (r->settled[i] != expected)
            flags |= BAD_WORD;
    }
    return flags;
}

static void visit(struct packet *p, unsigned sink, unsigned gap, unsigned first, unsigned write,
                  unsigned witness, unsigned phase)
{
    const unsigned address = sink == TO_RAM ? (port_scope(p) ? PEER_STORE : RAM) : DMEM;
    const uint32_t addresses[] = {
        MI_VERSION_ADDR, MI_VERSION_ADDR, SP_STATUS_ADDR, SRF_LINE | 0x20000000u, SRF_LINE | 0x20000000u,
        SRF_LINE, SRF_LINE + 12, SRF_LINE, SRF_LINE + 12, SRF_LINE,
    };
    volatile uint32_t *const words = word(address) - 2;
    for (unsigned i = 0; i < 6; ++i)
        words[i] = initial_word(i);
    LIVE = (struct live){.origin = p->origin, .phase = phase, .sink = address, .first = addresses[first],
        .prime = {PEER, RAM + 16}, .cache_hit = cached_hit(first)};
    ((void (*)(struct live *))CODE)(&LIVE);

    const unsigned index = p->count++;
    struct row *const r = &p->rows[index];
    *r = (struct row){.sink = sink, .gap = gap, .first = first, .write = write, .witness = witness,
        .phase = phase};
    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->words, LIVE.words, sizeof r->words);
    memcpy(r->seeds, LIVE.seeds, sizeof r->seeds);
    r->bad_tags = srw_bad_code_tags();
    for (unsigned i = 0; i < 6; ++i)
        r->settled[i] = words[i];
    if (fill_scope(p))
        p->data[index] = LIVE.victim.data;
    r->flags = inspect(p, r);
    p->flags |= r->flags;
}

static unsigned ordered(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static bool scheduled(const struct packet *p, unsigned sink, unsigned gap, unsigned write, unsigned witness)
{
    if (witness == ISOLATED)
        return write == SHAM;
    if (port_scope(p))
        return witness >= ADJACENT ? sink == TO_DMEM && write == SHAM : sink == TO_RAM || write < STORE_DOUBLE;
    if (write >= STORE_DOUBLE || witness > ADJACENT)
        return false;
    return witness < ADJACENT || (fill_scope(p) && !gap && write == SHAM);
}

static void sweep(struct packet *p, const struct sampler *sampler, unsigned bytes)
{
    const bool reverse = !(p->profile & 1) && p->profile;
    const bool ports = port_scope(p);
    const bool fill = fill_scope(p);
    const uint8_t *const visits = ports ? port_gaps : fill ? fill_gaps : p->profile ? gaps : compact_gaps;
    const unsigned count = ports ? sizeof port_gaps : fill ? sizeof fill_gaps : p->profile ? sizeof gaps : sizeof compact_gaps;
    const unsigned reads = ports ? sizeof port_reads : fill ? FILL_READS : REG_READS;
    for (unsigned s = 0; s < (fill && !ports ? 1 : SINKS); ++s)
        for (unsigned g = 0; g < count; ++g)
            for (unsigned f = 0; f < reads; ++f)
                for (unsigned w = 0; w < WRITES; ++w)
                    for (unsigned t = 0; t < WITNESSES; ++t) {
                        const unsigned sink = fill && !ports ? TO_DMEM : ordered(s, SINKS, reverse);
                        const unsigned gap = visits[ordered(g, count, reverse)];
                        const unsigned index = ordered(f, reads, reverse);
                        const unsigned first = ports ? port_reads[index] : index;
                        const unsigned write = ordered(w, WRITES, reverse);
                        const unsigned witness = ordered(t, WITNESSES, reverse);
                        if (!scheduled(p, sink, gap, write, witness))
                            continue;
                        install(sampler, gap, first, write, witness, false, bytes);
                        for (unsigned phase = 0; phase < PHASES; ++phase)
                            visit(p, sink, gap, first, write, witness, ordered(phase, PHASES, reverse));
                    }
}

static int mi_penalty(unsigned phase)
{
    return phase == 2 ? 10 : 11;
}

static int read_penalty(unsigned read, unsigned phase)
{
    static const uint8_t penalty[READS][3] = {
        [MI] = {11, 11, 10}, [SP] = {21, 22, 21},
        [RAM_LW] = {32, 32, 31}, [RAM_LD] = {33, 34, 33},
        [FILL_FIRST] = {33, 34, 33}, [FILL_LAST] = {33, 34, 33}, [FILL_LD] = {33, 34, 33},
    };
    return penalty[read][phase];
}

/* Charge the residual against the same phase-reindexed span as the
   no-first-read controls. The late witness sees a cost from an early
   store even though it issues 48 slots later. */
static int fill_penalty(const struct row *r, unsigned phase)
{
    static const uint8_t early_store[][3] = {{3, 3, 3}, {1, 2, 2}, {1, 0, 0}};
    static const uint8_t late_store[][3] = {{3, 3, 3}, {1, 3, 3}, {0, 1, 1}};
    if (r->first < FILL_FIRST || r->gap >= 3 || r->witness == ISOLATED)
        return 0;
    if (r->witness == ADJACENT)
        return phase == 0 ? 2 : 1;
    if (r->write == STORE)
        return (r->witness == EARLY ? early_store : late_store)[r->gap][phase];
    return r->witness == EARLY && r->gap == 0 && phase == 0 ? 2 : 0;
}

/* A store with an immediate MI witness pays the store-to-read cost
   observed by SWR1. A witness issued after the store has drained
   pays the isolated MI latency plus the immediate use penalty.
   Charge the first read at its own slot phase and rotate later
   slots by its standalone penalty. */
static int expected_clocks(const struct row *r)
{
    const unsigned first_phase = (r->phase + SRW_STORE_SLOT - r->gap - 1) % 3;
    const int first_cost = read_penalty(r->first, first_phase);
    const unsigned store_phase = (r->phase + SRW_STORE_SLOT + first_cost) % 3;
    int witness_cost = 0;
    if (r->witness == EARLY && r->write == STORE)
        witness_cost = (r->sink == TO_RAM ? 26 : 20) + (store_phase == 2);
    else if (r->witness != ISOLATED)
        witness_cost = 1 + mi_penalty((store_phase + (r->witness != ADJACENT)) % 3);
    return SRW_ALU_CLOCKS + first_cost + witness_cost + fill_penalty(r, first_phase);
}

static bool matched(const struct row *const rows[], const int shifts[], unsigned count)
{
    int low = 0, high = 2 * LAST_QUIET_AGE;
    if (!rows[0])
        return false;
    const uint32_t bank = rows[0]->bank[2];
    for (unsigned i = 0; i < count; ++i) {
        const struct row *const r = rows[i];
        if (!r || r->bank[2] != bank)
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

/* The archived MI/DMEM waits predict the extra time before the CPU
   can issue the new operation. Apply the target's separately measured
   service at that later phase, including the open DRAM row service. */
static int port_delay(const struct row *r)
{
    if (r->first < FILL_FIRST || r->witness == ISOLATED)
        return 0;
    const int hold = r->write ? 3 : r->witness >= ADJACENT ? 2 : r->witness == EARLY ? 1 : 0;
    const int gap = (int)r->gap;
    return hold > gap ? hold - gap : 0;
}

static int port_expected(const struct row *r)
{
    const unsigned first_phase = (r->phase + SRW_STORE_SLOT - r->gap - 1) % 3;
    const int first = read_penalty(r->first, first_phase);
    const int delay = port_delay(r);
    const unsigned issue = (r->phase + SRW_STORE_SLOT + first + delay) % 3;
    int service = 0;
    switch (r->witness) {
    case ISOLATED:
        break;
    case ADJACENT_SP:
        service = 1 + read_penalty(SP, issue);
        break;
    case ADJACENT_RAM:
        service = 1 + read_penalty(RAM_LW, issue);
        break;
    case ADJACENT:
        service = 1 + mi_penalty(issue);
        break;
    case EARLY:
        if (r->write == STORE_DOUBLE) {
            service = 27 + (issue != 0);
            break;
        }
        if (r->write == STORE) {
            service = (r->sink == TO_RAM ? 26 : 20) + (issue == 2);
            break;
        }
        /* Fall through for a standalone MI_VERSION witness. */
    case LATE:
        service = 1 + mi_penalty((issue + 1) % 3);
        break;
    }
    return SRW_ALU_CLOCKS + first + delay + service;
}

static void score_ports(struct accu_result *result, struct packet *p)
{
    unsigned i = 0;
    while (i < p->count) {
        const struct row *const start = &p->rows[i];
        const struct row *cells[READS][WRITES][WITNESSES][PHASES] = {0};
        do {
            const struct row *r = &p->rows[i++];
            const int expected = port_expected(r);
            accu_timing_check(result, clocks(r), expected, expected);
            cells[r->first][r->write][r->witness][r->phase] = r;
        } while (i < p->count && p->rows[i].sink == start->sink && p->rows[i].gap == start->gap);

        for (unsigned f = 1; f < sizeof port_reads; ++f)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                const unsigned read = port_reads[f];
                const struct row *const isolated[] = {
                    cells[ALU][SHAM][ISOLATED][phase], cells[read][SHAM][ISOLATED][phase],
                };
                const int start_shift[] = {0, 0};
                if (!matched(isolated, start_shift, 2)) {
                    p->flags |= BAD_MATCH;
                    continue;
                }
                const int cost = clocks(isolated[1]) - clocks(isolated[0]);
                if (cost < 0 || cost >= 64) {
                    p->flags |= BAD_MATCH;
                    continue;
                }
                const unsigned control = (phase + cost) % PHASES;
                for (unsigned write = SHAM; write < WRITES; ++write)
                    for (unsigned w = EARLY; w < WITNESSES; ++w) {
                        const struct row *const r = cells[read][write][w][phase];
                        if (!r)
                            continue;
                        const int hold = port_delay(r);
                        const unsigned later = (control + hold) % PHASES;
                        const struct row *const pair[] = {cells[ALU][write][w][later], r};
                        const int pair_shifts[] = {0, cost + hold};
                        if (!matched(pair, pair_shifts, 2)) {
                            p->flags |= BAD_MATCH;
                            continue;
                        }
                        accu_timing_check(result, clocks(r) - clocks(pair[0]) - cost - hold, 0, 0);
                        if (write != SHAM) {
                            const struct row *const quartet[] = {
                                cells[ALU][SHAM][w][control], cells[ALU][write][w][control],
                                cells[read][SHAM][w][phase], r,
                            };
                            const int shifts[] = {0, 0, cost, cost};
                            if (!matched(quartet, shifts, 4)) {
                                p->flags |= BAD_MATCH;
                                continue;
                            }
                            const int excess = clocks(r) - clocks(quartet[2]) - clocks(quartet[1]) + clocks(quartet[0]);
                            const int expected = port_expected(r) - port_expected(quartet[2]) -
                                                 port_expected(quartet[1]) + port_expected(quartet[0]);
                            accu_timing_check(result, excess, expected, expected);
                        }
                    }
            }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void score(struct accu_result *result, struct packet *p)
{
    if (port_scope(p)) {
        score_ports(result, p);
        return;
    }
    const bool fill = fill_scope(p);
    const unsigned reads = fill ? FILL_READS : REG_READS;
    unsigned i = 0;
    while (i < p->count) {
        const bool adjacent = fill && p->rows[i].gap == 0;
        const unsigned visits = reads * (VISITS_PER_READ + (adjacent ? PHASES : 0));
        const struct row *cells[READS][WRITES][WITNESSES][PHASES] = {0};
        for (unsigned j = i; j < i + visits; ++j) {
            const struct row *const r = &p->rows[j];
            const int expected = expected_clocks(r);
            accu_timing_check(result, clocks(r), expected, expected);
            cells[r->first][r->write][r->witness][r->phase] = r;
        }
        for (unsigned read = MI; read < reads; ++read)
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
                const int expected_cost = expected_clocks(isolated[1]) - expected_clocks(isolated[0]);
                for (unsigned witness = EARLY; witness < ADJACENT; ++witness) {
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
                    const int expected = expected_clocks(quartet[3]) - expected_clocks(quartet[2]) -
                                         expected_clocks(quartet[1]) + expected_clocks(quartet[0]);
                    accu_timing_check(result, interaction, expected, expected);
                    if (fill) {
                        const int pair = clocks(quartet[2]) - clocks(quartet[0]) - cost;
                        const int expected_pair = expected_clocks(quartet[2]) - expected_clocks(quartet[0]) - expected_cost;
                        accu_timing_check(result, pair, expected_pair, expected_pair);
                    }
                }
                if (adjacent) {
                    const struct row *const pair[] = {
                        cells[ALU][SHAM][ADJACENT][control], cells[read][SHAM][ADJACENT][phase],
                    };
                    const int shift[] = {0, cost};
                    if (!matched(pair, shift, 2)) {
                        p->flags |= BAD_MATCH;
                        continue;
                    }
                    const int extra = clocks(pair[1]) - clocks(pair[0]) - cost;
                    const int expected = expected_clocks(pair[1]) - expected_clocks(pair[0]) - expected_cost;
                    accu_timing_check(result, extra, expected, expected);
                }
            }
        i += visits;
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static bool victim_tag(uint32_t tag, unsigned state)
{
    if (state == INVALID || state == HIT)
        return demand_tag(tag, state == HIT);
    const uint32_t expected = ((SRV_VICTIM & 0x1ffff000u) >> 4) | 0xc0u;
    return (tag & 0x0fffffc0u) == expected;
}

static unsigned inspect_victim(const struct packet *p, const struct row *r, const struct victim_witness *v)
{
    const bool demand = r->first == FILL_FIRST, resident = r->sink != INVALID;
    const uint32_t cached = r->sink == HIT ? line_data[0] : resident ? victim_words[0] : 0;
    const uint32_t after = r->sink == DIRTY && demand ? victim_words[0] : SRV_MARKER;
    unsigned flags = inspect_window(p, r);
    if (!victim_tag(v->data.tag_before, r->sink) || !victim_tag(v->data.tag_after, demand ? HIT : r->sink))
        flags |= BAD_CACHE;

    const uint32_t ports[VICTIM_PORTS] = {
        [ADJACENT] = VERSION_WORD, [ADJACENT_SP] = p->sp_status,
        [ADJACENT_RAM] = PEER_WORD, [ADJACENT_VICTIM] = VICTIM_PEER_WORD,
        [ADJACENT_INTR] = p->pending_before, [ADJACENT_MASK] = p->local_mask[0],
        [ADJACENT_RI] = r->bank[2],
    };
    const uint32_t prime = r->write ? AFTER_GUARD : VICTIM_PEER_WORD;
    if (r->words[0] != (demand ? line_data[0] : 0) ||
        v->data.first_high != (demand ? UINT32_MAX : 0) ||
        r->words[1] != ports[r->witness] || r->seeds[0] != PEER_SEED || r->seeds[1] != RAM_SEED ||
        v->backing_before != SRV_MARKER || v->cached_before != cached || v->prime != prime ||
        r->settled[0] != BEFORE_GUARD || r->settled[1] != after || r->settled[5] != AFTER_GUARD)
        flags |= BAD_WORD;
    for (unsigned i = 1; i < 4; ++i)
        if (r->settled[i + 1] != victim_words[i])
            flags |= BAD_WORD;
    return flags;
}

static void victim_run(const struct packet *p, struct row *r, struct victim_witness *v, unsigned sink, bool readback)
{
    volatile uint32_t *const words = word(SRV_VICTIM_BUS) - 1;
    words[0] = BEFORE_GUARD;
    for (unsigned i = 0; i < 4; ++i)
        words[1 + i] = victim_words[i];
    words[5] = AFTER_GUARD;
    LIVE = (struct live){.origin = p->origin, .phase = r->phase, .sink = sink, .first = SRF_LINE,
        .prime = {PEER, RAM + 16}, .cache_hit = r->sink, .post_cached = readback,
        .fetch_cold = p->version == 10 && r->witness == FETCH_COLD};
    ((void (*)(struct live *))(uintptr_t)p->code)(&LIVE);

    memcpy(r->bank, LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
    memcpy(r->words, LIVE.words, sizeof r->words);
    memcpy(r->seeds, LIVE.seeds, sizeof r->seeds);
    const uint32_t code_tag = (((SRV_CODE + SRV_OPEN_OFF) & 0x1ffff000u) >> 4) | 0x80;
    for (unsigned i = 0; i < SRW_TAG_LINES; ++i)
        if ((LIVE.tags[i] & 0x0fffff80u) != code_tag)
            r->bad_tags |= 1u << i;
    if (p->version >= 9)
        for (unsigned i = 0; i < SRQ_EXTRA_TAGS; ++i)
            if ((LIVE.settle_tags[i] & 0x0fffff80u) != code_tag)
                r->bad_tags |= 1u << (SRW_TAG_LINES + i);
    for (unsigned i = 0; i < 6; ++i)
        r->settled[i] = words[i];
    *v = LIVE.victim;
}

static void victim_visit(struct packet *p, unsigned state, unsigned gap, unsigned first,
                         unsigned witness, unsigned phase, bool own_row)
{
    const unsigned index = p->count++;
    struct row *const r = &p->victim_rows[index];
    *r = (struct row){.sink = state, .gap = gap, .first = first, .write = own_row, .witness = witness, .phase = phase};
    victim_run(p, r, &p->victim[index], DMEM, false);
    r->flags = inspect_victim(p, r, &p->victim[index]);
    p->flags |= r->flags;
}

static void victim_sweep(struct packet *p, unsigned bytes)
{
    const bool reverse = p->profile == VICTIM_REVERSE;
    for (unsigned s = 0; s < VICTIM_STATES; ++s)
        for (unsigned g = 0; g < sizeof victim_gaps; ++g)
            for (unsigned f = 0; f < 2; ++f)
                for (unsigned w = 0; w < sizeof victim_ports; ++w) {
                    const unsigned state = ordered(s, VICTIM_STATES, reverse);
                    const unsigned gap = victim_gaps[ordered(g, sizeof victim_gaps, reverse)];
                    const unsigned first = ordered(f, 2, reverse) ? FILL_FIRST : ALU;
                    const unsigned witness = victim_ports[ordered(w, sizeof victim_ports, reverse)];
                    install(&victim_sampler, gap, first, SHAM, witness, false, bytes);
                    for (unsigned i = 0; i < PHASES; ++i)
                        victim_visit(p, state, gap, first, witness, ordered(i, PHASES, reverse), false);
                }
}

static void local_sweep(struct packet *p, unsigned bytes)
{
    const bool reverse = p->profile == LOCAL_REVERSE;
    for (unsigned row = 0; row < 2; ++row) {
        const bool own_row = ordered(row, 2, reverse);
        const uint8_t *const cuts = own_row ? own_row_gaps : local_gaps;
        const unsigned cut_count = own_row ? sizeof own_row_gaps : sizeof local_gaps;
        const uint8_t *const ports = own_row ? own_row_ports : local_ports;
        const unsigned count = own_row ? sizeof own_row_ports : sizeof local_ports;
        for (unsigned s = 0; s < 2; ++s)
            for (unsigned g = 0; g < cut_count; ++g)
                for (unsigned f = 0; f < 2; ++f)
                    for (unsigned w = 0; w < count; ++w) {
                        const unsigned state = CLEAN + ordered(s, 2, reverse);
                        const unsigned gap = cuts[ordered(g, cut_count, reverse)];
                        const unsigned first = ordered(f, 2, reverse) ? FILL_FIRST : ALU;
                        const unsigned witness = ports[ordered(w, count, reverse)];
                        install(&victim_sampler, gap, first, SHAM, witness, own_row, bytes);
                        for (unsigned i = 0; i < PHASES; ++i)
                            victim_visit(p, state, gap, first, witness, ordered(i, PHASES, reverse), own_row);
                    }
    }
}

static void score_victim(struct accu_result *result, struct packet *p)
{
    /* Complete increment over the ALU-only slot, by actual issue
       phase. The victim-bank read has a separate row-turn profile. */
    static const uint8_t service[VICTIM_PORTS][3] = {
        [ADJACENT] = {12, 12, 11},
        [ADJACENT_SP] = {22, 23, 22},
        [ADJACENT_RAM] = {33, 33, 32},
        [ADJACENT_VICTIM] = {33, 33, 32},
        [ADJACENT_INTR] = {12, 12, 11},
        [ADJACENT_MASK] = {12, 12, 11},
        [ADJACENT_RI] = {22, 23, 22},
    };
    static const uint8_t conflict[] = {43, 44, 43};
    static const uint8_t opposing_hold[VICTIM_PORTS] = {
        [ADJACENT] = 29, [ADJACENT_SP] = 26, [ADJACENT_RAM] = 26, [ADJACENT_VICTIM] = 26,
        [ADJACENT_INTR] = 29, [ADJACENT_MASK] = 29, [ADJACENT_RI] = 26,
    };
    static const uint8_t same_hold[VICTIM_PORTS] = {[ADJACENT] = 21, [ADJACENT_SP] = 18};

    for (unsigned i = 0; i < p->count;) {
        const struct row *const start = &p->victim_rows[i];
        const struct row *cells[2][VICTIM_PORTS][PHASES] = {0};
        do {
            const struct row *const r = &p->victim_rows[i++];
            cells[r->first == FILL_FIRST][r->witness][r->phase] = r;
        } while (i < p->count && p->victim_rows[i].write == start->write &&
                 p->victim_rows[i].sink == start->sink && p->victim_rows[i].gap == start->gap);

        const bool dirty = start->sink == DIRTY;
        const bool hit = start->sink == HIT;
        const uint8_t *const holds = start->write ? same_hold : opposing_hold;
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const struct row *const quiet = cells[0][ISOLATED][phase];
            const struct row *const alone = cells[1][ISOLATED][phase];
            const unsigned read_phase = (phase + SRW_STORE_SLOT - start->gap - 1) % 3;
            const int expected_first = hit ? 0 : read_penalty(FILL_FIRST, read_phase);
            accu_timing_check(result, clocks(quiet), SRW_ALU_CLOCKS, SRW_ALU_CLOCKS);
            const int isolated = SRW_ALU_CLOCKS + expected_first;
            accu_timing_check(result, clocks(alone), isolated, isolated);
            const int first = clocks(alone) - clocks(quiet);
            for (unsigned w = ADJACENT; w < VICTIM_PORTS; ++w) {
                if (!cells[0][w][phase])
                    continue;
                const unsigned sham_phase = (phase + SRW_STORE_SLOT) % 3;
                const int sham = SRW_ALU_CLOCKS + service[w][sham_phase];
                accu_timing_check(result, clocks(cells[0][w][phase]), sham, sham);
                const int hold = hit ? 0 : dirty ? holds[w] : 2;
                const int delay = hold > (int)start->gap ? hold - (int)start->gap : 0;
                const int shift = first + delay;
                const unsigned later = ((int)phase + shift % PHASES + PHASES) % PHASES;
                const unsigned issue = (later + SRW_STORE_SLOT) % 3;
                const struct row *const control = cells[0][w][later];
                const struct row *const together = cells[1][w][phase];
                const struct row *const rows[] = {quiet, alone, together, control};
                if (!matched(rows, (int[]){shift, shift, shift, 0}, sizeof rows / sizeof *rows))
                    p->flags |= BAD_MATCH;
                const int extra = dirty && w == ADJACENT_VICTIM ? conflict[issue] - service[w][issue] : 0;
                const int expected = SRW_ALU_CLOCKS + expected_first + delay + service[w][issue] + extra;
                accu_timing_check(result, clocks(together), expected, expected);
                accu_timing_check(result, clocks(together) - clocks(control) - first - delay, extra, extra);
            }
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

#include "sysad_source_width.inc"
#include "sysad_demand_posts.inc"
#include "sysad_dirty_demand.inc"
#include "sysad_dirty_fetch.inc"

static void restore(void)
{
    struct packet *const p = &PACKET;
    for (unsigned i = 0; i < 6; ++i)
        (word(DMEM) - 2)[i] = p->saved_dmem[i];
    accu_probe_restore_video();
    if (width_scope(p)) {
        /* The guard restores its own Status before it calls finish. */
        uint32_t restored;
        __asm__ volatile("mtc0 %1,$12\n\tnop\n\tnop\n\tnop\n\tmfc0 %0,$12"
                         : "=r"(restored) : "r"(width_status) : "memory");
        if (restored != width_status)
            p->flags |= BAD_RESTORE;
    }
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
        if (!p->flags) {
            if (p->version == 10)
                fetch_score(result, p);
            else if (p->version == 9)
                dirty_score(result, p);
            else if (p->version == 8)
                post_score(result, p);
            else if (victim_scope(p))
                score_victim(result, p);
            else if (width_scope(p))
                width_score(result, p);
            else
                score(result, p);
        }
    }
    size_t bytes = offsetof(struct packet, rows) + p->count * sizeof(struct row);
    if (p->version == 10) {
        memmove((uint8_t *)p + bytes, p->fetch, p->count * sizeof p->fetch[0]);
        bytes += p->count * sizeof p->fetch[0];
    } else if (p->version == 9) {
        memmove((uint8_t *)p + bytes, p->dirty_post, p->count * sizeof p->dirty_post[0]);
        bytes += p->count * sizeof p->dirty_post[0];
    } else if (p->version == 8) {
        memmove((uint8_t *)p + bytes, p->post, p->count * sizeof p->post[0]);
        bytes += p->count * sizeof p->post[0];
    } else if (victim_scope(p)) {
        memmove((uint8_t *)p + bytes, p->victim, p->count * sizeof p->victim[0]);
        bytes += p->count * sizeof p->victim[0];
        if (p->version == 7) {
            memcpy((uint8_t *)p + bytes, p->local_mask, sizeof p->local_mask);
            bytes += sizeof p->local_mask;
        }
    } else if (fill_scope(p)) {
        memmove((uint8_t *)p + bytes, p->data, p->count * sizeof p->data[0]);
        bytes += p->count * sizeof p->data[0];
    }
    accu_probe_capture(ID, p, bytes);
}

#include "sysad_fill_hazards.inc"
#include "sysad_demand_release.inc"

static void sysad_read_write(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    const unsigned profile = accu_test_argument();
    if (profile >= RELEASE_DMEM_FORWARD && profile <= RELEASE_RAM_REVERSE) {
        release_test(result, profile);
        return;
    }
    if (profile == HAZARD_FORWARD || profile == HAZARD_REVERSE) {
        hazard_test(result, profile);
        return;
    }
    struct packet *const p = &PACKET;
    const bool fill = profile >= FILL_FORWARD;
    const bool ports = profile >= PORT_FORWARD;
    const bool local = profile == LOCAL_FORWARD || profile == LOCAL_REVERSE;
    const bool posts = profile == POST_FORWARD || profile == POST_REVERSE;
    const bool settle = profile >= DIRTY_PEER_FORWARD && profile <= DIRTY_OWN_REVERSE;
    const bool fetch = profile >= FETCH_SW_PEER_FORWARD && profile <= FETCH_LW_OWN_REVERSE;
    const bool victim = fetch || settle || posts || local || profile == VICTIM_FORWARD || profile == VICTIM_REVERSE;
    const bool width = profile == WIDTH_FORWARD || profile == WIDTH_REVERSE;
    if (victim && (!accu_expansion_workspace((SRV_VICTIM & 0x1fffffffu) - 4, 24) ||
                   !accu_expansion_workspace(SRV_VICTIM_PEER & 0x1fffffffu, 4))) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    const struct sampler *sampler = fetch ? &fetch_sampler : settle ? &settle_sampler :
                                    width ? &width_sampler : victim ? &victim_sampler :
                                    fill ? &fill_sampler : &register_sampler;
    const unsigned bytes = 4 * (sampler->end - sampler->image);
    *p = (struct packet){.magic = MAGIC, .version = fetch ? 10 : settle ? 9 : posts ? 8 : local ? 7 : width ? 6 : victim ? 5 : ports ? 4 : fill ? 3 : 1,
        .stride = sizeof(struct row), .profile = profile,
        .expected = fetch ? FETCH_ROWS : settle ? dirty_row_count(profile) : posts ? POST_ROWS : local ? LOCAL_ROWS : width ? WIDTH_ROWS : victim ? VICTIM_ROWS : ports ? PORT_ROWS : fill ? FILL_ROWS : profile ? REGISTER_ROWS :
                    SINKS * sizeof compact_gaps * REG_READS * VISITS_PER_READ,
        .elapsed = TICKS_READ(),
        .code = sampler->base, .store = sampler->base + 4 * (sampler->store - sampler->image),
        .early = sampler->base + 4 * (sampler->early - sampler->image),
        .late = sampler->base + 4 * (sampler->late - sampler->image)};
    if (bytes > (fetch ? SRI_CODE_BYTES : settle ? DIRTY_CODE_BYTES :
                 victim || width ? SRV_CODE_BYTES : ACCU_cop1_zero_code_BYTES) ||
        !accu_guard_rcp_origin(&p->origin) ||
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
    if (width)
        width_status = C0_STATUS();
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->pending_before = *mi_pending;
    if (local)
        p->local_mask[0] = *word(SRV_MI_MASK);
    p->sp_status = *word(SP_STATUS_ADDR);
    if (victim && !(p->sp_status & SP_STATUS_HALTED)) {
        p->flags = BAD_SETUP;
        return;
    }
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), ports ? 64 : 32);
    *word(RAM + 16) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    if (ports)
        *word(SRF_PEER_WORD) = PEER_WORD;
    const unsigned line_words = width ? 8 : 4;
    if (fill) {
        volatile uint32_t *const line = word(SRF_LINE | 0x20000000u);
        data_cache_hit_writeback_invalidate((void *)(SRF_LINE - 16), (line_words + 8) * 4);
        line[-1] = BEFORE_GUARD;
        for (unsigned i = 0; i < line_words; ++i)
            line[i] = line_data[i % 4];
        line[line_words] = AFTER_GUARD;
    }
    if (victim) {
        data_cache_hit_writeback_invalidate((void *)(SRV_VICTIM - 16), 48);
        data_cache_hit_writeback_invalidate((void *)(SRV_VICTIM_PEER & 0x9fffffffu), 16);
        *word(SRV_VICTIM_PEER) = VICTIM_PEER_WORD;
        if (fetch)
            fetch_sweep(p, bytes);
        else if (settle)
            dirty_sweep(p, bytes);
        else if (posts)
            post_sweep(p, bytes);
        else if (local)
            local_sweep(p, bytes);
        else
            victim_sweep(p, bytes);
        if (*word(SRV_VICTIM_PEER) != VICTIM_PEER_WORD)
            p->flags |= BAD_WORD;
    } else if (width) {
        C0_WRITE_STATUS(width_status | C0_STATUS_CU1 | C0_STATUS_FR);
        width_sweep(p, bytes);
    } else {
        sweep(p, sampler, bytes);
    }
    if (ports && *word(SRF_PEER_WORD) != PEER_WORD)
        p->flags |= BAD_WORD;
    if (fill) {
        volatile uint32_t *const line = word(SRF_LINE | 0x20000000u);
        for (unsigned i = 0; i < line_words; ++i)
            if (line[i] != line_data[i % 4])
                p->flags |= BAD_WORD;
        if (line[-1] != BEFORE_GUARD || line[line_words] != AFTER_GUARD)
            p->flags |= BAD_WORD;
    }
    p->pending_after = *mi_pending;
    if (local) {
        p->local_mask[1] = *word(SRV_MI_MASK);
        if (p->local_mask[0] != p->local_mask[1])
            p->flags |= BAD_SETUP;
    }
    if (accu_refresh_devices_busy() || p->pending_after != p->pending_before ||
        *word(SP_STATUS_ADDR) != p->sp_status || vi[0])
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {
    {FORWARD, REVERSE, 1, "SRW1 full read-to-store sweep in reciprocal orders"},
    {FILL_FORWARD, FILL_REVERSE, 1, "SRW1 RAM word, doubleword, hit and fill handback"},
    {PORT_FORWARD, PORT_REVERSE, 1, "SRW1 read port and posted store after a cached fill"},
    {VICTIM_FORWARD, VICTIM_REVERSE, 1, "SRW1 implicit dirty replacement and independent read ports (Expansion Pak)"},
    {HAZARD_FORWARD, HAZARD_REVERSE, 1, "SRH1 cached fill and successor operands, reciprocal orders"},
    {WIDTH_FORWARD, WIDTH_REVERSE, 1, "SRW1 cached source widths and integer or COP1 destinations, reciprocal orders"},
    {LOCAL_FORWARD, LOCAL_REVERSE, 1, "SRW1 local register return after implicit writeback (Expansion Pak)"},
    {POST_FORWARD, POST_REVERSE, 1, "SRW1 demand after older DMEM posts (Expansion Pak)"},
    {RELEASE_DMEM_FORWARD, RELEASE_DMEM_REVERSE, 1, "Cached demand and register release after DMEM SW"},
    {RELEASE_RAM_FORWARD, RELEASE_RAM_REVERSE, 1, "Cached demand and register release after open-row SW"},
    {DIRTY_PEER_FORWARD, DIRTY_PEER_REVERSE, 1, "Dirty-demand follower release with sibling row open"},
    {DIRTY_OWN_FORWARD, DIRTY_OWN_REVERSE, 1, "Dirty-demand follower release with victim row open"},
    {FETCH_SW_PEER_FORWARD, FETCH_SW_OWN_REVERSE, 1, "Allocating SW and register or instruction follower (Expansion Pak)"},
    {FETCH_LW_PEER_FORWARD, FETCH_LW_OWN_REVERSE, 1, "Allocating LW and register or instruction follower (Expansion Pak)"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4062 = {.parameters = &parameters};

#include "sysad_mi_read_reply.inc"
#include "sysad_refill_compete.inc"
#include "sysad_indexed_writeback.inc"
#include "sysad_pre_victim_gap.inc"

ACCU_TEST_TABLE(accu_sysad_read_write_tests) = {
    {ID, "cpu.read-to-store-handback (CPU clocks)", sysad_read_write,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4062},
    {MRR_TRAIN_ID, "cpu.mi-read-reply-train (CPU clocks)", mrr_train,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4089},
    {MRR_DEPENDENT_ID, "cpu.mi-read-reply-address-use (CPU clocks)", mrr_dependent,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4090},
    {MRR_ENDPOINT_ID, "cpu.mi-read-reply-sp-successor (CPU clocks)", mrr_endpoint,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4091},
    {SRC_FIRST_ID, "cpu.sp-dma-clean-fill-first-use (CPU clocks)", src_first,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4092},
    {SRC_FOLLOW_ID, "cpu.sp-dma-clean-fill-successor (CPU clocks)", src_follow,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4093},
    {SRC_ENDPOINT_ID, "sp.dma-endpoint-during-clean-fill (RSP slots)", src_endpoint,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4094},
    ACCU_EXPANSION_TEST(IVW_ID, "cpu.index-writeback-follower (CPU clocks)", ivw_single,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4101),
    ACCU_EXPANSION_TEST(IVW_POST_ID, "cpu.index-writeback-after-posted-store (CPU clocks)", ivw_posted,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4102),
    ACCU_EXPANSION_TEST(PGV_ID, "cpu.index-writeback-preceding-store-gap (CPU clocks)", pgv_run,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4108),
    {0},
};
