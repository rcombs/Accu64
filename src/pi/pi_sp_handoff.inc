/* PSB1's handoff scope keeps the fixed PI and SP instruction slots.
   SP's terminal qword supplies the data witness. Only independent
   visits read CART_ADDR, PI_STATUS, or the local publication tag. */
enum {
    PSH_FORWARD = 4, PSH_REVERSE, PSH_MAGIC = 0x50534831, /* PSH1 */
    PSH_RELEASE = 128, PSH_EPOCH_ESTIMATE = 200, PSH_PEER = PSB_DEST + 0x200,
    PSH_OTHER = PSB_DEST ^ 0x800, PSH_CAPACITY = 768, PSH_VISITS = 518,
    PSH_FIRST = 0, PSH_SECOND, PSH_OVERLAP = 0, PSH_SAME, PSH_CROSSED,
};

static const uint16_t psh_ages[2][12] = {
    {1000, 1060, 1100, 1120, 1130, 1140, 1148, 1152, 1156, 1160, 1180, 1240},
    {2130, 2200, 2230, 2240, 2250, 2260, 2268, 2274, 2280, 2290, 2330, 2400},
};

struct psh_key {
    uint16_t bytes, age;
    uint8_t buffer, crossed, layout, role, probe, rsp_tap, phase, reserved;
};

struct psh_row {
    struct psh_key key;
    uint32_t address, cart, delay, stage[2], old[2], new[2];
    uint32_t flags, ri_before, ri_after;
    struct psb_state pi_before, pi_end, pi_ack;
    uint32_t sp_status, sp_pc, sp_mem, sp_dram, sp_word[2], local_word;
    uint32_t mi_at_return, mi_before_ack, cause_after_ack, mismatch;
    struct psb_trace trace;
};

struct psh_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, elapsed;
    uint32_t origin, asset, cart, dram, code, pi_offer, sp_release, cpu_tap, live;
    uint32_t rsp_entry, rsp_offer, rsp_break, beam, vi_control, v_start, ri, domain[4];
    struct psh_row rows[PSH_CAPACITY];
};

/* The parent header is setup scratch for the shared PI claim and
   asset lookup. Its timed row buffer is unused on these profiles. */
enum { PSH_OFFSET = (offsetof(struct psb_packet, rows) + 31) & ~31u };
#define PSH_REPORT (*(struct psh_packet *)(ACCU_SCRATCH(probe_packet) + PSH_OFFSET))
_Static_assert(sizeof(struct psh_key) == 12 && sizeof(struct psh_row) == 248 &&
               offsetof(struct psh_packet, rows) == 112 &&
               PSH_OFFSET + sizeof PSH_REPORT <= ACCU_probe_packet_BYTES, "PSH1 packet layout");
_Static_assert((PSH_PEER & ~0x7ffu) == (PSB_DEST & ~0x7ffu) &&
               PSH_PEER + 136 < PSB_PRIME_ADDRESS && (PSH_OTHER ^ PSB_DEST) == 0x800,
               "PSH1 matched PI and SP row geometries");

static uint32_t psh_old(unsigned word)
{
    return 0x6b580000u ^ (word * 0x01020408u);
}

static void psh_stage_rsp(const struct psh_row *r)
{
    const bool donor = r->key.role == PSB_DONOR;
    const struct psb_row arm = {.role = r->key.role, .rsp_tap = r->key.rsp_tap};
    psb_stage_rsp(&arm, r->address);
    volatile uint32_t *const slot = psb_imem + psb_rsp_pc(psb_rsp_offer) / 4;

    /* Burn the calibrated delay in the resident scalar runway. The
       loop accounts for a taken-branch bubble, and the 0–3 skipped
       NOPs hold RD_LEN at the original PC in every visit. The donor writes SET_INTR
       in the corresponding slot without starting a transfer. */
    const unsigned loops = (r->delay + 3) / 4;
    const unsigned skip = 4 * loops - r->delay;
    slot[-36] = 0x34040000 | loops;      /* ORI r4, r0, loops. */
    slot[-35] = 0x2484ffff;              /* ADDIU r4, r4, -1. */
    slot[-34] = 0x1480fffe;              /* BNE r4, r0, -2. */
    slot[-33] = 0;
    slot[-32] = 0x08000000 | (psb_rsp_pc(psb_rsp_offer) / 4 - 30 + skip);
    slot[-31] = 0;
    slot[-30] = 0;
    slot[-29] = 0;
    slot[-28] = 0;
    for (unsigned i = 1; i <= 6; ++i)
        slot[i] = 0;
    /* A local observation, when selected, completes before this
       deferred DMA_BUSY loop. The primary pair has no early RSP poll. */
    slot[64] = donor ? 0 : 0x40043000;   /* MFC0 r4, DMA_BUSY. */
    slot[65] = donor ? 0 : 0x1480fffe;   /* BNE r4, r0, -2. */
    slot[66] = 0;
}

