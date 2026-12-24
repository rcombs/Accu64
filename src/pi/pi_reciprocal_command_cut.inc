#include "refresh.h"

enum {
    PDC_FORWARD = 7, PDC_REVERSE, PDC_PAUSED, PDC_PORT_FORWARD, PDC_PORT_REVERSE,
    PDC_RAM_FORWARD, PDC_RAM_REVERSE, PDC_RAM_VERSION = 3,
    PDC_MAGIC = 0x50444331, /* PDC1 */
    PDC_FIRST_OPEN = 2328, PDC_OPENS = 21, PDC_CUT = 4630, PDC_STEP = 1, PDC_CUTS = 12,
    PDC_PAUSE_AGE = 4096, PDC_BAD_CUT = 64, PDC_BAD_TIMING = 128,
    PDC_PORT_FIRST = 2330, PDC_PORT_OPENS = 13, PDC_LEGACY_PORTS = 4,
};
static const uint8_t pdc_ports[] = {PDS_DRY, PDS_MI, PDS_STATUS, PDS_VI, PDS_SP, PDS_DPC};
static const uint16_t pdc_pause_opens[] = {2330, 2333, 2334, 2337, 2338, 2342, 2345};
static const uint16_t pdc_compact_opens[] = {2328, 2333, 2336, 2339};
enum {
    PDC_ROWS = PDC_PORT_OPENS * LEN(pdc_ports) * (PDC_CUTS + 1),
    PDC_BASE_ROWS = LEN(pds_compact) * PDS_ARMS,
    PDC_COMPACT_ROWS = LEN(pdc_compact_opens) * LEN(pdc_ports) * 3,
    PDC_COMPACT_OFFSET = offsetof(struct pds_packet, rows) + PDC_BASE_ROWS * sizeof(struct pds_row),
    PDC_BASE_WITH_PORTS_VERSION = 4,
};
_Static_assert(PDC_ROWS >= PDC_OPENS * PDC_LEGACY_PORTS * PDC_CUTS,
               "PDC1 also reserves room for the original full sweep");
static const struct pdc_effect {
    uint8_t read, cause;
} pdc_effects[PDC_OPENS] = {
    [2330 - PDC_FIRST_OPEN] = {0, 2}, [2331 - PDC_FIRST_OPEN] = {0, 3},
    [2332 - PDC_FIRST_OPEN] = {0, 3}, [2333 - PDC_FIRST_OPEN] = {0, 5},
    [2334 - PDC_FIRST_OPEN] = {3, 0}, [2335 - PDC_FIRST_OPEN] = {3, 0},
    [2336 - PDC_FIRST_OPEN] = {3, 2}, [2337 - PDC_FIRST_OPEN] = {3, 3},
    [2338 - PDC_FIRST_OPEN] = {3, 3}, [2339 - PDC_FIRST_OPEN] = {5, 0},
    [2340 - PDC_FIRST_OPEN] = {3, 0}, [2341 - PDC_FIRST_OPEN] = {3, 0},
    [2342 - PDC_FIRST_OPEN] = {2, 0},
};

struct pdc_live {
    struct pbr_live base;
    uint32_t stamp[4], cause, target, tags[2];
};
struct pdc_row {
    struct pds_row base;
    uint32_t stamp[4], cause, cut, paused_ri;
};
struct pdc_packet {
    struct pbd_header header;
    uint32_t load_pc, ref_hash, ref_first, mi_version;
    uint32_t origin, cut_pc, first_cut, cut_step, cuts, started;
    struct pds_row calibration[LEN(pds_reference_pads)];
    struct pdc_row rows[PDC_ROWS];
};
#define PDC_LIVE (*(struct pdc_live *)(ACCU_SCRATCH(isolated_fill_live) + 0x100))
#define PDC_PACKET (*(struct pdc_packet *)ACCU_SCRATCH(probe_packet))
#define PDC_COMPACT_PACKET (*(struct pdc_packet *)(ACCU_SCRATCH(probe_packet) + PDC_COMPACT_OFFSET))
#define PDC_OFFSET(symbol) (PDC_CODE_BASE / 4 + ((symbol) - pdc_image))

