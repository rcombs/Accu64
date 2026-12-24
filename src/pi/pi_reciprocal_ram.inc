static const uint8_t pdc_ram_ports[] = {PDS_DRY, PDC_UNCACHED, PDC_COLD, PDC_HOT};
static const uint16_t pdc_ram_compact_opens[] = {2321, 2322, 2324, 2325, 2338, 2339, 2340, 2341};
enum { PDC_RAM_FIRST = 2320, PDC_RAM_OPENS = 23, PDC_RAM_SLOTS = 3, PDC_RAM_DRY_CUT = 4633,
       PDC_RAM_DELAY_FIRST = 2322, PDC_RAM_READ_STALL = 2339, PDC_RAM_LAST_CUT = 4650,
       PDC_RAM_COHORT = LEN(pdc_ram_ports) * PDC_RAM_SLOTS };
_Static_assert(PDC_RAM_OPENS * PDC_RAM_COHORT <= PDC_ROWS,
               "PDC1 focused RAM sweep fits the existing packet");
_Static_assert(PDC_COMPACT_ROWS + LEN(pdc_ram_compact_opens) * PDC_RAM_COHORT <= PDC_ROWS,
               "Default PDC1 register and RAM visits fit the existing packet");

static bool pdc_ram_bus(unsigned port)
{
    return port == PDC_UNCACHED || port == PDC_COLD;
}

static unsigned pdc_ram_first_pending(unsigned port, unsigned opening)
{
    /* The dense Cause sweep resolves this edge independently of the
       enclosing software completion poll. Both RAM requests have the
       same edge, and each group of three openings adds three clocks. */
    if (pdc_ram_bus(port) && opening >= PDC_RAM_DELAY_FIRST && opening < PDC_RAM_READ_STALL)
        return PDC_RAM_DRY_CUT + opening - PDC_RAM_DELAY_FIRST + 1 + (opening % 3 == 0);
    return PDC_RAM_DRY_CUT;
}

static unsigned pdc_ram_parked(unsigned port, unsigned opening)
{
    switch (port) {
        case PDC_UNCACHED: return 36 - (opening % 3 == 1);
        case PDC_COLD: return 37 + (opening % 3 == 0);
        case PDC_HOT: return 4;
        default: return 3;
    }
}

static unsigned pdc_ram_response(unsigned port, unsigned opening)
{
    if (pdc_ram_bus(port) && opening >= PDC_RAM_READ_STALL)
        return 63 + (port == PDC_COLD) - (opening - PDC_RAM_READ_STALL);
    return pdc_ram_parked(port, opening);
}

static void pdc_seed_ram(void)
{
    data_cache_hit_writeback_invalidate((void *)PDC_RAM_CACHED, 16);
    volatile uint32_t *const ram = (void *)PDC_RAM_UNCACHED;
    ram[0] = PDC_RAM_WORD;
    for (unsigned i = 1; i < 4; ++i)
        ram[i] = SENTINEL_WORD;
    __asm__ volatile("sync" ::: "memory");
}

static bool pdc_ram_unchanged(void)
{
    volatile const uint32_t *const ram = (void *)PDC_RAM_UNCACHED;
    return ram[0] == PDC_RAM_WORD && ram[1] == SENTINEL_WORD &&
           ram[2] == SENTINEL_WORD && ram[3] == SENTINEL_WORD;
}

static bool pdc_ram_sample(struct accu_result *result, struct pdc_packet *p, unsigned opening,
                           unsigned port, unsigned cut, bool reverse)
{
    struct pdc_row *const r = &p->rows[p->header.complete++];
    *r = (struct pdc_row){.base = {.base = {.visit = reverse, .bytes = PDS_BYTES,
                                           .age = pbp_ages[0], .observer = port},
                                 .pad = opening - 13, .active = cut != 0},
                         .cut = cut};
    r->base.base.flags = pdc_visit(result, p, r, false, true);
    p->header.flags |= r->base.base.flags;
    return !(r->base.base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK));
}

