/* #4022 /3 and /4 reuse the CBA1 instruction slots. Each SP_STATUS
   command tags its own issuer in the same word as the conflicting bit.
   Read the winner only after both agents have reached their terminals. */
enum {
    ORDER_FORWARD = 3, ORDER_REVERSE, ORDER_MAGIC = 0x43424f31, /* CBO1 */
    SAME_FIRST = 0, CPU_MEM = 4, CPU_DRAM, CPU_SP, CPU_DP, ORDER_SHAPES,
    ORDER_NONE = 0, ORDER_MI, ORDER_MEM, ORDER_DRAM, ORDER_DONOR,
    ORDER_EARLY = 60, ORDER_LATE = 126, ORDER_ROWS = 1410,
    ORDER_CPU = 1, ORDER_RSP, CPU_TAG_ONLY, RSP_TAG_ONLY, NO_TAGS,
    ORDER_PRIME_MEM = 0xb50, ORDER_BASE_MEM = 0xb60, ORDER_NEW_MEM = 0xb70,
    ORDER_BASE_DRAM = OLD + 0x40, ORDER_NEW_DRAM = OLD + 0x50,
    BAD_ORDER = 256, BAD_LATCH = 512,
};

struct order_visit {
    uint8_t shape, phase, delay, clients, tap, slot, probe, lag;
};

struct order_row {
    struct order_visit visit;
    uint32_t flags, outcome;
    struct clock clock;
    uint32_t cpu_done[2];
    uint32_t sp, dp, start, end, current, mi, sp_pc, dma;
    union {
        uint32_t observed;
        uint32_t verify_drained;
    };
    uint32_t rsp_done, final_ri;
    uint32_t before[2], cursor[2], verified[2], payload[2][2];
};

struct order_packet {
    uint32_t magic, version, profile, complete, expected, flags, stride, origin;
    uint32_t code, release, offer, reply, rsp_entry, rsp_offer, old, next, elapsed, vi;
    struct order_row rows[ORDER_ROWS];
};

_Static_assert(sizeof(struct order_visit) == 8 && sizeof(struct order_row) == 184 &&
               offsetof(struct order_packet, rows) == 72 &&
               sizeof(struct order_packet) <= ACCU_probe_packet_BYTES, "CBO1 packet layout");

extern const uint32_t cba_address_commands[];
static const uintptr_t order_sources[] = {0, 0xa4300004u, 0xa4040000u, 0xa4040004u,
                                         0xa4000000u + CBA_DONOR};
static const uint32_t address_tags[2][2] = {{0x502f9e14, 0x126b76ac}, {0xc411247e, 0x693408df}};
static const unsigned mem_slots[] = {ORDER_BASE_MEM / 4, ORDER_NEW_MEM / 4};

static bool address_pair(unsigned shape) { return shape == CPU_MEM || shape == CPU_DRAM; }
static bool cpu_sets(unsigned shape) { return (shape & 2) != 0; }

static int offer_age(const struct clock *s)
{
    return 2 * (int)(s->offer[2] - s->release[2]) + (int)half(s->offer) - (int)half(s->release) + 3;
}

/* Matched reciprocal boots selected these cuts at the two release
   halves for each DPC-relative phase. The inclusive interval leaves
   SIG2 unchanged and retains only the CPU's disjoint address write. */
static unsigned first_command(const struct order_row *r)
{
    static const int first[] = {103, 102, 102}, last[] = {103, 102, 103};
    const unsigned phase = r->visit.phase % 3;
    const int age = offer_age(&r->clock);
    if (age < first[phase])
        return CPU;
    if (age > last[phase])
        return RSP;
    return BOTH;
}

static unsigned signal_order(const struct order_row *r)
{
    const unsigned signals = r->sp & (SP_STATUS_SIG0 | SP_STATUS_SIG1);
    if (signals == SP_STATUS_SIG0)
        return CPU_TAG_ONLY;
    if (signals == SP_STATUS_SIG1)
        return RSP_TAG_ONLY;
    if (!signals)
        return NO_TAGS;
    const bool set = (r->sp & SP_STATUS_SIG2) != 0;
    return set == cpu_sets(r->visit.shape) ? ORDER_CPU : ORDER_RSP;
}

