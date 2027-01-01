enum {
    PDS_ID = 2683, PDS_MAGIC = 0x50445331, /* PDS1 */
    PDS_BYTES = 256, PDS_FORWARD = 1, PDS_REVERSE = 2, PDS_SCOUT = 3, PDS_CODE_LIMIT = 0x600,
    PDS_FIRST = 2304, PDS_DENSE = 96, PDS_SCOUT_COUNT = 35,
};
enum { PDS_DRY, PDS_STATUS, PDS_LAT, PDS_VI, PDS_MI, PDS_PORTS, PDS_RAM = PDS_PORTS, PDS_CAUSE,
       PDS_ARMS = 2 * PDS_PORTS + 1, PDS_SP = PDS_CAUSE + 1, PDS_DPC, PDC_UNCACHED, PDC_COLD, PDC_HOT };
enum { PDC_RAM_WORD = 0x5a6c4829 };
enum { PDS2_FORWARD = 4, PDS2_REVERSE, PDS2_SURVEY, PDS2_MAGIC = 0x50445332,
       PDS2_QUIET_PAD = 96, PDS_IRQ_AGE = 2048 };
static const uint16_t pds_anchors[] = {2144, 2224, 2272, 2288, 2448};
static const uint16_t pds_compact[] = {2224, 2328, 2352, 2448};
static const uint16_t pds_reference_pads[] = {2224, 2328, 2329};
static const uint16_t pds_pub_pads[] = {2272, 2296, 2312, 2328};
static const uint16_t pds_pub_ages[] = {1174, 1180, 1186, 1192, 1198};
static const uint8_t pds_pub_ports[] = {PDS_DRY, PDS_STATUS, PDS_LAT, PDS_MI};
static const uint32_t pds_ports[] = {0, 0xa4600010, 0xa4600014, 0xa4400010, 0xa4300004,
                                    PBP_DEST | 0xa0000000, 0, 0xa4040010, 0xa4100010,
                                    PDC_RAM_UNCACHED, PDC_RAM_CACHED, PDC_RAM_CACHED};
enum {
    PDS_PUBLICATION_ROWS = LEN(pds_pub_pads) * LEN(pds_pub_ages) * LEN(pds_pub_ports),
    PDS_ROWS = (PDS_DENSE + LEN(pds_anchors)) * PDS_ARMS + PDS_PUBLICATION_ROWS,
};

struct pds_row {
    struct pbp_row base;
    uint32_t pad, active, beam_before, beam_after;
    union {
        struct { uint32_t pub_age, pub_word; };
        struct { uint32_t pulse_width, completion_gate; };
        struct { uint32_t observer_tag_before, observer_tag_after; };
        uint32_t launch_residue;
    };
};
struct pds_packet {
    struct pbd_header header;
    uint32_t load_pc, ref_hash, ref_first, mi_version;
    struct pds_row rows[PDS_ROWS];
};
#define PDS_PACKET (*(struct pds_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct pds_row) == 192 && offsetof(struct pds_packet, rows) == 140 &&
               (unsigned)PDS_CODE_LIMIT <= ACCU_cache_pressure_code_BYTES &&
               sizeof PDS_PACKET <= ACCU_probe_packet_BYTES, "PDS1 packet and scratch layout");

extern const uint32_t pds_dispatch[], pds_read[], pds_idle[], pds_cause[], pds_save_jump[], pds_done[], pds_end[];
extern const uint32_t pds_publish_select[], pds_publish_age[], pbd_launch_phase[];
extern const uint32_t pds_completion_age[];
extern const uint32_t pcs_prime_branch[], ppr_prime_resume[];
extern const uint32_t pds_prime_other[], pds_prime_other_lo[], pds_prime_resume[], pds_clear_prime[], pds_ref_end[];
#define PDS_OFFSET(symbol) (PCS_CODE_BYTES / 4 + ((symbol) - pds_dispatch))

static uint32_t pds_branch(unsigned from, unsigned to)
{
    return 0x10000000 | ((to - from - 1) & 0xffff);
}