extern const uint32_t pdc_image[], pdc_end[], pdc_age[], pdc_half[], pdc_sample[], pdc_terminal[], pdc_save[];
extern const uint32_t pdc_paused_anchor[], pdc_prime_jump[], ppr_prime_resume[];
extern const uint32_t pdc_ram_prepare[], pdc_ram_cold[], pdc_ram_anchor_jump[], pdc_ram_tags[], pdc_ram_save_jump[];

_Static_assert(offsetof(struct pdc_live, stamp) == PDC_STAMPS && offsetof(struct pdc_live, cause) == PDC_CAUSE &&
               offsetof(struct pdc_live, target) == PDC_TARGET && offsetof(struct pdc_live, tags) == PDC_TAG_BEFORE &&
               sizeof PDC_LIVE <= PBD_STACK_TOP - 80 &&
               sizeof(struct pdc_row) == 220 && offsetof(struct pdc_packet, rows) == 740 &&
               PDC_COMPACT_OFFSET + sizeof PDC_COMPACT_PACKET <= ACCU_probe_packet_BYTES &&
               PDC_COMPACT_OFFSET % _Alignof(struct pdc_packet) == 0 &&
               sizeof PDC_PACKET <= ACCU_probe_packet_BYTES && PDC_CODE_BASE == PDS_CODE_LIMIT &&
               PDC_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               2 * LEN(pdc_pause_opens) <= PDC_OPENS, "PDC1 image, trace and reciprocal schedules");
_Static_assert((PDC_RAM_CACHED & 0x1fffffffu) >= PBP_REF + PBP_MAX &&
               (PDC_RAM_CACHED & 0x1fffffffu) + 16 <= ACCU_EXPANSION_FIXTURE_END &&
               ((PDC_RAM_CACHED & 0x1fffffffu) >> 21) != (PBP_DEST >> 21),
               "PDC1 RAM observer belongs to a separate RDRAM chip");

static void pdc_install(unsigned port, unsigned phase, unsigned cut, bool active, bool paused, bool ram)
{
    uint32_t image[PDC_CODE_BYTES / 4] = {0};
    pds_image(image, port, active, 0, phase, PDS_IRQ_AGE);
    memcpy(image + PDC_CODE_BASE / 4, pdc_image, 4 * (pdc_end - pdc_image));
    image[pcs_warm_end - pbd_runner] = (*pcs_warm_end & 0xffff0000u) | PDC_CODE_BYTES;
    image[PDS_OFFSET(pds_publish_select)] = pds_branch(PDS_OFFSET(pds_publish_select), PDC_OFFSET(pdc_image));
    image[PDC_OFFSET(pdc_age)] = (*pdc_age & 0xffff0000u) | (active ? cut / 2 - 3 : 0);
    image[PDC_OFFSET(pdc_half)] = *pdc_half - (cut & 1u);
    image[PDC_OFFSET(pdc_save)] = pds_branch(PDC_OFFSET(pdc_save), PDS_OFFSET(pds_done));
    if (paused) {
        image[pcs_before_prime - pbd_runner] = pds_branch(pcs_before_prime - pbd_runner, PDC_OFFSET(pdc_paused_anchor));
        image[PDC_OFFSET(pdc_prime_jump)] = pds_branch(PDC_OFFSET(pdc_prime_jump), ppr_prime_resume - pbd_runner);
    }
    if (ram) {
        image[pcs_before_prime - pbd_runner] = pds_branch(pcs_before_prime - pbd_runner, PDC_OFFSET(pdc_ram_prepare));
        image[PDC_OFFSET(pdc_ram_anchor_jump)] = pds_branch(PDC_OFFSET(pdc_ram_anchor_jump), pcs_anchor - pbd_runner);
        if (port == PDC_HOT)
            image[PDC_OFFSET(pdc_ram_cold)] = 0;
        const unsigned exit = active ? PDC_OFFSET(pdc_save) : PDS_OFFSET(pds_idle);
        image[exit] = pds_branch(exit, PDC_OFFSET(pdc_ram_tags));
        image[PDC_OFFSET(pdc_ram_save_jump)] = pds_branch(PDC_OFFSET(pdc_ram_save_jump), PDS_OFFSET(pds_done));
    }
    accu_install_code(CODE, image, sizeof image);
}

