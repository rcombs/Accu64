#include "memory/memory_map.h"
#include "fault.h"
#include "rdp_cpu_sp_layout.h"
#include "scratch_code.h"

#define JOINT_CODE_ATTR __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdp_cpu_sp")))

enum {
    JOINT_MAGIC = 0x4a524131, /* JRA1 */
    JOINT_PROGRESS_MAGIC = 0x4a524132, /* JRA2 */
    JOINT_TAIL_MAGIC = 0x4a524133, /* JRA3 */
    JOINT_DEFERRED_MAGIC = 0x4a524134, /* JRA4 */
    JOINT_PUBLICATION_MAGIC = 0x4a524135, /* JRA5 */
    JOINT_LINE = 192, JOINT_GATE_AGE = SP_RELEASE + JOINT_RELEASE_LEAD,
    JOINT_DONOR_BYTES = 320, JOINT_LOCAL = 0x400, JOINT_PRIMER = 0x600,
    JOINT_SOURCE_NEAR = 0x1a9400, JOINT_SOURCE_REMOTE = 0x5a9400,
    JOINT_CODE_OFFSET = 0x4000, JOINT_TERMINAL_OFFSET = 0x5000, JOINT_DEMAND_OFFSET = 0x6800,
    JOINT_LIVE_OFFSET = 0x3800, JOINT_PACKET_OFFSET = 0x8000,
    JOINT_TAPS = 5, JOINT_ORDERS = 2, JOINT_PLACES = 2, JOINT_FACTORS = 4,
    JOINT_OFFERS = 4, JOINT_ARMS = JOINT_TAPS * JOINT_ORDERS * JOINT_PLACES * JOINT_FACTORS,
    JOINT_TRIALS = 2 * JOINT_ARMS,
    JOINT_PROGRESS_TAPS = 4, JOINT_PROGRESS_AGES = 6, JOINT_BACKGROUNDS = 2,
    JOINT_PROGRESS_ARMS = JOINT_PROGRESS_TAPS * JOINT_PROGRESS_AGES * JOINT_PLACES * JOINT_BACKGROUNDS,
    JOINT_PROGRESS_TRIALS = 2 * JOINT_PROGRESS_ARMS,
    JOINT_TAIL_PROFILES = 3, JOINT_TAIL_CUTS = 5, JOINT_TAIL_TAPS = 3,
    JOINT_TAIL_ARMS = JOINT_TAIL_PROFILES * JOINT_TAIL_CUTS * JOINT_TAIL_TAPS * JOINT_FACTORS,
    JOINT_TAIL_TRIALS = 2 * JOINT_TAIL_ARMS,
    JOINT_DEFERRED_CUTS = 2, JOINT_DEFERRED_TAPS = 3, JOINT_DEFERRED_EARLY = 2,
    JOINT_DEFERRED_ARMS = JOINT_DEFERRED_CUTS * JOINT_DEFERRED_TAPS * JOINT_DEFERRED_EARLY *
                         JOINT_PLACES * JOINT_BACKGROUNDS * JOINT_FACTORS,
    JOINT_DEFERRED_TRIALS = 2 * JOINT_DEFERRED_ARMS, JOINT_END_DELAY = 4096,
    JOINT_RASTER_COHORTS = 2, JOINT_RASTER_TAPS = 8,
    JOINT_RASTER_ARMS = JOINT_DEFERRED_CUTS * JOINT_RASTER_TAPS * JOINT_RASTER_COHORTS *
                        JOINT_BACKGROUNDS * JOINT_FACTORS,
    JOINT_RASTER_TRIALS = 2 * JOINT_RASTER_ARMS,
    JOINT_ACTIVE_SP = 2, JOINT_LIVE_DP = 4, JOINT_OFFER_BIAS = 12,
    JOINT_TAG = JOINT_DONOR_BYTES / 4 - 1,
    JOINT_TAG_ADDR = 0xa4000000u + JOINT_LOCAL + 4 * JOINT_TAG,
    JOINT_BAD_CPU = 1 << 10, JOINT_BAD_SP = 1 << 11, JOINT_BAD_WINDOW = 1 << 12,
    JOINT_BAD_TAP = 1 << 13, JOINT_BAD_DEFERRED = 1 << 14, JOINT_BAD_PUBLICATION = 1 << 15,
};
enum { JOINT_NONE, JOINT_CURRENT, JOINT_DRAM, JOINT_LEN, JOINT_STATUS };
enum { JOINT_SP_MEM, JOINT_SP_DRAM, JOINT_SP_RD, JOINT_SP_WR, JOINT_SP_STATE };
enum { PROGRESS_STATUS, PROGRESS_DRAM, PROGRESS_LEN, PROGRESS_TAG };
enum {
    TAIL_QUIET, TAIL_STATUS, TAIL_DRAM, TAIL_CURRENT,
    TAIL_COLOR_INTERIOR, TAIL_DEPTH_INTERIOR, TAIL_DEPTH_LOWER,
    TAIL_COLOR_FRONTIER, TAIL_DEPTH_FRONTIER, TAIL_DEPTH_GUARD,
};
static const uint8_t joint_raster_taps[JOINT_RASTER_TAPS]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_cpu_sp"))) = {
    TAIL_QUIET, TAIL_CURRENT, TAIL_COLOR_INTERIOR, TAIL_DEPTH_INTERIOR, TAIL_DEPTH_LOWER,
    TAIL_COLOR_FRONTIER, TAIL_DEPTH_FRONTIER, TAIL_DEPTH_GUARD,
};
/* Two aligned RGBA16 or compressed-Z pixels per read. The first
 * reference word matches verify_frame. The lower word is still
 * inside the narrowing first triangle. Row 16 crosses the
 * publication aperture at the 47-load close on the console. */