static unsigned check_signal_order(struct order_row *r)
{
    const struct order_visit *v = &r->visit;
    const bool set = (r->sp & SP_STATUS_SIG2) != 0;
    r->outcome = signal_order(r);
    switch (v->clients) {
    case CPU:
        return r->outcome == CPU_TAG_ONLY && set == cpu_sets(v->shape) ? 0 : BAD_ORDER;
    case RSP:
        return r->outcome == RSP_TAG_ONLY && set != cpu_sets(v->shape) ? 0 : BAD_ORDER;
    case BOTH: {
        if (v->tap || v->probe)
            return 0;
        const unsigned first = first_command(r);
        const bool expected = first == BOTH ? (v->shape & 1) != 0 : cpu_sets(v->shape) == (first == RSP);
        return r->outcome <= ORDER_RSP && set == expected ? 0 : BAD_ORDER;
    }
    default:
        return r->outcome == NO_TAGS && set == ((v->shape & 1) != 0) ? 0 : BAD_ORDER;
    }
}

static bool read_order_qword(uint32_t *drained)
{
    *SP_DMA_RDLEN = 7;
    dma_barrier();
    const uint32_t start = C0_COUNT();
    if (drained)
        *drained = start;
    while (*SP_DMA_BUSY || *SP_DMA_FULL) {
        if (C0_COUNT() - start > 4096)
            return false;
    }
    return true;
}

/* SP address writes stage operands without advancing the readable DMA
   cursors. Once both issuers have finished, an 8-byte read consumes
   those latches and discloses each selected operand independently. */
static unsigned verify_addresses(struct order_row *r)
{
    const unsigned unchanged = r->before[0] == r->cursor[0] && r->before[1] == r->cursor[1] ? 0 : BAD_LATCH;
    if (!read_order_qword(&r->verify_drained))
        return BAD_LATCH | BAD_STATE;
    r->verified[0] = *SP_DMA_SPADDR;
    r->verified[1] = *SP_DMA_RAMADDR;
    for (unsigned m = 0; m < 2; ++m)
        for (unsigned w = 0; w < 2; ++w)
            r->payload[m][w] = dmem[mem_slots[m] + w];
    const unsigned local = r->verified[0] == ORDER_NEW_MEM + 8;
    const unsigned dram = r->verified[1] == ORDER_NEW_DRAM + 8;
    if (r->verified[0] != (local ? ORDER_NEW_MEM : ORDER_BASE_MEM) + 8 ||
        r->verified[1] != (dram ? ORDER_NEW_DRAM : ORDER_BASE_DRAM) + 8 ||
        r->payload[local][0] != address_tags[dram][0] || r->payload[local][1] != address_tags[dram][1] ||
        r->payload[local ^ 1][0] != GUARD || r->payload[local ^ 1][1] != ~GUARD ||
        dmem[mem_slots[0] + 2] != GUARD || dmem[mem_slots[0] + 3] != ~GUARD ||
        dmem[mem_slots[0] - 1] != GUARD || dmem[mem_slots[1] + 2] != ~GUARD)
        return BAD_LATCH;
    const unsigned accepted = r->visit.shape == CPU_MEM ? local * CPU + dram * RSP : dram * CPU + local * RSP;
    r->outcome = accepted;
    const unsigned expected = r->visit.clients == BOTH && first_command(r) == BOTH ? CPU : r->visit.clients;
    if (accepted != expected)
        return BAD_LATCH;
    return unchanged;
}