static size_t pds_image(uint32_t *image, unsigned port, bool active, unsigned pub_age, unsigned phase, unsigned irq_age)
{
    const size_t bytes = PCS_CODE_BYTES + 4 * (pds_end - pds_dispatch);
    memcpy(image, pbd_runner, PCS_CODE_BYTES);
    memcpy(image + PCS_CODE_BYTES / 4, pds_dispatch, bytes - PCS_CODE_BYTES);
    image[pcs_warm_end - pbd_runner] = (*pcs_warm_end & 0xffff0000) | bytes;
    image[pcs_before_prime - pbd_runner] = pds_branch(pcs_before_prime - pbd_runner, pcs_anchor - pbd_runner);
    image[pcs_before_prime - pbd_runner + 1] = 0;
    image[pbd_launch_phase - pbd_runner] = 0x34070000u | phase; /* ORI a3, zero, phase. */
    image[pbp_after_offer - pbd_runner] = pds_branch(pbp_after_offer - pbd_runner, PDS_OFFSET(pds_dispatch));
    image[PDS_OFFSET(pds_save_jump)] = pds_branch(PDS_OFFSET(pds_save_jump), pbd_save - pbd_runner);
    image[PDS_OFFSET(pds_completion_age)] = (*pds_completion_age & 0xffff0000) | irq_age;
    if (port == PDS_DRY)
        image[PDS_OFFSET(pds_read)] = 0;
    if (port == PDS_CAUSE)
        image[PDS_OFFSET(pds_read)] = 0x400e6800u; /* MFC0 t6, Cause. */
    if (!active) {
        image[pbd_offer - pbd_runner] = 0;
        image[PDS_OFFSET(pds_idle)] = pds_branch(PDS_OFFSET(pds_idle), PDS_OFFSET(pds_done));
    }
    if (pub_age) {
        image[PDS_OFFSET(pds_publish_select)] = 0;
        image[PDS_OFFSET(pds_publish_age)] = (*pds_publish_age & 0xffff0000) | pub_age;
    }
    return bytes;
}

static void pds_install(unsigned port, bool active, unsigned pub_age, unsigned phase, unsigned irq_age)
{
    uint32_t image[PDS_CODE_LIMIT / 4];
    const size_t bytes = pds_image(image, port, active, pub_age, phase, irq_age);
    accu_install_code(CODE, image, bytes);
}

static void pds_install_ram_reference(unsigned port, bool active, unsigned phase, unsigned irq_age, uint32_t address)
{
    uint32_t image[PDS_CODE_LIMIT / 4];
    const size_t base = pds_image(image, port, active, 0, phase, irq_age);
    const size_t extra = 4 * (pds_ref_end - pds_end);
    memcpy(image + base / 4, pds_end, extra);
    image[pcs_warm_end - pbd_runner] = (*pcs_warm_end & 0xffff0000) | (base + extra);
    image[pcs_prime_branch - pbd_runner] = pds_branch(pcs_prime_branch - pbd_runner, PDS_OFFSET(pds_prime_other));
    image[PDS_OFFSET(pds_prime_other)] |= address >> 16;
    image[PDS_OFFSET(pds_prime_other_lo)] |= address & 0xffffu;
    image[PDS_OFFSET(pds_prime_resume)] = pds_branch(PDS_OFFSET(pds_prime_resume), ppr_prime_resume - pbd_runner);
    image[PDS_OFFSET(pds_clear_prime)] = 0;
    accu_install_code(CODE, image, base + extra);
}

static uint32_t pds_reference(void)
{
    /* PBR1's first 256 cartridge bytes may be padding. The independently
       fetched ROM words still differ from the destination canary. */
    volatile const uint32_t *const rom = (void *)(PBP_SOURCE | 0xa0000000);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < PDS_BYTES / 4; ++i) {
        const uint32_t word = rom[i];
        pbp_reference[i] = word;
        hash = (hash ^ word) * 16777619u;
    }
    return hash;
}

static bool pds_word(uint32_t value, uint32_t expected)
{
    return ((value >> 16) == (expected >> 16) || (value >> 16) == SENTINEL) &&
           ((value & 0xffff) == (expected & 0xffff) || (value & 0xffff) == SENTINEL);
}