static const struct joint_site { uint8_t x, y; bool depth; } joint_sites[]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_cpu_sp"))) = {
    {20, 12, false}, {20, 12, true}, {20, 20, true},
    {20, 16, false}, {20, 16, true}, {0, 16, true},
};
static const uint8_t joint_tail_lengths[JOINT_TAIL_CUTS]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_cpu_sp"))) = {1, 2, 4, 8, JOINT_LINES - 1};
static const struct joint_tail_profile { uint8_t placement, observer; } joint_tail_profiles[JOINT_TAIL_PROFILES]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_cpu_sp"))) =
    {{1, JOINT_NONE}, {0, JOINT_CURRENT}, {0, JOINT_NONE}};
static const uint16_t progress_ages[JOINT_PROGRESS_AGES]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_cpu_sp"))) = {30, 45, 60, 75, 90, 120};
static const uint32_t progress_taps[JOINT_PROGRESS_TAPS]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_cpu_sp"))) =
    {0xa4040010, 0xa4040004, 0xa4040008, JOINT_TAG_ADDR};
static volatile uint32_t *const joint_sp = (void *)0xa4040000u;
static const uint32_t joint_taps[JOINT_TAPS]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_cpu_sp"))) =
    {0, 0xa4100008, 0xa4040004, 0xa4040008, 0xa4040010};

struct joint_read { uint32_t lo, value, hi; };
struct joint_anchor { uint32_t lo, current, end, status, mi, beam, hi; };
struct joint_sample {
    uint32_t gate, demand, sp_reg, sp_data, order, tap;
    struct joint_anchor anchor;
    struct bracket sp_offer;
    uint32_t cpu_open, cpu_first, cpu_close, sum, window_close;
    struct joint_read early, late;
    uint32_t beam_start, beam_end;
};
struct joint_offer {
    struct bracket write, accept;
    uint32_t beam, accepted_beam, end;
};
struct joint_live_record {
    struct joint_sample sample;
    struct joint_offer offers[JOINT_OFFERS];
    struct bracket terminal[3];
    struct joint_read tail;
};
struct joint_trial {
    uint32_t visit, placement, order, factors, observer, errors;
    uint32_t epoch, edge_lo, beam;
    struct joint_offer offer[JOINT_OFFERS];
    uint32_t sp_pre[5];
    struct joint_sample sample;
    struct bracket fetched, irq, sp_irq;
    uint32_t current, status, raw_mi, sp_post[5], sp_ack, dp_ack, payload_errors, source_errors;
    uint32_t color_hash, depth_hash, pixels[4], depths[4], guards;
};
struct joint_header {
    uint32_t magic, stride, trials, complete, errors, base, end, color, depth, scan, commands;
    uint32_t code, cpu_pc, sp_pc, cpu_data, source[2], window, h_start, v_start, vi_control;
};
struct joint_tail_row {
    struct joint_trial trial;
    uint32_t prefix, observer;
    struct joint_read tap;
};
struct joint_deferred_row {
    struct joint_tail_row tail;
    struct joint_read held_end;
};

struct joint_publication_row {
    struct joint_deferred_row deferred;
    uint32_t address;
    struct joint_read settled;
};

#define JOINT_CODE (accu_scratch + JOINT_CODE_OFFSET)
#define JOINT_TERMINAL_CODE (accu_scratch + JOINT_TERMINAL_OFFSET)
#define joint_live (*(struct joint_live_record *)(ACCU_SCRATCH(probe_packet) + JOINT_LIVE_OFFSET))
#define joint_packet (ACCU_SCRATCH(probe_packet) + JOINT_PACKET_OFFSET)
#define joint_demand ((uint32_t *)(accu_scratch + JOINT_DEMAND_OFFSET))
#define joint_payload (sp_dmem + JOINT_LOCAL / sizeof(uint32_t))

_Static_assert(sizeof joint_sites / sizeof joint_sites[0] == TAIL_DEPTH_GUARD - TAIL_COLOR_INTERIOR + 1,
               "Surface observer slots match the address table");
_Static_assert(sizeof(struct joint_sample) == JOINT_SAMPLE_BYTES &&
               offsetof(struct joint_sample, anchor) == JOINT_ANCHOR &&
               offsetof(struct joint_sample, sp_offer) == JOINT_SP_OFFER &&
               offsetof(struct joint_sample, early) == JOINT_EARLY &&
               offsetof(struct joint_sample, late) == JOINT_LATE &&
               offsetof(struct joint_sample, beam_end) == JOINT_BEAM_END &&
               sizeof(struct joint_offer) == 28 && sizeof(struct joint_trial) == 396 &&
               sizeof(struct joint_header) == 84 && sizeof(struct joint_tail_row) == 416 &&
               sizeof(struct joint_deferred_row) == 428 && sizeof(struct joint_publication_row) == 444 &&
               offsetof(struct joint_live_record, tail) == JOINT_TAIL_READ,
               "Joint sampler and RAW record layout");