static unsigned inspect_order(struct order_row *r, uint32_t origin)
{
    const struct order_visit *v = &r->visit;
    if (!valid_clock(&r->clock, v->phase, r->final_ri, origin))
        return BAD_CLOCK;
    const struct clock *s = &r->clock;
    const int age = offer_age(s);
    unsigned flags = accu_timing_in_range(2 * age, 2 * (18 + v->delay), 2 * (18 + v->delay)) ? 0 : BAD_TIMING;
    const bool end = (v->shape == CPU_SP && (v->clients & RSP)) || (v->shape == CPU_DP && (v->clients & CPU));
    const unsigned tail = end ? NEXT : OLD;
    if ((r->sp & 0x7f) != 0x43 || (r->mi & (1 | MI_DP)) != 1 || r->dma ||
        r->sp_pc != CBA_IMEM + 4 * (cba_break - cba_rsp + 1) ||
        r->start != NEXT || r->end != tail || r->current != tail ||
        (r->dp & (1 | FREEZE | START_VALID | DMA_BUSY)) != (FREEZE | (end ? 0 : START_VALID)))
        flags |= BAD_STATE;
    if (r->rsp_done != CBA_TAG || dmem[CBA_INPUT / 4 - 1] != GUARD ||
        dmem[CBA_MARKER / 4 + 1] != ~GUARD || empty[-1] != GUARD ||
        empty[0] || empty[1] || empty[2] || empty[3] || empty[4] != ~GUARD ||
        s->irq[1] - s->release[2] > r->cpu_done[0] - s->release[2])
        flags |= BAD_DATA;
    if ((v->probe == ORDER_NONE && s->value) ||
        (v->probe == ORDER_MI && s->value != 0x02020102u) ||
        (v->probe == ORDER_MEM && s->value != r->before[0]) ||
        (v->probe == ORDER_DRAM && s->value != r->before[1]) ||
        (v->probe == ORDER_DONOR && s->value != CBA_EMPTY && s->value != CBA_TAG) ||
        (v->tap == TAP_NONE && r->observed != CBA_EMPTY) ||
        (v->tap == TAP_DP && r->observed != OLD && (!end || r->observed != NEXT)))
        flags |= BAD_DATA;
    if (v->clients == DONOR) {
        if (dmem[CBA_DONOR / 4] != CBA_TAG)
            flags |= BAD_DATA;
    } else if (v->shape < CPU_MEM) {
        flags |= check_signal_order(r);
    } else if (v->shape >= CPU_SP) {
        const unsigned tag = v->shape == CPU_SP ? SP_STATUS_SIG0 : SP_STATUS_SIG1;
        const unsigned issuer = v->shape == CPU_SP ? CPU : RSP;
        if ((r->sp & (SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2)) !=
            (v->clients & issuer ? tag : 0))
            flags |= BAD_DATA;
    }
    return flags;
}