static unsigned psh_phase(const struct psh_row *r)
{
    /* Reuse the parent phase contract without using its two CPU
       destination-word observers in the handoff scope. */
    const struct psb_row phase = {
        .role = r->key.role, .bytes = r->key.bytes, .phase = r->key.phase,
        .sp_age = PSH_RELEASE, .tap_age = r->key.age - 31, .rsp_tap = r->key.rsp_tap,
        .probe = r->key.probe, .ri_before = r->ri_before, .ri_after = r->ri_after, .trace = r->trace,
    };
    return psb_check_phase(&phase);
}

static unsigned psh_observer(const struct psh_row *r)
{
    if (r->key.probe == PSB_CART)
        return 0xa4600004;
    if (r->key.probe == PSB_STATUS)
        return 0xa4600010;
    return 1;
}

static void psh_check(struct psh_row *r, bool inbound, bool sp_active, bool dma)
{
    const unsigned count = inbound ? r->key.bytes : 0;
    const unsigned first = r->key.buffer * 128;
    const bool overlap = r->key.layout == PSH_OVERLAP;
    const bool can_change = dma && inbound && overlap && first < count;
    r->flags |= psh_phase(r);
    if (r->pi_end.dram != PSB_DEST + count || r->pi_end.cart != r->cart + count ||
        (r->pi_end.status & 15) != (inbound ? PI_IRQ : 0) || r->pi_ack.status & 15)
        r->flags |= PSB_BAD_PI;
    if ((r->mi_before_ack & (MI_PI | PSB_MI_SP)) != ((inbound ? MI_PI : 0) | (sp_active ? PSB_MI_SP : 0)) ||
        (r->pi_ack.mi & (MI_PI | PSB_MI_SP)) || r->cause_after_ack & IP2 || !(r->trace.cause & IP2))
        r->flags |= PSB_BAD_IRQ;
    if ((r->sp_status & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) !=
        (sp_active ? SP_STATUS_HALTED | SP_STATUS_BROKE : SP_STATUS_HALTED) ||
        r->sp_pc != (sp_active ? PSB_REPORT.rsp_break + 4 : PCR_RSP_START) ||
        (dma && (r->sp_mem != PCR_LOCAL + 8 || r->sp_dram != r->address + 8)))
        r->flags |= PSB_BAD_SP;
    if (r->key.probe == PSB_CART && ((r->trace.value & 1) || r->trace.value - r->cart > count))
        r->flags |= PSB_BAD_TAP;
    if (r->key.probe == PSB_STATUS && r->trace.value & (PI_ERROR | IO_BUSY))
        r->flags |= PSB_BAD_TAP;
    if (r->key.rsp_tap && r->local_word != PSB_SP_GUARD && r->local_word != r->old[0] &&
        (!can_change || r->local_word != r->new[0]))
        r->flags |= PSB_BAD_DATA;
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t got = r->sp_word[i];
        const uint32_t old = dma ? r->old[i] : PSB_SP_GUARD;
        if (got != old && (!can_change || got != r->new[i]))
            r->flags |= PSB_BAD_DATA;
        /* The separated early and late schedules leave a wide margin
           around the publication edge. Timing-cut values remain raw. */
        const unsigned last = LEN(psh_ages[0]) - 1;
        if (can_change &&
            ((r->key.age == psh_ages[r->key.buffer][0] && got != old) ||
             (r->key.age == psh_ages[r->key.buffer][last] && got != r->new[i]) ||
             (r->key.buffer == PSH_FIRST && r->key.age >= psh_ages[PSH_SECOND][0] && got != r->new[i]) ||
             (r->key.buffer == PSH_SECOND && r->key.age <= psh_ages[PSH_FIRST][last] && got != old)))
            r->flags |= PSB_BAD_ORDER;
    }
    if (r->mismatch || psb_dmem[PCR_LOCAL / 4 - 1] != PSB_SP_GUARD ||
        psb_dmem[PCR_LOCAL / 4 + 2] != PSB_SP_GUARD)
        r->flags |= PSB_BAD_DATA;
}