static bool pds_prepare(struct pds_row *row)
{
    struct pbp_row *const r = &row->base;
    if (!pbp_prepare(r))
        return false;

    /* The existing worker primes the same RDRAM page and locks the WR_LEN
       slot to the PBR1 phase. Pure RAM-prefix visits use the same read PC,
       but carry their own observer tag and never enter the register pairs. */
    row->beam_before = vi[4];
    PBR_LIVE = (struct pbr_live){.base.base = {
        .base = {.length = r->bytes - 1, .prime = PBP_PRIME | 0xa0000000,
                 .tap_age = row->pad, .tap_address = pds_ports[r->observer]}, .age = r->age}};
    return true;
}

static unsigned pds_finish(struct pds_row *row, unsigned phase, uint32_t hash, uint32_t ref_first,
                           uint32_t mi_version, bool publication, bool paused)
{
    struct pbp_row *const r = &row->base;
    r->clock = PBR_LIVE.base;
    row->pub_word = PBR_LIVE.prev_cause;
    row->beam_after = vi[4];

    const struct pbd_clock *const c = &r->clock.base.base;
    const uint32_t before_half = c->tap_lo - r->clock.last_value;
    const uint32_t close_half = r->clock.cause_open - c->tap_hi;
    if (!pbp_launch_valid_at_phase(r, phase) || before_half > 1 || close_half > 1 ||
        c->tap_lo - c->phase[2] < row->pad / 2 || c->tap_lo - c->phase[2] > row->pad / 2 + 48 ||
        c->tap_hi - c->tap_lo > 256 || c->tap_hi - c->tap_lo < 1)
        r->flags |= BAD_PHASE;
    const uint32_t values[] = {0, row->active ? PI_DMA_BUSY : 0, domain[0], c->tapped, mi_version};
    if (r->observer == PDS_RAM) {
        if (!pds_word(c->tapped, ref_first))
            r->flags |= BAD_DATA;
    } else if (r->observer >= PDC_UNCACHED) {
        if (c->tapped != PDC_RAM_WORD)
            r->flags |= BAD_DATA;
    } else if (r->observer == PDS_CAUSE) {
        if (!row->active && (c->tapped & IP2))
            r->flags |= BAD_DATA;
    } else if (r->observer == PDS_SP || r->observer == PDS_DPC) {
        /* DPC_CLOCK advances even with the command cursor parked.
           Check its 24-bit value and the same parked device state. */
        const bool valid = r->observer == PDS_SP ? c->tapped == *sp : !(c->tapped & 0xff000000u);
        if (!valid || (*sp & 0xdu) != 1 || (*dp & 0x742))
            r->flags |= BAD_DATA;
    } else if (r->observer == PDS_STATUS && row->active && r->bytes < PDS_BYTES) {
        if (c->tapped & ~(PI_DMA_BUSY | PI_IRQ))
            r->flags |= BAD_DATA;
    } else if (c->tapped != values[r->observer] || (r->observer == PDS_VI && c->tapped > 0x3ff)) {
        r->flags |= BAD_DATA;
    }

    if (publication && row->pub_age &&
        (!pds_word(row->pub_word, ref_first) ||
         r->clock.cause_close - c->phase[2] < row->pub_age ||
         r->clock.end_cause - r->clock.cause_close > 256))
        r->flags |= BAD_DATA;

    if (row->active) {
        const bool bracket = publication || row->pad == PDS2_QUIET_PAD || c->raw.lo;
        if (!(c->cause & IP2) || c->raw.hi - c->issue_hi > 8192 ||
            (bracket && (!c->raw.lo || c->raw.hi - c->raw.lo > 24)))
            r->flags |= BAD_IRQ;
        return pbp_finish_refresh(r, hash, paused);
    }

    r->end_pi = pi[REG_STATUS];
    r->end_mi = *mi;
    r->end_dram = pi[REG_DRAM];
    r->end_cart = pi[REG_CART];
    r->ri_after = *ri;
    if ((r->end_pi & 15) || (r->end_mi & MI_PI) || (c->cause & IP2) ||
        r->end_dram != PBP_DEST || r->end_cart != PBP_SOURCE ||
        ((c->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_IRQ;
    data_cache_hit_invalidate(pbp_buffer, r->bytes + 2 * PBD_GUARD);
    for (unsigned i = 0; i < (r->bytes + 2 * PBD_GUARD) / 4; ++i)
        r->guards += pbp_buffer[i] != SENTINEL_WORD;
    if (r->guards)
        r->flags |= BAD_DATA;
    return r->flags;
}

static unsigned pds_transfer(struct pds_packet *p, struct pds_row *row, unsigned phase, uint32_t hash)
{
    if (!pds_prepare(row))
        return BAD_SETUP;
    ((void (*)(struct pbr_live *, void *))CODE)(&PBR_LIVE, CODE);
    return pds_finish(row, phase, hash, p->ref_first, p->mi_version, p->header.magic == PDS_MAGIC, false);
}

static unsigned pds_age(unsigned profile, unsigned i)
{
    if (!profile)
        return pds_compact[i];
    if (profile == PDS_SCOUT)
        return 2072 + 16 * i;
    if (i < 4)
        return pds_anchors[i];
    if (i < 4 + PDS_DENSE)
        return PDS_FIRST + i - 4;
    return pds_anchors[4];
}

static const uint8_t pds_pi_clocks[] = {25, 26, 25};
static const uint8_t pds_mi_clocks[] = {15, 15, 14};

static unsigned pds_read_phase(const struct pds_row *row, uint32_t started)
{
    const struct pbp_row *const base = &row->base;
    const struct pbd_clock *const c = &base->clock.base.base;
    const unsigned open_half = 1 - (c->tap_lo - base->clock.last_value);
    /* Matched visits compare a slot in the six-clock cycle even when
       their Count stamps fall on opposite sides of rollover. */
    return accu_count_phase_unwrap(2 * (c->tap_lo % 3) + open_half + 1, c->tap_lo, started) % 6;
}

static unsigned pds_read_response(const struct pds_row *row)
{
    const struct pbp_row *const base = &row->base;
    const struct pbd_clock *const c = &base->clock.base.base;
    const unsigned open_half = 1 - (c->tap_lo - base->clock.last_value);
    const unsigned close_half = base->clock.cause_open - c->tap_hi;
    return 2 * (c->tap_hi - c->tap_lo) + close_half - open_half;
}

/* As in the PI register-pair test, use only the isolated PI_STATUS
 * replies to recover the bus phase relative to free-running Count.
 * The active reads and the other ports test the selected origin. */
static unsigned pds_phase_reference(const struct pds_packet *p)
{
    unsigned candidates = 7;
    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct pds_row *const row = &p->rows[i];
        if (row->active || row->base.observer != PDS_STATUS)
            continue;
        const unsigned raw_phase = pds_read_phase(row, p->header.elapsed);
        const unsigned response = pds_read_response(row);
        unsigned supported = 0;
        for (unsigned origin = 0; origin < 3; ++origin)
            supported |= (unsigned)(response == pds_pi_clocks[(raw_phase + origin) % 3]) << origin;
        candidates &= supported;
    }
    if (!candidates || (candidates & (candidates - 1)))
        return 3;
    return __builtin_ctz(candidates);
}

static unsigned pds_visit(struct pds_packet *p, struct pds_row *row, unsigned phase,
                          unsigned irq_age, uint32_t hash)
{
    /* Keep the bounded refresh wait and transfer on the same Count lap. */
    uint32_t now = TICKS_READ();
    while (now >= UINT32_MAX - 0x20000u)
        now = TICKS_READ();
    const unsigned raw_phase = (phase + 6 - 2 * (now < p->header.elapsed)) % 6;
    const unsigned pub_age = p->header.magic == PDS_MAGIC ? row->pub_age : 0;
    pds_install(row->base.observer, row->active, pub_age, raw_phase, irq_age);
    return pds_transfer(p, row, raw_phase, hash);
}

static unsigned pds_calibrate(struct pds_packet *p)
{
    for (unsigned i = 0; i < LEN(pds_reference_pads); ++i) {
        struct pds_row *const row = &p->rows[p->header.complete++];
        *row = (struct pds_row){.base = {.bytes = PDS_BYTES, .age = pbp_ages[0], .observer = PDS_STATUS},
                                .pad = pds_reference_pads[i]};
        row->base.flags = pds_visit(p, row, 0, PDS_IRQ_AGE, p->ref_hash);
        if (row->base.flags) {
            p->header.flags |= row->base.flags;
            return 3;
        }
    }
    return pds_phase_reference(p);
}

/* Qualify the stable launch/read relationship and the short return
 * stretch around the first drain. RAM taps grade their words separately. */
static void pds_grade(struct pds_packet *p, unsigned origin)
{
    if (pds_phase_reference(p) != origin) {
        p->header.flags |= BAD_PHASE;
        return;
    }
    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct pds_row *const row = &p->rows[i];
        const struct pbp_row *const base = &row->base;
        const struct pbd_clock *const c = &base->clock.base.base;
        const unsigned launch_half = c->phase[1] - c->phase[0] - 1;
        const unsigned open_half = 1 - (c->tap_lo - base->clock.last_value);
        const unsigned opening = 2 * (c->tap_lo - c->phase[2]) + open_half - launch_half;
        accu_timing_in_range(opening, row->pad + 13, row->pad + 13);

        if (base->observer != PDS_RAM) {
            const unsigned phase = (pds_read_phase(row, p->header.elapsed) + origin) % 3;
            const unsigned response = pds_read_response(row);
            const unsigned idle_response = base->observer == PDS_DRY ? 3 :
                base->observer == PDS_MI ? pds_mi_clocks[phase] : pds_pi_clocks[phase];
            const bool overlapping = row->active && base->observer != PDS_DRY && base->observer != PDS_MI &&
                                     row->pad >= 2321 && row->pad <= 2329;
            accu_timing_in_range(response, idle_response + (overlapping ? 2 : 0),
                                idle_response + (overlapping ? 5 : 0));
        }
        if (row->active) {
            const struct band completion = pbp_completion(base);
            accu_timing_overlaps(2 * completion.lo, 2 * completion.hi, 2 * 2311, 2 * 2320);
        }
    }
}

static void pds_capture(struct accu_result *result);

#include "pi_drain_reply_length.inc"
#include "pi_reciprocal_command_cut.inc"
#include "pi_reciprocal_ram.inc"

static void pds_capture(struct accu_result *result)
{
    (void)result;
    struct pds_packet *const p = &PDS_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PDS_ID, p, pds_capture_bytes(p));
}