static bool take_order(struct order_packet *p, struct order_visit v, unsigned *previous_tap)
{
    if (p->complete == ORDER_ROWS) {
        p->flags |= BAD_SPACE;
        return false;
    }
    struct order_row *const r = &p->rows[p->complete++];
    *r = (struct order_row){.visit = v};
    const unsigned route = v.shape == CPU_SP ? SP_DP : v.shape == CPU_DP ? DP_SP : SP_SP;
    const unsigned setup = stage(&(struct visit){.route = route, .clients = v.clients, .tap = v.tap, .slot = v.slot},
                                 previous_tap);
    if (setup) {
        r->outcome = setup;
        if (setup != 1)
            park();
        p->flags |= r->flags = BAD_SETUP;
        return false;
    }
    *sp_status = STAGE_SP | (v.shape < CPU_MEM && (v.shape & 1) ? SP_WSTATUS_SET_SIG2 : SP_WSTATUS_CLEAR_SIG2);
    uintptr_t dest = (uintptr_t)sp_status;
    uint32_t word = SP_WSTATUS_SET_SIG0;
    if (v.shape < CPU_MEM) {
        const unsigned set = SP_WSTATUS_SET_SIG2, clear = SP_WSTATUS_CLEAR_SIG2;
        word |= cpu_sets(v.shape) ? set : clear;
        dmem[CBA_INPUT / 4] = SP_WSTATUS_SET_SIG1 | (cpu_sets(v.shape) ? clear : set);
    } else if (address_pair(v.shape)) {
        const bool cpu_mem = v.shape == CPU_MEM;
        dest = cpu_mem ? (uintptr_t)SP_DMA_SPADDR : (uintptr_t)SP_DMA_RAMADDR;
        word = cpu_mem ? ORDER_NEW_MEM : ORDER_NEW_DRAM;
        /* Park the readable cursors at identical endpoints before both
           paired and solo commands. Reports can compare MMIO probes
           against the same visible state even as the staged words differ. */
        *SP_DMA_SPADDR = ORDER_PRIME_MEM;
        *SP_DMA_RAMADDR = ORDER_BASE_DRAM;
        if (!read_order_qword(NULL) || dmem[ORDER_PRIME_MEM / 4] != address_tags[0][0] ||
            dmem[ORDER_PRIME_MEM / 4 + 1] != address_tags[0][1]) {
            p->flags |= r->flags = BAD_SETUP;
            park();
            return false;
        }
        if (v.clients & RSP)
            imem[CBA_RSP_OFFER] = cba_address_commands[cpu_mem];
        dmem[CBA_INPUT / 4] = cpu_mem ? ORDER_NEW_DRAM : ORDER_NEW_MEM;
        *SP_DMA_SPADDR = ORDER_BASE_MEM;
        *SP_DMA_RAMADDR = ORDER_BASE_DRAM;
        for (unsigned m = 0; m < 2; ++m) {
            dmem[mem_slots[m]] = GUARD;
            dmem[mem_slots[m] + 1] = ~GUARD;
        }
        dmem[mem_slots[0] - 1] = GUARD;
        dmem[mem_slots[0] + 2] = GUARD;
        dmem[mem_slots[0] + 3] = ~GUARD;
        dmem[mem_slots[1] + 2] = ~GUARD;
        r->before[0] = *SP_DMA_SPADDR;
        r->before[1] = *SP_DMA_RAMADDR;
    } else if (v.shape == CPU_DP) {
        dest = (uintptr_t)&dpc[DPC_END];
        word = NEXT;
    }

    /* All setup and live loads precede the existing warmed CPU worker's
       BANK and DPC-relative Count gate. The no-observer arm contains
       only the two commands, CPU Count taps and the internal Cause poll. */
    LIVE.origin = p->origin;
    LIVE.phase = v.phase;
    LIVE.delay = v.delay;
    LIVE.lag = v.lag;
    LIVE.dest = v.clients & CPU ? dest : 0;
    LIVE.word = word;
    LIVE.source = order_sources[v.probe];
    const unsigned timeout = ((sampler *)CBA_CODE)(&LIVE);
    const uint32_t retired_before = C0_COUNT();
    dma_barrier();
    const uint32_t retired_after = C0_COUNT();
    r->cpu_done[0] = retired_before;
    r->cpu_done[1] = retired_after;
    r->clock = LIVE.clock;
    r->sp = *sp_status;
    r->dp = dpc[DPC_STATUS];
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->mi = *mi_interrupt;
    r->sp_pc = *pc;
    r->dma = *SP_DMA_BUSY | *SP_DMA_FULL;
    r->observed = dmem[CBA_OBSERVED / 4];
    r->rsp_done = dmem[CBA_MARKER / 4];
    r->final_ri = *ri;
    r->flags = timeout ? BAD_CLOCK : inspect_order(r, p->origin);
    if (address_pair(v.shape) && !(r->flags & (BAD_STATE | BAD_CLOCK))) {
        r->cursor[0] = *SP_DMA_SPADDR;
        r->cursor[1] = *SP_DMA_RAMADDR;
        r->flags |= verify_addresses(r);
    } else if (address_pair(v.shape)) {
        r->verify_drained = 0;
    }
    park();
    p->flags |= r->flags;
    return !(r->flags & (BAD_STATE | BAD_CLOCK));
}