static void psh_visit(struct psh_row *r)
{
    const struct psh_key *const k = &r->key;
    /* The autonomous marker donor launches PI with the same settings
       as the pair. Only its RD_LEN instruction becomes SET_INTR. */
    const bool inbound = psb_pi_active(k->role) || k->role == PSB_DONOR;
    const bool sp_active = k->role != PSB_PI;
    const bool dma = k->role == PSB_SP || k->role == PSB_PAIR;
    const uint32_t offsets[] = {PSB_DEST, PSH_PEER, PSH_OTHER};
    const unsigned first = k->buffer * 128;
    r->address = offsets[k->layout] + first;
    r->cart = PSH_REPORT.cart + (k->crossed ? PAGE_BYTES - CROSS_AT : 0);
    r->delay = 4 * (k->age - PSH_EPOCH_ESTIMATE) / 3;
    if ((psb_sp[4] & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED ||
        !idle() || *mi & (MI_PI | PSB_MI_SP)) {
        r->flags = PSB_BAD_SETUP;
        return;
    }

    /* Seed both potential destination qwords even in the short arm.
       The disjoint sources use the same buffer-relative word indices. */
    volatile uint32_t *const dest = psb_ram(PSB_DEST);
    volatile uint32_t *const source = psb_ram(r->address);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (PSB_DEST - 16)), 288);
    for (unsigned i = 0; i < 64 + 8; ++i)
        (dest - 4)[i] = i < 4 || i >= 68 ? PSB_SP_GUARD : psh_old(i - 4);
    for (unsigned i = 0; i < 2; ++i) {
        r->old[i] = psh_old(first / 4 + i);
        r->new[i] = psb_word(r->cart, first + 4 * i);
        if (r->old[i] == r->new[i] || r->new[i] == PSB_SP_GUARD ||
            r->new[i] == psb_word(r->cart, (first ^ 128) + 4 * i)) {
            r->flags = PSB_BAD_SETUP;
            return;
        }
    }
    if (k->layout != PSH_OVERLAP) {
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | (r->address - 16)), 32);
        source[-1] = source[2] = PSB_SP_GUARD;
        source[0] = r->old[0];
        source[1] = r->old[1];
    }
    *psb_ram(PSB_PRIME_ADDRESS) = PSB_SP_GUARD;
    pi[REG_DRAM] = PSB_DEST;
    pi[REG_CART] = r->cart;
    *mi_mask = inbound && k->role != PSB_DONOR && !k->rsp_tap ? 0x655 : 0x556;
    psh_stage_rsp(r);
    dma_barrier();
    r->pi_before = psb_state();
    r->ri_before = *ri;
    if (r->pi_before.dram != PSB_DEST || r->pi_before.cart != r->cart || r->pi_before.status & 15 ||
        r->pi_before.mi & (MI_PI | PSB_MI_SP)) {
        r->flags = PSB_BAD_SETUP;
        return;
    }
    PSB_LIVE = (struct psb_live){.length = k->bytes - 1, .origin = PSH_REPORT.origin,
        .phase = (k->phase + 2) % 6, .prime = 0xa0000000u | PSB_PRIME_ADDRESS, .sp_age = PSH_RELEASE,
        .tap_age = k->probe == PSB_IRQ_ONLY ? 0 : k->age - 31, .address = psh_observer(r)};
    const uint32_t offer = inbound ? *psb_pi_offer : 0;
    const uint32_t release = sp_active ? *psb_sp_release : 0;
    const uint32_t tap = k->probe == PSB_IRQ_ONLY ? 0 : *psb_tap;
    accu_install_code((void *)(uintptr_t)PSH_REPORT.pi_offer, &offer, sizeof offer);
    accu_install_code((void *)(uintptr_t)PSH_REPORT.sp_release, &release, sizeof release);
    accu_install_code((void *)(uintptr_t)PSH_REPORT.cpu_tap, &tap, sizeof tap);
    typedef unsigned (*psh_worker)(struct psb_live *);
    const unsigned error = ((psh_worker)(uintptr_t)PSB_CODE)(&PSB_LIVE);
    r->trace = PSB_LIVE.trace;
    if (error) {
        r->flags = PSB_BAD_SETUP;
        return;
    }

    /* Raw MI and a separate endpoint bracket follow the selected
       Cause observation. No destination words are read until both
       processors have retired, and no RI reads run inside the polls. */
    r->mi_at_return = *mi;
    const uint32_t start = TICKS_READ();
    if (inbound) {
        uint32_t before;
        while ((before = TICKS_READ()) - start < 4000 && !(*mi & MI_PI))
            r->stage[0] = before;
    }
    r->stage[1] = TICKS_READ();
    r->pi_end = psb_state();
    while (!(psb_sp[4] & SP_STATUS_HALTED) && TICKS_READ() - start < 6000) {}
    r->sp_status = psb_sp[4];
    r->sp_pc = *psb_pc;
    r->sp_mem = psb_sp[0];
    r->sp_dram = psb_sp[1];
    r->sp_word[0] = psb_dmem[PCR_LOCAL / 4];
    r->sp_word[1] = psb_dmem[PCR_LOCAL / 4 + 1];
    r->local_word = psb_dmem[PCR_RSP_POLL_COUNT / 4];
    r->ri_after = *ri;
    r->mi_before_ack = *mi;
    pi[REG_STATUS] = 2;
    psb_sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->pi_ack = psb_state();
    r->cause_after_ack = cause_read();

    for (unsigned i = 0; i < 72; ++i) {
        uint32_t word = PSB_SP_GUARD;
        if (i >= 4 && i < 68)
            word = inbound && (i - 4) * 4 < k->bytes ? psb_word(r->cart, (i - 4) * 4) : psh_old(i - 4);
        r->mismatch += (dest - 4)[i] != word;
    }
    if (k->layout != PSH_OVERLAP)
        r->mismatch += source[-1] != PSB_SP_GUARD || source[2] != PSB_SP_GUARD ||
                       source[0] != r->old[0] || source[1] != r->old[1];
    psh_check(r, inbound, sp_active, dma);
}