static void pds_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct pds_packet *const p = &PDS_PACKET;
    const unsigned profile = accu_test_argument();
    if (profile >= PDC_RAM_FORWARD) {
        pdc_ram_test(result, profile);
        return;
    }
    if (profile >= PDC_FORWARD) {
        pdc_test(result, profile);
        return;
    }
    if (profile >= PDS2_FORWARD) {
        pds2_test(result, p, profile);
        return;
    }
    const unsigned ages = !profile ? LEN(pds_compact) :
        profile == PDS_SCOUT ? PDS_SCOUT_COUNT : PDS_DENSE + LEN(pds_anchors);
    const unsigned single = ages * PDS_ARMS;
    const unsigned expected = single + (profile && profile != PDS_SCOUT ? PDS_PUBLICATION_ROWS : 0);
    const bool ready = pbd_setup(&p->header, TICKS_READ(), profile, PDS_MAGIC, 2,
                                 sizeof(struct pds_row), expected, 0);
    p->header.full = profile;
    p->header.source = PBP_SOURCE;
    p->header.dest = PBP_DEST;
    p->header.primes[0] = PBP_PRIME;
    p->header.primes[1] = 0;
    p->header.poll = (uintptr_t)CODE + 4 * PDS_OFFSET(pds_cause);
    p->load_pc = (uintptr_t)CODE + 4 * PDS_OFFSET(pds_read);
    p->ref_hash = p->ref_first = p->mi_version = 0;
    accu_after_cleanup(pds_capture);
    if (!ready || pds_end - pds_dispatch > (PDS_CODE_LIMIT - PCS_CODE_BYTES) / 4) {
        p->header.flags = BAD_SETUP;
        goto done;
    }
    /* The short transfer does not reach PBR1's same-page primer. */
    data_cache_hit_writeback_invalidate((void *)(PBP_PRIME | 0x80000000), 16);
    *(volatile uint32_t *)(PBP_PRIME | 0xa0000000) = SENTINEL_WORD;
    p->ref_hash = pds_reference();
    p->ref_first = pbp_reference[0];
    p->mi_version = *(volatile const uint32_t *)pds_ports[PDS_MI];
    if (p->ref_first == SENTINEL_WORD) {
        p->header.flags = BAD_DATA;
        goto done;
    }

    const unsigned origin = pds_calibrate(p);
    if (origin == 3) {
        p->header.flags |= BAD_PHASE;
        goto done;
    }
    if (!profile)
        pdc_prepare_compact(p, origin);
    p->header.complete = 0;
    /* Select the even Count phase that lands in bus phase zero. */
    const unsigned launch_phase = 2 * origin;
    for (unsigned i = 0; i < expected; ++i) {
        const unsigned index = profile == PDS_REVERSE ? expected - 1 - i : i;
        struct pds_row *const row = &p->rows[p->header.complete++];
        *row = (struct pds_row){.base = {.bytes = PDS_BYTES, .age = pbp_ages[0]}};
        if (index < single) {
            const unsigned arm = index % PDS_ARMS;
            row->base.observer = arm == 2 * PDS_PORTS ? PDS_RAM : arm % PDS_PORTS;
            row->active = arm < PDS_PORTS || row->base.observer == PDS_RAM;
            row->pad = pds_age(profile, index / PDS_ARMS);
        } else {
            const unsigned cell = index - single;
            row->base.observer = pds_pub_ports[cell % LEN(pds_pub_ports)];
            row->pub_age = pds_pub_ages[cell / LEN(pds_pub_ports) % LEN(pds_pub_ages)];
            row->pad = pds_pub_pads[cell / (LEN(pds_pub_ports) * LEN(pds_pub_ages))];
            row->active = true;
        }
        row->base.flags = pds_visit(p, row, launch_phase, PDS_IRQ_AGE, p->ref_hash);
        p->header.flags |= row->base.flags;
        if (row->base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
            break;
    }
    pbd_final_checks(&p->header);
    if (!p->header.flags) {
        pds_grade(p, origin);
        if (!profile && !p->header.flags) {
            p->header.flags |= pdc_run_compact(result, p);
            if (!p->header.flags)
                p->header.flags |= pdc_ram_append_compact(result);
        }
    }
done:
    if (p->header.complete != expected)
        p->header.flags |= BAD_SETUP;
    accu_exact(result, p->header.flags, 0);
}

static const struct accu_parameter_range pds_ranges[] = {
    {PDS_FORWARD, PDS_REVERSE, 1, "Single read, forward or reciprocal phase sweep"},
    {PDS_SCOUT, PDS_SCOUT, 1, "Wide first-buffer aperture survey"},
    {PDS2_FORWARD, PDS2_REVERSE, 1, "Drain length and pulse width, forward or reciprocal"},
    {PDS2_SURVEY, PDS2_SURVEY, 1, "Wide drain length and pulse aperture survey"},
    {PDC_FORWARD, PDC_REVERSE, 1, "Independent Cause cuts, forward or reciprocal"},
    {PDC_PAUSED, PDC_PAUSED, 1, "Independent Cause cuts, refresh paused"},
    {PDC_PORT_FORWARD, PDC_PORT_REVERSE, 1, "PI register destinations, forward or reciprocal"},
    {PDC_RAM_FORWARD, PDC_RAM_REVERSE, 1, "PI and independent RAM admission, forward or reciprocal"},
};
static const struct accu_parameters pds_parameters = {.ranges = pds_ranges, .range_count = LEN(pds_ranges)};
const struct accu_test_meta accu_meta_2683 = {.parameters = &pds_parameters};