static void sweep_order(struct order_packet *p)
{
    static const uint8_t delays[] = {ORDER_EARLY, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 90, ORDER_LATE};
    static const uint8_t local[] = {ORDER_EARLY, 82, 83, 85, 86, ORDER_LATE};
    static const uint8_t donors[] = {60, 71, 72, 73, 74, 75, 76, 77, 80, 126};
    static const uint8_t observers[] = {SAME_FIRST, CPU_SP, CPU_DP};
    const bool reverse = p->profile == ORDER_REVERSE;
    unsigned previous_tap = 0;

    for (unsigned pstep = 0; pstep < PHASES; ++pstep) {
        const unsigned phase = reverse ? PHASES - 1 - pstep : pstep;
        for (unsigned dstep = 0; dstep < sizeof delays; ++dstep) {
            const unsigned delay = delays[reverse ? sizeof delays - 1 - dstep : dstep];
            for (unsigned k = 0; k < ORDER_SHAPES; ++k) {
                const unsigned shape = reverse ? ORDER_SHAPES - 1 - k : k;
                if (!take_order(p, (struct order_visit){shape, phase, delay, BOTH}, &previous_tap))
                    return;
                if (delay == ORDER_EARLY || delay == ORDER_LATE)
                    for (unsigned client = delay == ORDER_EARLY && shape < CPU_MEM ? 0 : CPU;
                         client < BOTH; ++client)
                        if (!take_order(p, (struct order_visit){shape, phase, delay, client}, &previous_tap))
                            return;
            }
        }
        for (unsigned k = 0; k < sizeof local; ++k) {
            const unsigned delay = local[reverse ? sizeof local - 1 - k : k];
            for (unsigned i = 0; i < sizeof observers; ++i) {
                const unsigned shape = observers[i];
                for (unsigned slot = CBA_RSP_OFFER - 1; slot <= CBA_RSP_OFFER + 2; ++slot) {
                    if (slot == CBA_RSP_OFFER || (slot == CBA_RSP_OFFER + 2 && delay != 86))
                        continue;
                    for (unsigned tap = TAP_SP; tap <= TAP_DP; ++tap) {
                        if (shape == SAME_FIRST && tap == TAP_DP)
                            continue;
                        if (!take_order(p, (struct order_visit){shape, phase, delay, BOTH, tap, slot}, &previous_tap))
                            return;
                    }
                }
            }
        }
        /* Put the independent CPU reads on either side of the parent
           fixture's two visibility cuts, with or without an RSP offer. */
        for (unsigned delay = 66; delay <= 73; delay += 7) {
            for (unsigned clients = 0; clients <= RSP; clients += RSP) {
                if (!take_order(p, (struct order_visit){SAME_FIRST, phase, delay, clients, 0, 0, ORDER_MI},
                                &previous_tap) ||
                    !take_order(p, (struct order_visit){CPU_MEM, phase, delay, clients, 0, 0, ORDER_DRAM},
                                &previous_tap) ||
                    !take_order(p, (struct order_visit){CPU_DRAM, phase, delay, clients, 0, 0, ORDER_MEM},
                                &previous_tap))
                    return;
            }
        }
        for (unsigned k = 0; k < sizeof donors; ++k) {
            const unsigned delay = donors[reverse ? sizeof donors - 1 - k : k];
            if (!take_order(p, (struct order_visit){SAME_FIRST, phase, delay, DONOR, 0, 0, ORDER_DONOR},
                            &previous_tap))
                return;
        }
    }
}

static void run_command_order(struct accu_result *result, uint32_t start)
{
    struct order_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const unsigned signal2 = *sp_status & SP_STATUS_SIG2 ? SP_WSTATUS_SET_SIG2 : SP_WSTATUS_CLEAR_SIG2;
    memset(p, 0, offsetof(struct order_packet, rows));
    p->magic = ORDER_MAGIC;
    p->version = 2;
    p->profile = accu_test_argument();
    p->expected = ORDER_ROWS;
    p->stride = sizeof *p->rows;
    p->code = CBA_CODE;
    p->release = CBA_CODE + 4 * (cba_release - cba_cpu);
    p->offer = CBA_CODE + 4 * (cba_offer - cba_cpu);
    p->reply = CBA_CODE + 4 * (cba_reply - cba_cpu);
    p->rsp_entry = CBA_IMEM;
    p->rsp_offer = CBA_IMEM + 4 * CBA_RSP_OFFER;
    p->old = OLD;
    p->next = NEXT;
    p->flags = install_fixture(&p->origin, &p->vi);
    if (!p->flags) {
        volatile uint32_t *const src = empty + (ORDER_BASE_DRAM - OLD) / 4;
        data_cache_hit_writeback_invalidate((void *)(0x80000000u + ORDER_BASE_DRAM), 32);
        for (unsigned d = 0; d < 2; ++d)
            for (unsigned w = 0; w < 2; ++w)
                src[d * 4 + w] = address_tags[d][w];
        sweep_order(p);
        if (!p->flags && p->complete != p->expected)
            p->flags = BAD_SPACE;
    }
    *sp_status = signal2;
    p->elapsed = TICKS_READ() - start;
    accu_exact_scored(result, p->flags, BAD_TIMING);
    accu_probe_capture(ID, p, offsetof(struct order_packet, rows) + p->complete * sizeof *p->rows);
}