static void pdc_ram_grade(struct pdc_packet *p, unsigned start)
{
    for (unsigned base = start; base < p->header.complete; base += PDC_RAM_COHORT) {
        const uint32_t ri = p->rows[base].base.base.clock.base.base.ri_before;
        unsigned parked[LEN(pds_ports)] = {0};
        int32_t lo = 0, hi = INT32_MAX;
        for (unsigned i = base; i < base + PDC_RAM_COHORT; ++i) {
            const struct pdc_row *const r = &p->rows[i];
            if (!r->base.active)
                parked[r->base.base.observer] = pds_read_response(&r->base);
            const struct band age = pbp_opening(&r->base.base);
            if (age.lo > lo)
                lo = age.lo;
            if (age.hi < hi)
                hi = age.hi;
            if (r->base.base.clock.base.base.ri_before != ri)
                p->header.flags |= BAD_PHASE;
        }
        if (lo > hi)
            p->header.flags |= BAD_PHASE;
        if (p->header.flags & BAD_PHASE)
            return;

        for (unsigned i = base; i < base + PDC_RAM_COHORT; ++i) {
            struct pdc_row *const r = &p->rows[i];
            const unsigned port = r->base.base.observer;
            const unsigned opening = pds2_opening(&r->base);
            const int32_t read = pds_read_response(&r->base);
            const int32_t idle = pdc_ram_parked(port, opening);
            bool ok;
            if (!r->base.active) {
                ok = accu_timing_in_range(read, idle, idle);
            } else {
                const int32_t extra = (int32_t)pdc_ram_response(port, opening) - idle;
                ok = accu_timing_in_range(read - (int32_t)parked[port], extra, extra);
                const bool pending = r->cause & IP2;
                const bool expected = r->cut >= pdc_ram_first_pending(port, opening);
                ok = accu_timing_in_range(pending, expected, expected) && ok;
            }
            if (!ok) {
                r->base.base.flags |= PDC_BAD_TIMING;
                p->header.flags |= PDC_BAD_TIMING;
            }
        }
    }
}

static void pdc_ram_run(struct accu_result *result, struct pdc_packet *p, bool compact, bool reverse)
{
    const unsigned start = p->header.complete;
    const unsigned count = (compact ? LEN(pdc_ram_compact_opens) : PDC_RAM_OPENS) * PDC_RAM_COHORT;
    p->header.version = PDC_RAM_VERSION;
    p->header.expected = start + count;
    p->cuts = PDC_RAM_LAST_CUT - PDC_CUT + 1;
    pdc_seed_ram();
    for (unsigned i = 0; i < count; ++i) {
        const unsigned cell = reverse ? count - 1 - i : i;
        const unsigned pos = cell / PDC_RAM_COHORT;
        const unsigned opening = compact ? pdc_ram_compact_opens[pos] : PDC_RAM_FIRST + pos;
        const unsigned port = pdc_ram_ports[cell / PDC_RAM_SLOTS % LEN(pdc_ram_ports)];
        const unsigned slot = cell % PDC_RAM_SLOTS;
        const unsigned cut = slot ? pdc_ram_first_pending(port, opening) + slot - 2 : 0;
        if (!pdc_ram_sample(result, p, opening, port, cut, reverse))
            break;
    }
    pbd_final_checks(&p->header);
    if (!pdc_ram_unchanged())
        p->header.flags |= BAD_DATA;
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;
    if (!p->header.flags)
        pdc_ram_grade(p, start);
}

static void pdc_ram_test(struct accu_result *result, unsigned profile)
{
    struct pdc_packet *const p = pdc_prepare_scope(result, profile, PDC_RAM_OPENS * PDC_RAM_COHORT);
    p->header.version = PDC_RAM_VERSION;
    if (!p->header.flags)
        pdc_ram_run(result, p, false, profile == PDC_RAM_REVERSE);
    accu_exact_scored(result, p->header.flags, PDC_BAD_TIMING);
}

static unsigned pdc_ram_append_compact(struct accu_result *result)
{
    struct pdc_packet *const p = &PDC_COMPACT_PACKET;
    if (!p->header.flags)
        pdc_ram_run(result, p, true, false);
    p->header.elapsed = TICKS_READ() - p->started;
    return p->header.flags & ~PDC_BAD_TIMING;
}