static bool pdc_tag(uint32_t tag, bool resident)
{
    const uint32_t address = ((PDC_RAM_CACHED & 0x1ffff000u) >> 4);
    return resident ? (tag & 0x0fffffc0u) == (address | 0xc0u) : !(tag & 0xc0u);
}

static void pdc_capture(struct accu_result *result)
{
    (void)result;
    struct pdc_packet *const p = &PDC_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PDS_ID, p, offsetof(struct pdc_packet, rows) + p->header.complete * sizeof(struct pdc_row));
}

static unsigned pdc_opening(const struct pdc_row *r)
{
    const struct pbd_clock *const c = &r->base.base.clock.base.base;
    const unsigned before = r->stamp[1] - r->stamp[0];
    const unsigned after = r->stamp[3] - r->stamp[2];
    const unsigned half = c->phase[1] - c->phase[0] - 1;
    if (before > 1 || after > 1 || before + after != 1 || r->stamp[2] - r->stamp[1] != 1 || half > 1)
        return 0;
    return 2 * (r->stamp[1] - c->phase[2]) + 2 - before - half;
}

static unsigned pdc_visit(struct accu_result *result, struct pdc_packet *p, struct pdc_row *r, bool paused, bool ram)
{
    uint32_t now = TICKS_READ();
    /* The paused arm can recover a full refresh sweep before its offer. */
    while (now >= UINT32_MAX - 0x100000u)
        now = TICKS_READ();
    const unsigned phase = (2 * p->origin + 6 - 2 * (now < p->started)) % 6;
    const unsigned port = r->base.base.observer;
    pdc_install(port, phase, r->cut, r->base.active, paused, ram);
    if (!pds_prepare(&r->base))
        return BAD_SETUP;
    bool resumed = true;
    if (paused) {
        struct accu_refresh_edge edge;
        if (!accu_refresh_rising_window(result, false, &edge))
            return BAD_SETUP;
        PCS_LIVE.edge[0] = edge.lower;
        PCS_LIVE.edge[1] = edge.upper;
        PDC_LIVE.target = edge.upper + PDC_PAUSE_AGE;
    }
    ((void (*)(struct pdc_live *, void *))CODE)(&PDC_LIVE, CODE);
    if (paused) {
        r->paused_ri = *ri;
        resumed = accu_refresh_resume(result);
    }
    if (r->base.active) {
        memcpy(r->stamp, PDC_LIVE.stamp, sizeof r->stamp);
        r->cause = PDC_LIVE.cause;
    }
    unsigned flags = pds_finish(&r->base, phase, p->ref_hash, p->ref_first, p->mi_version, false, paused);
    const struct pbd_clock *const c = &r->base.base.clock.base.base;
    if (!resumed || (paused && (r->paused_ri != c->ri_before || (r->paused_ri & RI_ENABLE))))
        flags |= BAD_SETUP;
    if ((r->base.active && pdc_opening(r) != r->cut) || pds2_opening(&r->base) != r->base.pad + 13)
        flags |= PDC_BAD_CUT;
    if (ram) {
        r->base.observer_tag_before = PDC_LIVE.tags[0];
        r->base.observer_tag_after = PDC_LIVE.tags[1];
        if (!pdc_tag(r->base.observer_tag_before, port == PDC_HOT) ||
            !pdc_tag(r->base.observer_tag_after, port == PDC_HOT || port == PDC_COLD))
            flags |= BAD_DATA;
    }
    return flags;
}