static unsigned psh_index(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static void psh_take(struct psh_key key)
{
    ++PSH_REPORT.expected;
    if (PSH_REPORT.flags & PSB_BAD_SETUP)
        return;
    if (PSH_REPORT.count == PSH_CAPACITY) {
        PSH_REPORT.flags |= PSB_BAD_SETUP;
        return;
    }
    struct psh_row *const r = &PSH_REPORT.rows[PSH_REPORT.count++];
    *r = (struct psh_row){.key = key};
    psh_visit(r);
    PSH_REPORT.flags |= r->flags;
}

static void psh_plan(bool reverse)
{
    static const uint16_t lengths[] = {128, 256, 256, 128};
    static const uint8_t buffers[] = {0, 0, 1, 1};
    for (unsigned g = 0; g < LEN(lengths); ++g)
        for (unsigned x = 0; x < 2; ++x) {
            const unsigned shape = psh_index(g, LEN(lengths), reverse);
            struct psh_key k = {.bytes = lengths[shape], .buffer = buffers[shape],
                                .crossed = psh_index(x, 2, reverse), .probe = PSB_IRQ_ONLY};
            for (unsigned a = 0; a < LEN(psh_ages[0]); ++a) {
                const unsigned cut = psh_index(a, LEN(psh_ages[0]), reverse);
                const bool far = !cut || cut == LEN(psh_ages[0]) - 1;
                const bool sampled = cut == 4 || cut == 7 || cut == 9;
                if (shape == 3 && !far && cut != 7)
                    continue;
                k.age = psh_ages[k.buffer][cut];
                k.layout = PSH_OVERLAP;
                k.role = PSB_DONOR;
                psh_take(k);
                for (unsigned l = 0; l < 3; ++l) {
                    k.layout = psh_index(l, 3, reverse);
                    k.role = PSB_PAIR;
                    psh_take(k);
                    if (far) {
                        k.role = PSB_SP;
                        psh_take(k);
                    }
                    if (sampled && shape != 3 && k.layout != PSH_SAME) {
                        for (unsigned n = 0; n < 2; ++n) {
                            k.probe = n ? PSB_STATUS : PSB_CART;
                            k.role = PSB_PAIR;
                            psh_take(k);
                            if (k.layout == PSH_OVERLAP) {
                                k.role = PSB_PI;
                                psh_take(k);
                            }
                        }
                        k.probe = PSB_IRQ_ONLY;
                    }
                    if (sampled && shape != 3 && k.layout == PSH_OVERLAP) {
                        k.rsp_tap = 20;
                        k.role = PSB_PAIR;
                        psh_take(k);
                        k.rsp_tap = 0;
                    }
                }
            }
        }
    /* Sample the other buffer in a separate launch at the identical
       autonomous setting. The early short transfer also guards the
       second destination against an unintended extra PI write. */
    for (unsigned b = 0; b < 2; ++b)
        for (unsigned x = 0; x < 2; ++x)
            for (unsigned n = 0; n < 4; ++n) {
                static const uint8_t cuts[] = {0, 5, 8, 11};
                const unsigned buffer = psh_index(b, 2, reverse);
                const unsigned cut = cuts[psh_index(n, LEN(cuts), reverse)];
                struct psh_key k = {.bytes = 256, .buffer = buffer, .crossed = psh_index(x, 2, reverse),
                                    .age = psh_ages[buffer ^ 1][cut], .layout = PSH_OVERLAP,
                                    .role = PSB_DONOR, .probe = PSB_IRQ_ONLY};
                psh_take(k);
                k.role = PSB_PAIR;
                psh_take(k);
            }
}

static void psh_capture(struct accu_result *result)
{
    PSH_REPORT.elapsed = TICKS_READ() - PSH_REPORT.elapsed;
    accu_probe_capture(PSB_ID, &PSH_REPORT, offsetof(struct psh_packet, rows) +
                       PSH_REPORT.count * sizeof(struct psh_row));
}

static void psh_run(struct accu_result *result, unsigned profile)
{
    memset(&PSH_REPORT, 0, offsetof(struct psh_packet, rows));
    memset(&PSB_REPORT, 0, offsetof(struct psb_packet, rows));
    PSH_REPORT.magic = PSH_MAGIC;
    PSH_REPORT.version = 2;
    PSH_REPORT.stride = sizeof(struct psh_row);
    PSH_REPORT.profile = profile;
    PSH_REPORT.elapsed = TICKS_READ();
    PSH_REPORT.dram = PSB_DEST;
    PSH_REPORT.code = PSB_CODE;
    PSH_REPORT.pi_offer = psb_cpu_pc(psb_pi_offer);
    PSH_REPORT.sp_release = psb_cpu_pc(psb_sp_release);
    PSH_REPORT.cpu_tap = psb_cpu_pc(psb_tap);
    PSH_REPORT.live = (uintptr_t)&PSB_LIVE;
    PSH_REPORT.rsp_entry = PCR_RSP_START;
    PSH_REPORT.rsp_offer = psb_rsp_pc(psb_rsp_offer);
    PSH_REPORT.rsp_break = PSB_REPORT.rsp_break = psb_rsp_pc(psb_rsp_break);
    accu_after_cleanup(psh_capture);
    const unsigned bytes = 4 * (psb_end - psb_image);
    if (bytes > ACCU_cache_pressure_code_BYTES || psb_rsp_pc(psb_rsp_end) > 4096 ||
        !accu_guard_rcp_origin(&PSB_REPORT.origin) || !psb_prepare(result)) {
        PSH_REPORT.flags = PSB_BAD_SETUP;
    } else {
        PSH_REPORT.origin = PSB_REPORT.origin;
        PSH_REPORT.asset = PSB_REPORT.asset;
        PSH_REPORT.cart = PSB_REPORT.cart;
        PSH_REPORT.beam = PSB_REPORT.beam;
        PSH_REPORT.vi_control = PSB_REPORT.vi_control;
        PSH_REPORT.v_start = PSB_REPORT.v_start;
        PSH_REPORT.ri = PSB_REPORT.ri;
        memcpy(PSH_REPORT.domain, PSB_REPORT.domain, sizeof PSH_REPORT.domain);
        accu_install_code((void *)(uintptr_t)PSB_CODE, psb_image, bytes);
        for (unsigned i = 0; i < (unsigned)(psb_rsp_end - psb_rsp); ++i)
            psb_imem[PCR_RSP_START / 4 + i] = psb_rsp[i];
        dma_barrier();
        psh_plan(profile == PSH_REVERSE);
        if (!PSH_REPORT.flags && (PSH_REPORT.count != PSH_VISITS || PSH_REPORT.expected != PSH_VISITS))
            PSH_REPORT.flags = PSB_BAD_SETUP;
    }
    accu_exact(result, PSH_REPORT.flags, 0);
}