_Static_assert(JOINT_CODE_OFFSET % 32 == 0 && JOINT_CODE_OFFSET + JOINT_CODE_BYTES <= JOINT_TERMINAL_OFFSET &&
               JOINT_TERMINAL_OFFSET % 32 == 0 && JOINT_TERMINAL_OFFSET + JOINT_TERMINAL_BYTES <= JOINT_DEMAND_OFFSET &&
               (ACCU_SCRATCH_BASE & 0x1fffffffu) + JOINT_DEMAND_OFFSET + JOINT_LINES * 16 < JOINT_SOURCE_NEAR &&
               JOINT_SOURCE_NEAR + 0x208 < ARENA_PHYSICAL &&
               (JOINT_SOURCE_NEAR & 0xfffffu) == (JOINT_SOURCE_REMOTE & 0xfffffu) &&
               (JOINT_SOURCE_NEAR & 0x7ffu) + 0x208 <= 0x800 &&
               JOINT_DEFERRED_TRIALS >= JOINT_TAIL_TRIALS && JOINT_TAIL_TRIALS >= JOINT_PROGRESS_TRIALS &&
               JOINT_PROGRESS_TRIALS >= JOINT_TRIALS &&
               JOINT_LIVE_OFFSET + sizeof joint_live <= JOINT_PACKET_OFFSET &&
               JOINT_PACKET_OFFSET + sizeof(struct joint_header) +
                   JOINT_RASTER_TRIALS * sizeof(struct joint_publication_row) <= ACCU_probe_packet_BYTES &&
               JOINT_RASTER_TRIALS >= JOINT_DEFERRED_TRIALS,
               "Joint code, CPU lines, SP donors, graphics arena and RAW storage are disjoint");

extern const uint32_t accu_rdp_joint[], accu_rdp_joint_end[], accu_rdp_joint_lw[], accu_rdp_joint_rdlen[];
extern const uint32_t accu_rdp_joint_tap_delay[], accu_rdp_joint_offer_delay[], accu_rdp_joint_warm_end[];
extern const uint32_t accu_rdp_joint_tail[], accu_rdp_joint_tail_close[];
extern const uint32_t accu_rdp_joint_cut[], accu_rdp_joint_cut_base[];
extern const uint32_t accu_rdp_joint_cut_load[], accu_rdp_joint_cut_end[];
extern const uint32_t accu_rdp_joint_terminal[], accu_rdp_joint_terminal_end[];
extern const uint32_t accu_rdp_joint_rsp[], accu_rdp_joint_rsp_end[];

static uint32_t joint_cpu_word(unsigned line)
{
    return JOINT_WORD ^ (0x20103u * line);
}

static uint32_t joint_sp_word(unsigned index)
{
    return 0x716d9bc3u ^ (0x10001u * index);
}