static void pdc_score(struct accu_result *result, struct pdc_packet *p)
{
    /* Each port cohort uses the same verified single-clock aperture and
       intersecting RI ages. Grade each observed Cause bit directly. */
    for (unsigned base = 0; base < p->header.complete; base += PDC_LEGACY_PORTS) {
        const uint32_t bank = p->rows[base].base.base.clock.base.base.ri_before;
        int32_t lo = 0, hi = INT32_MAX;
        for (unsigned i = 0; i < PDC_LEGACY_PORTS; ++i) {
            struct pdc_row *const r = &p->rows[base + i];
            const unsigned opening = pds2_opening(&r->base);
            const unsigned port = r->base.base.observer;
            const struct pdc_effect effect = port == PDS_STATUS || port == PDS_VI ?
                                             pdc_effects[opening - PDC_FIRST_OPEN] : (struct pdc_effect){0};
            const unsigned phase = (opening + 1) % 3;
            const unsigned idle = port == PDS_DRY ? 3 : port == PDS_MI ? pds_mi_clocks[phase] : pds_pi_clocks[phase];
            const unsigned observed = pds_read_response(&r->base), expected = idle + effect.read;
            const bool pending = r->cause & IP2, wanted = r->cut >= 4633u + effect.cause;
            accu_timing_check(result, observed, expected, expected);
            accu_timing_check(result, pending, wanted, wanted);
            if (observed != expected || pending != wanted)
                r->base.base.flags |= PDC_BAD_TIMING;

            const struct band age = pbp_opening(&r->base.base);
            if (age.lo > lo)
                lo = age.lo;
            if (age.hi < hi)
                hi = age.hi;
            if (r->base.base.clock.base.base.ri_before != bank)
                r->base.base.flags |= BAD_PHASE;
            p->header.flags |= r->base.base.flags;
        }
        if (lo > hi)
            p->header.flags |= BAD_PHASE;
    }
    if (p->header.flags & ~PDC_BAD_TIMING)
        accu_exact(result, p->header.flags & ~PDC_BAD_TIMING, 0);
}

/* The original single-port sweep established the phase-indexed
   reply and Cause shifts for PI_STATUS and VI_CURRENT. The parked
   SP_STATUS and DPC_CLOCK comparison uses separate idle replies
   and checks those same shifts at each realized aperture. */
static struct pdc_effect pdc_port_effect(unsigned port, unsigned opening)
{
    if (port == PDS_DRY || port == PDS_MI)
        return (struct pdc_effect){0};
    return pdc_effects[opening - PDC_FIRST_OPEN];
}

static unsigned pdc_first_pending(unsigned port, unsigned opening)
{
    return 4633 + pdc_port_effect(port, opening).cause;
}

static void pdc_port_score(struct pdc_packet *p, unsigned cohort)
{
    for (unsigned base = 0; base < p->header.complete; base += cohort) {
        const uint32_t bank = p->rows[base].base.base.clock.base.base.ri_before;
        unsigned parked[LEN(pds_ports)] = {0};
        int32_t lo = 0, hi = INT32_MAX;
        for (unsigned i = base; i < base + cohort; ++i) {
            const struct pdc_row *const r = &p->rows[i];
            if (!r->base.active)
                parked[r->base.base.observer] = pds_read_response(&r->base);

            const struct band age = pbp_opening(&r->base.base);
            if (age.lo > lo)
                lo = age.lo;
            if (age.hi < hi)
                hi = age.hi;
            if (r->base.base.clock.base.base.ri_before != bank)
                p->header.flags |= BAD_PHASE;
        }
        if (lo > hi)
            p->header.flags |= BAD_PHASE;
        if (p->header.flags & BAD_PHASE)
            return;

        for (unsigned i = base; i < base + cohort; ++i) {
            struct pdc_row *const r = &p->rows[i];
            const unsigned port = r->base.base.observer;
            const unsigned opening = pds2_opening(&r->base);
            const unsigned phase = (opening + 1) % 3;
            const int32_t read = pds_read_response(&r->base);
            bool ok;
            if (!r->base.active) {
                const unsigned expected = port == PDS_DRY ? 3 :
                    port == PDS_MI ? pds_mi_clocks[phase] : pds_pi_clocks[phase];
                ok = accu_timing_in_range(read, expected, expected);
            } else {
                const unsigned extra = pdc_port_effect(port, opening).read;
                ok = accu_timing_in_range(read - (int32_t)parked[port], extra, extra);
                /* A wrong sample bounds the signed error in CPU clocks.
                   A correct sample contributes zero to the verdict. */
                const int32_t offset = (int32_t)r->cut - (int32_t)pdc_first_pending(port, opening);
                const bool pending = r->cause & IP2;
                const int32_t error = pending ? (offset < 0 ? offset : 0) :
                                               (offset >= 0 ? offset + 1 : 0);
                ok = accu_timing_in_range(error, 0, 0) && ok;
            }
            if (!ok) {
                r->base.base.flags |= PDC_BAD_TIMING;
                p->header.flags |= PDC_BAD_TIMING;
            }
        }
    }
}

static void pdc_layout(struct pdc_packet *p, unsigned origin)
{
    p->header.magic = PDC_MAGIC;
    p->header.stride = sizeof(struct pdc_row);
    p->header.poll = (uintptr_t)CODE + 4 * PDC_OFFSET(pdc_terminal);
    p->header.complete = 0;
    p->origin = origin;
    p->cut_pc = (uintptr_t)CODE + 4 * PDC_OFFSET(pdc_sample);
    p->first_cut = PDC_CUT;
    p->cut_step = PDC_STEP;
    p->cuts = PDC_CUTS;
    p->started = p->header.elapsed;
}

static void pdc_prepare_compact(const struct pds_packet *cal, unsigned origin)
{
    struct pdc_packet *const p = &PDC_COMPACT_PACKET;
    p->header = cal->header;
    p->load_pc = cal->load_pc;
    p->ref_hash = cal->ref_hash;
    p->ref_first = cal->ref_first;
    p->mi_version = cal->mi_version;
    memcpy(p->calibration, cal->rows, sizeof p->calibration);
    pdc_layout(p, origin);
    p->header.expected = PDC_COMPACT_ROWS;
}

/* Keep the existing Default PDS1 rows and append the new controls.
   Each opening has a parked visit and two Cause cuts per endpoint. */