static volatile uint32_t *joint_source(uint32_t address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static bool joint_wait_sp(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(joint_sp[JOINT_SP_STATE] & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(8));
    return false;
}

JOINT_CODE_ATTR static bool joint_stage(struct joint_trial *r, uint32_t source, uint32_t first_end)
{
    for (unsigned i = 0; i < JOINT_DONOR_BYTES / 4; ++i)
        joint_payload[i] = ~joint_sp_word(i);
    joint_payload[-1] = GUARD;
    joint_payload[JOINT_DONOR_BYTES / 4] = GUARD;
    joint_sp[JOINT_SP_MEM] = JOINT_PRIMER;
    joint_sp[JOINT_SP_DRAM] = source + 0x200;
    joint_sp[JOINT_SP_RD] = 7;
    sync_bus();

    if (!joint_wait_sp())
        return false;
    joint_sp[JOINT_SP_MEM] = JOINT_LOCAL;
    joint_sp[JOINT_SP_DRAM] = source;
    for (unsigned i = 0; i < (size_t)(accu_rdp_joint_rsp_end - accu_rdp_joint_rsp); ++i)
        sp_imem[i] = accu_rdp_joint_rsp[i];
    sp_dmem[0] = report.end;
    sp_dmem[1] = first_end;
    sp_dmem[2] = ends[2 * BURST_GROUPS];
    *sp_pc = 0;
    *sp_status_write = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 |
        SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SIG3;
    sync_bus();

    for (unsigned i = 0; i < 5; ++i)
        r->sp_pre[i] = joint_sp[i];
    return !(*mi & (MI_SP | MI_DP)) && (r->sp_pre[JOINT_SP_STATE] & 0xf) == SP_STATUS_HALTED;
}

JOINT_CODE_ATTR static bool joint_offer(uint32_t epoch, unsigned n, uint32_t due,
                                       volatile uint32_t *reg, uint32_t word, uint32_t expected)
{
    struct joint_offer *const offer = &joint_live.offers[n];
    wait_until(epoch, due);
    offer->beam = vi[4];
    offer->write.lo = TICKS_READ();
    *reg = word;
    sync_bus();
    offer->write.hi = TICKS_READ();
    offer->accept.lo = offer->write.lo;
    do {
        const uint32_t lo = TICKS_READ();

        if (dp[END] == expected) {
            offer->accept.hi = TICKS_READ();
            offer->accepted_beam = vi[4];
            offer->end = expected;
            return true;
        }
        offer->accept.lo = lo;
    } while (TICKS_READ() - offer->write.hi < 4096);
    return false;
}

JOINT_CODE_ATTR static bool joint_finish(struct joint_trial *r)
{
    ((void (*)(struct bracket *, uint32_t, uint32_t))JOINT_TERMINAL_CODE)(
        joint_live.terminal, joint_live.offers[3].write.lo, report.end);
    r->fetched = joint_live.terminal[0];
    r->irq = joint_live.terminal[1];
    r->sp_irq = joint_live.terminal[2];
    r->current = dp[CURRENT];
    r->status = dp[STATUS];
    r->raw_mi = *mi;

    for (unsigned i = 0; i < 5; ++i)
        r->sp_post[i] = joint_sp[i];
    *sp_status_write = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->sp_ack = *mi;
    ack_dp();
    r->dp_ack = *mi;
    return r->fetched.hi && r->irq.hi && r->sp_irq.hi &&
           r->current == report.end && dp[START] == report.base && dp[END] == report.end &&
           !(r->status & (DPC_BUSY | FREEZE)) && (r->raw_mi & (MI_DP | MI_SP)) == (MI_DP | MI_SP) &&
           !(r->sp_ack & MI_SP) && !(r->dp_ack & (MI_DP | MI_SP)) &&
           (r->sp_post[JOINT_SP_STATE] & 0xf) == (SP_STATUS_HALTED | SP_STATUS_BROKE);
}

JOINT_CODE_ATTR static void joint_witnesses(struct joint_trial *r, struct trial *scratch, uint32_t source, unsigned loads)
{
    const bool active = (r->factors & JOINT_ACTIVE_SP) != 0;
    const volatile uint32_t *const donor = joint_source(source);
    uint32_t cpu_sum = 0;
    for (unsigned i = 0; i < loads; ++i)
        cpu_sum += joint_cpu_word(i);
    if (r->sample.sum != cpu_sum)
        r->errors |= JOINT_BAD_CPU;

    if (active ? (r->sp_post[JOINT_SP_MEM] != JOINT_LOCAL + JOINT_DONOR_BYTES ||
                  r->sp_post[JOINT_SP_DRAM] != source + JOINT_DONOR_BYTES ||
                  r->sp_post[JOINT_SP_RD] != 0xff8) :
        (r->sp_post[JOINT_SP_DRAM] != r->sp_pre[JOINT_SP_DRAM] ||
         r->sp_post[JOINT_SP_RD] != r->sp_pre[JOINT_SP_RD]))
        r->errors |= JOINT_BAD_SP;
    for (unsigned i = 0; i < JOINT_DONOR_BYTES / 4; ++i) {
        const uint32_t word = joint_sp_word(i);
        r->payload_errors += joint_payload[i] != (active ? word : ~word);
        r->source_errors += donor[i] != word;
    }
    r->payload_errors += joint_payload[-1] != GUARD || joint_payload[JOINT_DONOR_BYTES / 4] != GUARD;
    r->source_errors += donor[-1] != GUARD || donor[JOINT_DONOR_BYTES / 4] != GUARD;

    if (r->payload_errors || r->source_errors)
        r->errors |= JOINT_BAD_SP;
    scratch->failed = scratch->guard_errors = 0;
    verify_frame(scratch, CLEAR_DEPTH);
    r->errors |= scratch->failed;
    r->color_hash = scratch->color_hash;
    r->depth_hash = scratch->depth_hash;
    memcpy(r->pixels, scratch->pixels, sizeof r->pixels);
    memcpy(r->depths, scratch->depths, sizeof r->depths);
    r->guards = scratch->guard_errors;
}

/* Change only two immediate operands in the installed JRA1 sampler.
 * The MMIO accesses, register paths and I-cache indices stay fixed. */
JOINT_CODE_ATTR static void joint_progress_install(unsigned delay, unsigned placement)
{
    uint32_t image[JOINT_CODE_BYTES / sizeof(uint32_t)];
    const size_t bytes = (accu_rdp_joint_end - accu_rdp_joint) * sizeof(uint32_t);
    const size_t tap = accu_rdp_joint_tap_delay - accu_rdp_joint;
    const size_t offer = accu_rdp_joint_offer_delay - accu_rdp_joint;
    memcpy(image, accu_rdp_joint, bytes);
    image[tap] = (image[tap] & 0xffff0000) | delay;
    image[offer] = (image[offer] & 0xffff0000) | (JOINT_SP_OFFER_AGE + JOINT_OFFER_BIAS * placement);
    accu_install_code(JOINT_CODE, image, bytes);
}

JOINT_CODE_ATTR static bool joint_progress_check(const struct joint_sample *s, unsigned tap, unsigned delay, uint32_t source)
{
    if (s->early.lo - s->sp_offer.hi < delay || s->early.lo - s->sp_offer.hi > delay + 12 ||
        s->early.hi - s->early.lo > 512 || s->late.lo - s->gate < JOINT_WINDOW ||
        s->late.hi - s->late.lo > 512)
        return false;
    switch (tap) {
    case PROGRESS_STATUS:
        return (s->early.value & ~SP_STATUS_DMA_BUSY) == s->late.value &&
               s->late.value == SP_STATUS_INTERRUPT_ON_BREAK;
    case PROGRESS_DRAM:
        return s->late.value == source + JOINT_DONOR_BYTES &&
               !(s->early.value & 7) &&
               (s->early.value == source + 0x208 || s->early.value - source <= JOINT_DONOR_BYTES);
    case PROGRESS_LEN:
        return s->late.value == 0xff8 &&
               (s->early.value == 0xff8 || (!(s->early.value & 7) && s->early.value < JOINT_DONOR_BYTES));
    case PROGRESS_TAG:
        return s->late.value == joint_sp_word(JOINT_TAG) &&
               (s->early.value == s->late.value || s->early.value == ~s->late.value);
    }
    return false;
}

/* Preserve all executed LW/ADDU addresses. At the first excluded pair
 * redirect to a warmed observer and take Count in the branch delay slot.
 * The untapped full train uses the original image, including its close. */
JOINT_CODE_ATTR static void joint_tail_install(unsigned prefix, unsigned observer, uint32_t address)
{
    const bool original = prefix == JOINT_LINES - 1 && observer == TAIL_QUIET;
    const size_t words = (original ? accu_rdp_joint_end : accu_rdp_joint_cut_end) - accu_rdp_joint;
    uint32_t image[JOINT_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, accu_rdp_joint, words * sizeof *image);
    if (!original) {
        const size_t warm = accu_rdp_joint_warm_end - accu_rdp_joint;
        const size_t cut = (accu_rdp_joint_tail - accu_rdp_joint) + 2 * prefix;

        const size_t stub = accu_rdp_joint_cut - accu_rdp_joint;
        const size_t load = accu_rdp_joint_cut_load - accu_rdp_joint;
        image[warm] = (image[warm] & 0xffff0000) | (words * sizeof *image);
        image[cut] = 0x10000000 | (stub - cut - 1); /* BEQ zero, zero */
        image[cut + 1] = *accu_rdp_joint_tail_close;
        if (observer == TAIL_QUIET)
            image[load] = 0x00009825; /* OR s3, zero, zero */
        else if (observer == TAIL_CURRENT) {
            const size_t base = accu_rdp_joint_cut_base - accu_rdp_joint;
            image[base] = (image[base] & 0xffff0000) | 0xa410;
            image[load] |= CURRENT * 4;
        } else if (address) {
            const size_t base = accu_rdp_joint_cut_base - accu_rdp_joint;
            image[base] = (image[base] & 0xffff0000) | ((address + 0x8000u) >> 16);
            image[load] |= address & 0xffffu;
        } else {
            image[load] |= (observer == TAIL_STATUS ? JOINT_SP_STATE : JOINT_SP_DRAM) * 4;
        }
    }
    accu_install_code(JOINT_CODE, image, words * sizeof *image);
}

static bool joint_tail_check(const struct joint_tail_row *row, uint32_t source, uint32_t first_end)
{
    const struct joint_read *const tap = &row->tap;
    const struct joint_trial *const r = &row->trial;
    if (row->prefix == JOINT_LINES - 1 && row->observer == TAIL_QUIET)
        return !(tap->lo | tap->value | tap->hi);
    if (tap->lo - r->sample.cpu_close > 32 || tap->hi - tap->lo > 512 ||
        (int32_t)(r->sample.window_close - tap->hi) < 0)
        return false;

    if (row->observer == TAIL_QUIET)
        return !tap->value;
    if (row->observer == TAIL_STATUS)
        return (tap->value & ~SP_STATUS_DMA_BUSY) == SP_STATUS_INTERRUPT_ON_BREAK &&
               ((r->factors & JOINT_ACTIVE_SP) || !(tap->value & SP_STATUS_DMA_BUSY));
    if (row->observer >= TAIL_COLOR_INTERIOR)
        return true;
    if (tap->value & 7)
        return false;

    if (row->observer == TAIL_CURRENT)
        return tap->value >= r->sample.anchor.current && tap->value <= first_end;
    if (!(r->factors & JOINT_ACTIVE_SP))
        return tap->value == r->sp_pre[JOINT_SP_DRAM] || tap->value == source;
    return tap->value == r->sp_pre[JOINT_SP_DRAM] || tap->value - source <= JOINT_DONOR_BYTES;
}

JOINT_CODE_ATTR static void joint_publication_witness(struct joint_publication_row *row)
{
    const struct joint_tail_row *const tail = &row->deferred.tail;
    const bool depth = joint_sites[tail->observer - TAIL_COLOR_INTERIOR].depth;
    const bool guard = tail->observer == TAIL_DEPTH_GUARD;
    const uint32_t clear = depth ? CLEAR_DEPTH : CLEAR_COLOR;
    const uint32_t final = row->settled.value;
    const bool live = tail->trial.factors & JOINT_LIVE_DP;
    const uint32_t expected = guard ? clear : depth ? tail->trial.depths[0] : colors[0];

    bool valid = final == expected;
    if (guard || !live)
        valid &= tail->tap.value == clear;
    else if (!depth) {
        for (unsigned shift = 0; shift < 32; shift += 16) {
            const uint16_t value = tail->tap.value >> shift;
            valid &= value == (uint16_t)clear || value == (uint16_t)final;
        }
    }
    valid &= row->settled.hi - row->settled.lo <= 512;

    if (!valid)
        row->deferred.tail.trial.errors |= JOINT_BAD_PUBLICATION;
}

/* Launch the CPU demand and the SP register write in a prescribed order while DP
 * works through the command list. The control substitutes a status write for the
 * DMA request. */
JOINT_CODE_ATTR static bool joint_run(struct joint_trial *r, struct trial *scratch, bool progress,
                                     struct joint_tail_row *tail, struct joint_read *held_end,
                                     struct joint_publication_row *publication)
{
    const uint32_t source = r->placement ? JOINT_SOURCE_REMOTE : JOINT_SOURCE_NEAR;
    const uint32_t address = publication ? publication->address : 0;
    if (tail)
        joint_tail_install(tail->prefix, tail->observer, address);
    const bool live = !(progress || held_end) || (r->factors & JOINT_LIVE_DP);
    /* Repeat the already drained setup END while the RSP waits at the
       same signal loop. Its next offer admits the unchanged draw bytes. */
    const uint32_t first_end = live ? ends[BURST_GROUPS] : ends[0];
    const unsigned tap = r->observer % JOINT_PROGRESS_TAPS;
    const unsigned delay = progress ? progress_ages[r->observer / JOINT_PROGRESS_TAPS] : 0;
    if (progress)
        joint_progress_install(delay, r->placement);
    device_state(scratch->before);
    if (!quiet(scratch->before) || !prime(CLEAR_DEPTH) || !joint_stage(r, source, first_end)) {
        r->errors |= BAD_PRIME | BAD_DEVICE;
        return false;
    }

    memset(&joint_live, 0, JOINT_TAIL_READ);
    if (tail)
        joint_live.tail = (struct joint_read){0};
    const bool active = (r->factors & JOINT_ACTIVE_SP) != 0;
    joint_live.sample = (struct joint_sample){
        .demand = (uintptr_t)joint_demand,
        .sp_reg = (uintptr_t)(joint_sp + (active ? JOINT_SP_RD : JOINT_SP_STATE)),
        .sp_data = active ? JOINT_DONOR_BYTES - 1 : 0,
        .order = r->order, .tap = progress ? progress_taps[tap] : joint_taps[r->observer],
    };

    if (!align_launch(scratch, JOINT_LINE)) {
        r->errors |= BAD_PRIME | BAD_DEVICE;
        return false;
    }
    r->epoch = scratch->epoch;
    r->edge_lo = scratch->edge_lo;
    r->beam = scratch->launch_line;
    dp[START] = report.base;
    sync_bus();

    if (!joint_offer(r->epoch, 0, FIRST, dp + END, ends[0], ends[0])) {
        r->errors |= BAD_RANGE;
        r->offer[0] = joint_live.offers[0];
        return false;
    }

    /* The installed code owns the interval around the gate. It records the two
     * issue times and the cursor so the checks below can verify the overlap
     * actually occurred. */
    joint_live.sample.gate = r->epoch + JOINT_GATE_AGE;
    ((void (*)(struct joint_sample *, unsigned, uint32_t, struct joint_offer *))JOINT_CODE)(
        &joint_live.sample, r->factors & 1, first_end, &joint_live.offers[1]);
    const struct joint_sample *const s = &joint_live.sample;
    uint32_t errors = 0;

    /* The live case needs a cursor inside the first range. The drained control
     * needs CURRENT at END with the engine idle. Neither case should already have
     * signalled completion. */
    if (!joint_live.offers[1].accept.hi || s->anchor.end != first_end || (s->anchor.mi & MI_DP) ||
        (s->anchor.status & FREEZE) ||
        (live ? (s->anchor.current < report.base || s->anchor.current >= first_end)
              : (s->anchor.current != first_end || (s->anchor.status & DPC_BUSY))))
        errors |= BAD_RANGE;

    /* Check the order using the recorded times. For SP first, even the latest
     * possible offer must precede the CPU opening. For CPU first, the earliest
     * offer must follow the first CPU access. */
    if ((int32_t)(s->cpu_open - s->gate) < 0 || s->cpu_close - s->gate >= JOINT_WINDOW ||
        s->window_close - s->gate < JOINT_WINDOW || s->window_close - s->gate > JOINT_WINDOW + 128 ||
        !(r->order ? (int32_t)(s->sp_offer.lo - s->cpu_first) >= 0 :
                    (int32_t)(s->cpu_open - s->sp_offer.hi) >= 0))
        errors |= JOINT_BAD_WINDOW;
    if (progress && !joint_progress_check(s, tap, delay, source))
        errors |= JOINT_BAD_TAP;

    /* Sample the held latch only after the prefix and the original window
       close. The resident RSP cannot issue the later offers until SIG3/SIG0. */
    const uint32_t delay_end = held_end ? JOINT_END_DELAY : 0;
    if (held_end) {
        held_end->lo = TICKS_READ();
        held_end->value = dp[END];
        held_end->hi = TICKS_READ();
        if (held_end->value != first_end || (int32_t)(held_end->lo - s->window_close) < 0 ||
            held_end->hi - held_end->lo > 512)
            errors |= JOINT_BAD_DEFERRED;
    }

    const bool complete =
        joint_offer(r->epoch, 2, SECOND_BURST + delay_end,
                    sp_status_write, SP_WSTATUS_SET_SIG3, ends[2 * BURST_GROUPS]) &&
        joint_offer(r->epoch, 3, YIELD_RESUME + delay_end,
                    sp_status_write, SP_WSTATUS_SET_SIG0, report.end) &&
        joint_finish(r);
    if (held_end && complete && ((int32_t)(joint_live.offers[2].write.lo - held_end->hi) < 0 ||
            joint_live.offers[2].write.lo - r->epoch - SECOND_BURST - delay_end > 128 ||
            joint_live.offers[3].write.lo - r->epoch - YIELD_RESUME - delay_end > 128))
        errors |= JOINT_BAD_DEFERRED;
    r->sample = joint_live.sample;

    memcpy(r->offer, joint_live.offers, sizeof r->offer);
    if (tail) {
        tail->tap = joint_live.tail;
        if (!joint_tail_check(tail, source, first_end))
            errors |= JOINT_BAD_TAP;
    }
    r->errors |= errors;
    if (!complete) {
        r->errors |= BAD_DP;
        return false;
    }
    device_state(scratch->after);

    if (!quiet(scratch->after))
        r->errors |= BAD_DEVICE;
    joint_witnesses(r, scratch, source, tail ? 1 + tail->prefix : JOINT_LINES);
    if (address) {
        struct joint_read *const settled = &publication->settled;
        settled->lo = TICKS_READ();
        settled->value = *(volatile const uint32_t *)(uintptr_t)address;
        settled->hi = TICKS_READ();
        joint_publication_witness(publication);
    }
    return true;
}

JOINT_CODE_ATTR static void joint_arbitration(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_expansion_workspace(JOINT_SOURCE_REMOTE - 4, 0x20c)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const bool progress = profile == ACCU_RDP_JOINT_SP_PROGRESS;
    const bool publication = profile == ACCU_RDP_JOINT_PUBLICATION;
    const bool deferred = publication || profile == ACCU_RDP_JOINT_DEFERRED;
    const bool prefix = profile == ACCU_RDP_JOINT_TAIL || deferred;
    const size_t stride = publication ? sizeof(struct joint_publication_row) :
                          deferred ? sizeof(struct joint_deferred_row) :
                          prefix ? sizeof(struct joint_tail_row) : sizeof(struct joint_trial);

    const unsigned arms = publication ? JOINT_RASTER_ARMS : deferred ? JOINT_DEFERRED_ARMS :
                          prefix ? JOINT_TAIL_ARMS : progress ? JOINT_PROGRESS_ARMS : JOINT_ARMS;
    const unsigned trials = 2 * arms;
    const size_t report_bytes = sizeof(struct joint_header) + trials * stride;
    memset(joint_packet, 0, report_bytes);
    struct joint_header *const h = (void *)joint_packet;
    uint8_t *const rows = joint_packet + sizeof *h;
    *h = (struct joint_header){
        .magic = publication ? JOINT_PUBLICATION_MAGIC : deferred ? JOINT_DEFERRED_MAGIC :
                 prefix ? JOINT_TAIL_MAGIC : progress ? JOINT_PROGRESS_MAGIC : JOINT_MAGIC,
        .stride = stride, .trials = trials,
        .base = bus(arena.list), .color = bus(arena.color + GUARD_COUNT),
        .depth = bus(arena.depth + GUARD_COUNT), .scan = bus(arena.scan),
        .code = (uintptr_t)JOINT_CODE,
        .cpu_pc = (uintptr_t)JOINT_CODE + (accu_rdp_joint_lw - accu_rdp_joint) * 4,
        .sp_pc = (uintptr_t)JOINT_CODE + (accu_rdp_joint_rdlen - accu_rdp_joint) * 4,
        .cpu_data = bus(joint_demand), .source = {JOINT_SOURCE_NEAR, JOINT_SOURCE_REMOTE},
        .window = JOINT_WINDOW,
    };
    report.base = h->base;
    report.color = h->color;
    report.depth = h->depth;

    struct trial scratch = {0};
    const size_t code_bytes = (accu_rdp_joint_end - accu_rdp_joint) * sizeof(uint32_t);
    const size_t terminal_bytes = (accu_rdp_joint_terminal_end - accu_rdp_joint_terminal) * sizeof(uint32_t);
    if ((accu_rdp_joint_cut_end - accu_rdp_joint) * sizeof(uint32_t) > JOINT_CODE_BYTES ||
        terminal_bytes > JOINT_TERMINAL_BYTES) {
        h->errors = BAD_REGION;
        goto done;
    }
    accu_install_code(JOINT_CODE, accu_rdp_joint, code_bytes);
    accu_install_code(JOINT_TERMINAL_CODE, accu_rdp_joint_terminal, terminal_bytes);
    prepare();
    h->end = report.end;
    h->commands = report.checksum;

    for (unsigned i = 0; i < JOINT_LINES; ++i)
        for (unsigned j = 0; j < 4; ++j)
            joint_demand[4 * i + j] = joint_cpu_word(i);
    data_cache_hit_writeback(joint_demand, JOINT_LINES * 16);
    for (unsigned p = 0; p < JOINT_PLACES; ++p) {
        volatile uint32_t *const source = joint_source(h->source[p]);
        source[-1] = GUARD;
        source[JOINT_DONOR_BYTES / 4] = GUARD;
        source[0x200 / 4] = source[0x204 / 4] = 0;

        for (unsigned i = 0; i < JOINT_DONOR_BYTES / 4; ++i)
            source[i] = joint_sp_word(i);
    }
    sync_bus();
    disable_interrupts();
    if (!drain_empty_ai() || !configure_video() || !settle_video(&scratch, true)) {
        h->errors = BAD_BEAM | BAD_DEVICE;
    } else {
        h->h_start = vi[9];
        h->v_start = vi[10];
        h->vi_control = vi[0];

        for (unsigned i = 0; i < trials; ++i) {
            struct joint_trial *const r = (void *)(rows + i * stride);
            const struct joint_trial *const first = (const void *)rows;
            struct joint_tail_row *const tail = prefix ? (void *)r : NULL;
            r->visit = i / arms;
            unsigned key = r->visit ? trials - i - 1 : i;
            if (deferred) {
                r->factors = key % JOINT_FACTORS;
                key /= JOINT_FACTORS;
                if (key % JOINT_BACKGROUNDS)
                    r->factors |= JOINT_LIVE_DP;
                key /= JOINT_BACKGROUNDS;
                const unsigned taps = publication ? JOINT_RASTER_TAPS : JOINT_DEFERRED_TAPS;
                const unsigned observer = key % taps;
                tail->observer = publication ? joint_raster_taps[observer] :
                                 observer == 2 ? TAIL_CURRENT : observer;
                key /= taps;
                tail->prefix = key % JOINT_DEFERRED_CUTS ? JOINT_LINES - 1 : 8;
                key /= JOINT_DEFERRED_CUTS;
                r->placement = publication ? 1 - key : key % JOINT_PLACES;
                r->observer = publication ? key : key / JOINT_PLACES;
                r->order = 1;
            } else if (tail) {
                r->factors = key % JOINT_FACTORS;
                key /= JOINT_FACTORS;
                tail->observer = key % JOINT_TAIL_TAPS;
                key /= JOINT_TAIL_TAPS;
                tail->prefix = joint_tail_lengths[key % JOINT_TAIL_CUTS];
                const struct joint_tail_profile *const plan = &joint_tail_profiles[key / JOINT_TAIL_CUTS];
                r->order = 1;
                r->placement = plan->placement;
                r->observer = plan->observer;
            } else {
                if (progress) {
                    r->factors = JOINT_ACTIVE_SP | (key % JOINT_BACKGROUNDS ? JOINT_LIVE_DP : 0);
                    key /= JOINT_BACKGROUNDS;
                    r->order = 1;
                } else {
                    r->factors = key % JOINT_FACTORS;
                    key /= JOINT_FACTORS;
                    r->order = key % JOINT_ORDERS;
                    key /= JOINT_ORDERS;
                }
                r->placement = key % JOINT_PLACES;
                r->observer = key / JOINT_PLACES;
            }
            struct joint_read *const held_end = deferred ? &((struct joint_deferred_row *)r)->held_end : NULL;
            struct joint_publication_row *const paint = publication ? (void *)r : NULL;
            if (paint && tail->observer >= TAIL_COLOR_INTERIOR) {
                const struct joint_site *const site = &joint_sites[tail->observer - TAIL_COLOR_INTERIOR];
                const uint32_t surface = site->depth ? report.depth : report.color;
                paint->address = 0xa0000000u | (surface + (site->y * WIDTH + site->x) * 2);
            }
            const bool complete = joint_run(r, &scratch, progress, tail, held_end, paint);
            if (complete && i && (r->color_hash != first->color_hash || r->depth_hash != first->depth_hash))
                r->errors |= BAD_SURFACE;
            h->errors |= r->errors;
            ++h->complete;
            if (!complete)
                break;
        }
    }
    enable_interrupts();
done:
    data_cache_hit_writeback(joint_packet, report_bytes);

    accu_probe_capture(ACCU_RDP_VI_PRE_YIELD, joint_packet, report_bytes);
    accu_exact(result, h->errors, 0);
}

#include "rdp_cpu_sp_age.inc"

static void joint_profile(struct accu_result *result)
{
    const uint32_t profile = accu_test_argument();
    switch (profile) {
    case ACCU_RDP_JOINT_SCOPE:
    case ACCU_RDP_JOINT_SP_PROGRESS:
    case ACCU_RDP_JOINT_TAIL:
    case ACCU_RDP_JOINT_DEFERRED:
    case ACCU_RDP_JOINT_PUBLICATION:
        joint_arbitration(result, profile);
        break;
    case ACCU_RDP_JOINT_AGE:
    case ACCU_RDP_JOINT_WITHIN_ROW:
    case ACCU_RDP_JOINT_LATE_AGE:
        joint_age_profile(result, profile);
        break;
    default:
        test(result);
        break;
    }
}