static unsigned pdc_run_compact(struct accu_result *result, struct pds_packet *parent)
{
    struct pdc_packet *const p = &PDC_COMPACT_PACKET;
    parent->header.version = PDC_BASE_WITH_PORTS_VERSION;
    for (unsigned i = 0; i < LEN(pdc_compact_opens); ++i) {
        const unsigned opening = pdc_compact_opens[i];
        for (unsigned j = 0; j < LEN(pdc_ports); ++j) {
            const unsigned port = pdc_ports[j];
            for (unsigned slot = 0; slot < 3; ++slot) {
                struct pdc_row *const r = &p->rows[p->header.complete++];
                *r = (struct pdc_row){.base = {.base = {.bytes = PDS_BYTES, .age = pbp_ages[0], .observer = port},
                                             .pad = opening - 13, .active = slot != 0},
                                      .cut = slot ? pdc_first_pending(port, opening) + slot - 2 : 0};
                r->base.base.flags = pdc_visit(result, p, r, false, false);
                p->header.flags |= r->base.base.flags;
                if (r->base.base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
                    goto done;
            }
        }
    }
    pbd_final_checks(&p->header);
done:
    p->header.elapsed = TICKS_READ() - p->started;
    if (!p->header.flags)
        pdc_port_score(p, LEN(pdc_ports) * 3);
    return p->header.flags & ~PDC_BAD_TIMING;
}

static size_t pds_capture_bytes(const struct pds_packet *p)
{
    const size_t base = offsetof(struct pds_packet, rows) + p->header.complete * sizeof(struct pds_row);
    if (p->header.version != PDC_BASE_WITH_PORTS_VERSION)
        return base;
    return base + offsetof(struct pdc_packet, rows) + PDC_COMPACT_PACKET.header.complete * sizeof(struct pdc_row);
}

static struct pdc_packet *pdc_prepare_scope(struct accu_result *result, unsigned profile, unsigned expected)
{
    struct pds_packet *const cal = &PDS_PACKET;
    const bool ready = pbd_setup(&cal->header, TICKS_READ(), true, PDS2_MAGIC, 2,
                                 sizeof(struct pdc_row), expected, 0);
    cal->header.full = profile;
    cal->header.source = PBP_SOURCE;
    cal->header.dest = PBP_DEST;
    cal->header.primes[0] = PBP_PRIME;
    cal->header.primes[1] = 0;
    cal->header.poll = (uintptr_t)CODE + 4 * PDS_OFFSET(pds_cause);
    cal->load_pc = (uintptr_t)CODE + 4 * PDS_OFFSET(pds_read);
    cal->ref_hash = cal->ref_first = cal->mi_version = 0;
    unsigned origin = 3;
    if (ready && pds_end - pds_dispatch <= (PDS_CODE_LIMIT - PCS_CODE_BYTES) / 4) {
        data_cache_hit_writeback_invalidate((void *)(PBP_PRIME | 0x80000000), 16);
        *(volatile uint32_t *)(PBP_PRIME | 0xa0000000) = SENTINEL_WORD;
        cal->ref_hash = pds_reference();
        cal->ref_first = pbp_reference[0];
        cal->mi_version = *(volatile const uint32_t *)pds_ports[PDS_MI];
        if (cal->ref_first != SENTINEL_WORD)
            origin = pds_calibrate(cal);
    }

    struct pdc_packet *const p = &PDC_PACKET;
    memmove(p->calibration, cal->rows, sizeof p->calibration);
    pdc_layout(p, origin);
    accu_after_cleanup(pdc_capture);
    if (origin == 3)
        p->header.flags |= BAD_SETUP;
    return p;
}

static void pdc_test(struct accu_result *result, unsigned profile)
{
    const bool paused = profile == PDC_PAUSED;
    const bool ports = profile >= PDC_PORT_FORWARD;
    const unsigned opens = paused ? LEN(pdc_pause_opens) : ports ? PDC_PORT_OPENS : PDC_OPENS;
    const unsigned port_count = ports ? LEN(pdc_ports) : PDC_LEGACY_PORTS;
    const unsigned slots = PDC_CUTS + ports;
    const unsigned cells = opens * port_count * slots;
    const unsigned expected = paused ? 2 * cells : cells;
    struct pdc_packet *const p = pdc_prepare_scope(result, profile, expected);
    if (p->header.flags || (paused && !accu_refresh_begin(result))) {
        p->header.flags |= BAD_SETUP;
        goto done;
    }

    for (unsigned i = 0; i < expected; ++i) {
        const unsigned visit = paused ? i / cells : (profile == PDC_REVERSE || profile == PDC_PORT_REVERSE);
        const unsigned slot = i % cells;
        const unsigned cell = visit ? cells - 1 - slot : slot;
        const unsigned rest = cell / port_count;
        const unsigned pos = rest / slots;
        const unsigned opening = paused ? pdc_pause_opens[pos] : (ports ? PDC_PORT_FIRST : PDC_FIRST_OPEN) + pos;
        const unsigned cut = rest % slots;
        const bool active = cut < PDC_CUTS;
        struct pdc_row *const r = &p->rows[p->header.complete++];
        *r = (struct pdc_row){.base = {.base = {.visit = visit, .bytes = PDS_BYTES,
                                               .age = paused ? PDC_PAUSE_AGE : pbp_ages[0],
                                               .observer = pdc_ports[cell % port_count]},
                                     .pad = opening - 13, .active = active},
                             .cut = active ? PDC_CUT + cut * PDC_STEP : 0};
        r->base.base.flags = pdc_visit(result, p, r, paused, false);
        p->header.flags |= r->base.base.flags;
        if (r->base.base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
            goto done;
    }
    pbd_final_checks(&p->header);
done:
    if (p->header.complete != expected)
        p->header.flags |= BAD_SETUP;
    accu_exact(result, p->header.flags, 0);
    if (paused)
        accu_refresh_cleanup(result);
    if (!p->header.flags && result->kind == ACCU_EQUAL) {
        if (ports) {
            pdc_port_score(p, port_count * slots);
            if (p->header.flags & ~PDC_BAD_TIMING)
                accu_exact(result, p->header.flags & ~PDC_BAD_TIMING, 0);
        } else {
            pdc_score(result, p);
        }
    }
}
