/* RTC1's idle three-way extension keeps the RTC1 RSP offer and tap PCs.
   PI's one read buffer uses the page-aligned PSB1 cartridge payload. */
#include "rdram_three_crossover_layout.h"

enum {
    TC_FORWARD = 6, TC_REVERSE = 7, TC_SCOUT = 8, TC_INSERT_FORWARD = 9, TC_INSERT_REVERSE = 10,
    TC_MAGIC = 0x52545831, /* RTX1 */
    TC_PI_CLIENT = 1, TC_PI_DEST = OWNER_PAGE + 0x500, TC_OCCUPIED = THIRD_PAGE + 0x80,
    TC_LENGTH = 128, TC_OWNER_BYTES = 1792, TC_GUARD = 0x6a3db493, TC_SP_RELEASE = 1160,
    TC_DP_CENTER = 1358, TC_PI_CENTER = 178, TC_ROM_BYTES = 16384, TC_PI_IRQ = 0x10,
    TC_CAPACITY = 1470,
};
enum { TC_PI_ONLY, TC_SOLO, TC_CAL, TC_PAIR, TC_TRIAD, TC_OWNER, TC_INSERT };
enum { TC_DRY, TC_SP_WORD, TC_DP_CURSOR, TC_PI_WORD, TC_OWNER_CURSOR, TC_PI_TAIL, TC_SP_STATUS, TC_DP_STATUS };

struct tc_plan {
    uint32_t origin, prime, probe, observe, pi_age, sp_age, dp_age, tap_age, start, end, owner_end;
    int32_t dp_half;
};
struct tc_trace {
    uint32_t bank[3], open[3];
    struct span pi, sp, dp, cpu;
    uint32_t cpu_word;
    struct span marker, retire;
    uint32_t state[4];
    struct span row;
    uint32_t row_word, ri_end, prime_word, half_tap[4];
};
struct tc_live {
    struct tc_plan plan;
    struct tc_trace trace;
    uint32_t shift, bank_delay, reserved[2];
};
struct tc_cell {
    uint16_t pi_age, dp_age, tap_age, slots;
    uint8_t mask, observer, target, swap, cohort;
    int8_t dp_half;
    uint8_t shift, anchor;
};
struct tc_row {
    struct tc_cell key;
    struct tc_trace time;
    uint32_t local, sp_cursor, pi_dram, pi_cart, pi_status, pending, ack, flags;
};
struct tc_header {
    uint32_t magic, version, stride, profile, planned, count, flags, origin;
    uint32_t cart, asset, code, launch[3], rsp_offer, rsp_tap;
    uint32_t vi[3], ri, domain[4], elapsed;
};
struct tc_packet {
    struct tc_header head;
    struct tc_row rows[TC_CAPACITY];
};

#define TC_PACKET (*(struct tc_packet *)ACCU_SCRATCH(probe_packet))
#define TC_LIVE (*(struct tc_live *)ACCU_SCRATCH(cache_pressure_live))
_Static_assert(sizeof TC_PACKET <= ACCU_probe_packet_BYTES && sizeof TC_LIVE <= ACCU_cache_pressure_live_BYTES &&
               sizeof(struct tc_cell) == 16 && sizeof(struct tc_row) == 176 &&
               sizeof(struct tc_trace) == TC_TRACE_BYTES && offsetof(struct tc_plan, owner_end) == TC_OWNER_END &&
               offsetof(struct tc_trace, cpu_word) == TC_CPU_WORD && offsetof(struct tc_trace, retire) == TC_RETIRE &&
               offsetof(struct tc_trace, row_word) == TC_ROW_WORD, "RTX1 live storage and packet layout");
_Static_assert(TC_PI_DEST % 128 == 0 && TC_PI_DEST + TC_LENGTH + 4 < OWNER_PAGE + 0x800 &&
               sizeof(struct tc_live) % 16 == 0 && offsetof(struct tc_live, shift) == JT_SHIFT &&
               offsetof(struct tc_live, bank_delay) == JT_BANK_DELAY, "RTX1 and RTJ1 live alignment");

extern const uint32_t accu_tc_cpu[], accu_tc_cpu_end[];
extern const uint32_t accu_tc_pi[], accu_tc_owner[], accu_tc_sp[], accu_tc_dp[], accu_tc_read[];
extern const uint32_t accu_jt_cpu[], accu_jt_cpu_end[], accu_jt_sp[], accu_jt_dp[];
static volatile uint32_t *const tc_pi = (void *)0xa4600000u;
static const uint32_t tc_domain[] = {0x40, 0x12, 7, 3};
static uint32_t tc_pi_saved[6];

static void tc_restore(void)
{
    if (tc_pi[4] & 3)
        tc_pi[4] = 1;
    tc_pi[4] = 2;
    tc_pi[0] = tc_pi_saved[0];
    tc_pi[1] = tc_pi_saved[1];
    for (unsigned i = 0; i < COUNT(tc_domain); ++i)
        tc_pi[5 + i] = tc_pi_saved[2 + i];
    dma_barrier();
    accu_probe_restore_rdp_sp_video();
}

static void tc_add(struct tc_packet *p, unsigned cohort, unsigned swap, unsigned clients,
                   unsigned pi_age, unsigned dp_age, unsigned tap_age, unsigned slot,
                   unsigned observer, unsigned target)
{
    if (p->head.planned >= TC_CAPACITY) {
        p->head.flags |= BAD_SETUP;
        return;
    }
    /* The scratch packet may retain flags from an earlier test. */
    p->rows[p->head.planned++] = (struct tc_row){
        .key = {
            .pi_age = pi_age, .dp_age = dp_age, .tap_age = tap_age, .slots = slot, .mask = clients,
            .observer = observer, .target = target, .swap = swap, .cohort = cohort,
        },
    };
}

#include "rdram_joint_translation.inc"

static void tc_probe_pages(struct tc_packet *p, unsigned cohort, unsigned swap, unsigned clients,
                           unsigned pi_age, unsigned dp_age)
{
    for (unsigned target = 0; target < 3; ++target)
        tc_add(p, cohort, swap, clients, pi_age, dp_age, dp_age + 30, 4, TC_DRY, target);
}

static void tc_observers(struct tc_packet *p, unsigned cohort, unsigned swap, unsigned clients,
                         unsigned pi_age, unsigned dp_age)
{
    tc_probe_pages(p, cohort, swap, clients, pi_age, dp_age);
    static const uint8_t cuts[] = {1, 5, 9, 13, 21};
    if (clients & SP)
        for (unsigned i = 0; i < COUNT(cuts); ++i)
            tc_add(p, cohort, swap, clients, pi_age, dp_age, dp_age + 30, cuts[i], TC_SP_WORD, SP_PAGE);
    if (clients & DP)
        for (unsigned i = 0; i < COUNT(cuts); ++i)
            tc_add(p, cohort, swap, clients, pi_age, dp_age, dp_age + 30, cuts[i], TC_DP_CURSOR, SP_PAGE);
    if (clients & TC_PI_CLIENT)
        for (unsigned shift = 27; shift <= 47; shift += 10)
            tc_add(p, cohort, swap, clients, pi_age, dp_age, dp_age + shift, 4, TC_PI_WORD, SP_PAGE);
}

static void tc_insert(struct tc_packet *p, unsigned swap)
{
    static const uint16_t dp_flanks[] = {1363, 1364};
    static const uint16_t pi_leads[] = {176, 190, 194, 197, 199, 202, 206, 216};
    for (unsigned flank = 0; flank < COUNT(dp_flanks); ++flank) {
        const unsigned first = p->head.planned;
        const unsigned dp_age = dp_flanks[flank];
        const unsigned soon = dp_age + 12;
        tc_observers(p, TC_PAIR, swap, SP | DP, TC_PI_CENTER, dp_age);
        for (unsigned i = 0; i < COUNT(pi_leads); ++i) {
            const unsigned pi = pi_leads[i];
            const unsigned peers[] = {SP | TC_PI_CLIENT, DP | TC_PI_CLIENT, SP | DP | TC_PI_CLIENT};
            for (unsigned j = 0; j < COUNT(peers); ++j) {
                const unsigned clients = peers[j];
                const unsigned cohort = j == 2 ? TC_INSERT : TC_PAIR;
                for (unsigned target = 0; target < 3; ++target)
                    tc_add(p, cohort, swap, clients, pi, dp_age, soon, 4, TC_DRY, target);
                for (unsigned slot = 5; slot <= 21; slot += 8) {
                    if (clients & SP)
                        tc_add(p, cohort, swap, clients, pi, dp_age, soon, slot, TC_SP_WORD, SP_PAGE);
                    if (clients & DP)
                        tc_add(p, cohort, swap, clients, pi, dp_age, soon, slot, TC_DP_CURSOR, SP_PAGE);
                }
                tc_add(p, cohort, swap, clients, pi, dp_age, soon, 4, TC_PI_WORD, SP_PAGE);
                if (j != 2)
                    continue;
                tc_add(p, cohort, swap, clients, pi, dp_age, dp_age + 32, 4, TC_PI_WORD, SP_PAGE);
                for (unsigned slot = 5; slot <= 13; slot += 8) {
                    tc_add(p, cohort, swap, clients, pi, dp_age, soon, slot, TC_SP_STATUS, SP_PAGE);
                    tc_add(p, cohort, swap, clients, pi, dp_age, soon, slot, TC_DP_STATUS, SP_PAGE);
                }
            }
        }
        const unsigned clients = SP | DP | TC_PI_CLIENT;
        tc_observers(p, TC_OWNER, swap, clients, 197, dp_age);
        tc_add(p, TC_OWNER, swap, clients, 197, dp_age, dp_age + 30, 4, TC_OWNER_CURSOR, DP_PAGE);
        if (flank)
            for (unsigned i = first; i < p->head.planned; ++i)
                p->rows[i].key.dp_half = -1;
    }
    /* One independently checked clock earlier on the DPC-first side.
       Retain the same launches in its nearest controls. */
    const unsigned beginning = p->head.planned;
    const unsigned dp_age = dp_flanks[0];
    tc_observers(p, TC_PAIR, swap, SP | DP, TC_PI_CENTER, dp_age);
    for (unsigned pi = 194; pi <= 202; pi += 4) {
        const unsigned soon = dp_age + 12;
        const unsigned peers[] = {SP | TC_PI_CLIENT, DP | TC_PI_CLIENT, SP | DP | TC_PI_CLIENT};
        for (unsigned j = 0; j < COUNT(peers); ++j) {
            const unsigned clients = peers[j], cohort = j == 2 ? TC_INSERT : TC_PAIR;
            for (unsigned target = 0; target < 3; ++target)
                tc_add(p, cohort, swap, clients, pi, dp_age, soon, 4, TC_DRY, target);
            if (clients & SP)
                tc_add(p, cohort, swap, clients, pi, dp_age, soon, 13, TC_SP_WORD, SP_PAGE);
            if (clients & DP)
                tc_add(p, cohort, swap, clients, pi, dp_age, soon, 13, TC_DP_CURSOR, SP_PAGE);
            tc_add(p, cohort, swap, clients, pi, dp_age, soon, 4, TC_PI_WORD, SP_PAGE);
            if (j != 2)
                continue;
            tc_add(p, cohort, swap, clients, pi, dp_age, soon, 21, TC_SP_WORD, SP_PAGE);
            tc_add(p, cohort, swap, clients, pi, dp_age, soon, 21, TC_DP_CURSOR, SP_PAGE);
            tc_add(p, cohort, swap, clients, pi, dp_age, dp_age + 32, 4, TC_PI_WORD, SP_PAGE);
            tc_add(p, cohort, swap, clients, pi, dp_age, soon, 9, TC_SP_STATUS, SP_PAGE);
            tc_add(p, cohort, swap, clients, pi, dp_age, soon, 9, TC_DP_STATUS, SP_PAGE);
        }
    }
    for (unsigned i = beginning; i < p->head.planned; ++i)
        p->rows[i].key.dp_half = -1;
}

static void tc_schedule(struct tc_packet *p)
{
    for (unsigned swap = 0; swap < 2; ++swap) {
        /* PI-only snapshots include the first destination word before
           and after its publication, at the isolated PSB1 latency. */
        for (unsigned lead = 1128; lead <= 1232; lead += 4)
            tc_add(p, TC_PI_ONLY, swap, TC_PI_CLIENT, TC_PI_CENTER,
                   TC_PI_CENTER + 1090, TC_PI_CENTER + lead, 4, TC_PI_WORD, CPU_PAGE);
        tc_add(p, TC_PI_ONLY, swap, TC_PI_CLIENT, TC_PI_CENTER, TC_PI_CENTER + 1090,
               TC_PI_CENTER + 1128, 4, TC_PI_TAIL, CPU_PAGE);
        tc_add(p, TC_PI_ONLY, swap, TC_PI_CLIENT, TC_PI_CENTER, TC_PI_CENTER + 1090,
               TC_PI_CENTER + 1232, 4, TC_PI_TAIL, CPU_PAGE);
        for (unsigned mask = 0; mask <= DP; mask = mask ? mask * 2 : 1)
            tc_observers(p, TC_SOLO, swap, mask, TC_PI_CENTER, TC_DP_CENTER);

        for (unsigned late = 0; late < 2; ++late) {
            tc_observers(p, TC_CAL, swap, SP | DP, TC_PI_CENTER, TC_DP_CENTER + (late ? 65 : -65));
            tc_observers(p, TC_CAL, swap, SP | TC_PI_CLIENT, late ? 260 : 100, TC_DP_CENTER);
            tc_observers(p, TC_CAL, swap, DP | TC_PI_CLIENT, late ? 260 : 100, TC_DP_CENTER);
        }
        if (p->head.profile == TC_SCOUT) {
            for (unsigned dp = 1361; dp <= 1368; ++dp) {
                tc_probe_pages(p, TC_PAIR, swap, SP | DP, TC_PI_CENTER, dp);
                const unsigned beginning = p->head.planned;
                tc_probe_pages(p, TC_PAIR, swap, SP | DP, TC_PI_CENTER, dp);
                for (unsigned i = beginning; i < p->head.planned; ++i)
                    p->rows[i].key.dp_half = -1;
            }
            continue;
        }
        if (p->head.profile == TC_INSERT_FORWARD || p->head.profile == TC_INSERT_REVERSE) {
            tc_insert(p, swap);
            continue;
        }

        /* Both RPY1 flanks, translated from HALT-release-relative ages
           190–192 and 193–195, followed by the RTC1 crossover. */
        static const uint16_t sp_dp_gates[] = {
            1350, 1351, 1352, 1353, 1354, 1355,
            1362, 1363, 1364, 1365, 1366,
        };
        for (unsigned d = 0; d < COUNT(sp_dp_gates); ++d)
            tc_observers(p, TC_PAIR, swap, SP | DP, TC_PI_CENTER, sp_dp_gates[d]);
        static const uint16_t sp_pi[] = {190, 194, 196, 198, 199, 200, 201, 202, 206};
        static const uint16_t dp_pi[] = {178, 184, 188, 191, 192, 193, 194, 195, 198};
        for (unsigned i = 0; i < COUNT(sp_pi); ++i) {
            tc_observers(p, TC_PAIR, swap, SP | TC_PI_CLIENT, sp_pi[i], TC_DP_CENTER - 12);
            tc_observers(p, TC_PAIR, swap, DP | TC_PI_CLIENT, dp_pi[i], TC_DP_CENTER);
        }
        static const uint16_t pi_grid[] = {166, 182, 194, 202, 214};
        for (unsigned d = TC_DP_CENTER - 3; d <= TC_DP_CENTER + 3; d += 3)
            for (unsigned a = 0; a < COUNT(pi_grid); ++a)
                tc_observers(p, TC_TRIAD, swap, SP | DP | TC_PI_CLIENT, pi_grid[a], d);

        tc_observers(p, TC_OWNER, swap, SP | DP | TC_PI_CLIENT, TC_PI_CENTER, TC_DP_CENTER);
        tc_add(p, TC_OWNER, swap, SP | DP | TC_PI_CLIENT, TC_PI_CENTER, TC_DP_CENTER,
               TC_DP_CENTER + 30, 4, TC_OWNER_CURSOR, DP_PAGE);
    }
}

static void tc_code_at(const uint32_t *image, const uint32_t *symbol, bool present)
{
    volatile uint32_t *const slot = UncachedAddr(CODE + (symbol - image));
    *slot = present ? *symbol : 0;
}

static void tc_rsp(const struct tc_row *r, uint32_t source)
{
    /* Same local RD_LEN, delay loop and precise observer instruction as
       RTC1. Suppress its ancillary DPC reads for each independent visit. */
    const struct row setup = {.source = source, .key = {.mask = r->key.mask, .slots = r->key.slots}};
    stage_rsp(&setup);
    const unsigned offer = accu_rtc_rsp_offer - accu_rtc_rsp;
    const unsigned sample = accu_rtc_rsp_before - accu_rtc_rsp;
    const unsigned marker = accu_rtc_rsp_marker - accu_rtc_rsp;
    imem[offer - 5] = r->key.observer == TC_OWNER_CURSOR ? rsp_cop0(19, 10) : 0;
    imem[offer - 4] = imem[offer + 4] = 0;
    imem[sample + 3] = imem[sample + 4] = 0;
    imem[marker] = 0;
    const uint32_t ops[] = {
        [TC_DRY] = 0x00004025, [TC_SP_WORD] = rsp_load_word(8, PGO_SP_OWNER_DEST),
        [TC_DP_CURSOR] = rsp_cop0(8, 10), [TC_PI_WORD] = 0x00004025,
        [TC_OWNER_CURSOR] = 0x00004025, [TC_PI_TAIL] = 0x00004025,
        [TC_SP_STATUS] = rsp_cop0(8, 4), [TC_DP_STATUS] = rsp_cop0(8, 11),
    };
    const uint32_t witness = ops[r->key.observer];
    imem[accu_rtc_rsp_read - accu_rtc_rsp] = witness;
}

static bool tc_idle(void)
{
    return (sp[4] & 0xd) == 1 && !(dp[3] & TLS_IDLE) && !(tc_pi[4] & 15) &&
           !(*mi & (MI_SP | MI_DP | TC_PI_IRQ));
}

static void tc_code(const uint32_t *symbol, bool present)
{
    tc_code_at(accu_tc_cpu, symbol, present);
}

static uint16_t tc_payload(unsigned index)
{
    return index * 0x9e37u ^ (index >> 3) ^ 0x4567u;
}

static uint32_t tc_data(const struct tc_header *p, unsigned offset)
{
    const unsigned i = (p->cart - p->asset + offset) / 2;
    return (uint32_t)tc_payload(i) << 16 | tc_payload(i + 1);
}

static void tc_validate(const struct tc_header *p, struct tc_row *r, unsigned source, unsigned list,
                        unsigned end, unsigned probe, int pi_half, bool cart_observer)
{
    const struct tc_cell *const k = &r->key;
    const struct tc_trace *const t = &r->time;
    const unsigned origin = t->open[2];
    const bool spi = k->mask & SP, pii = k->mask & TC_PI_CLIENT;
    const unsigned half = t->open[1] - t->open[0] - 1;
    const bool joint = p->magic == JT_MAGIC;
    if (joint) {
        r->flags |= jt_phase_flags(p, r);
    } else if (half || t->open[2] - t->open[0] != 4 || (origin - p->origin) % 3 ||
        t->bank[1] - t->bank[0] > 128 || origin - t->bank[1] < TC_BANK_AGE ||
        origin - t->bank[1] > TC_BANK_AGE + 128 ||
        (t->bank[2] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        t->ri_end != t->bank[2] || t->row.hi - t->bank[0] >= 2910 ||
        t->pi.lo - origin != k->pi_age || t->sp.lo - origin != TC_SP_RELEASE ||
        t->dp.lo - origin != k->dp_age ||
        t->retire.lo - origin != TC_RETIRE_AGE || t->row.lo - origin != TC_PROBE_AGE ||
        t->half_tap[0] - t->pi.lo != (unsigned)(2 + pi_half) || t->half_tap[1] - t->sp.lo != 2 ||
        t->half_tap[2] - t->dp.lo != (unsigned)(2 + k->dp_half) ||
        t->half_tap[3] - t->cpu.lo - 1 > 1 ||
        t->prime_word != PRIME_TAG)
        r->flags |= BAD_PHASE;
    const bool straight = k->tap_age - k->dp_age < 26;
    if (!joint && (straight ? (t->cpu.lo - t->dp.hi > 16 || t->cpu.lo - t->dp.lo > 24) :
                   t->cpu.lo - origin != k->tap_age))
        r->flags |= BAD_PHASE;
    if (!t->marker.hi || t->marker.hi - t->sp.hi > TC_RETIRE_AGE - TC_SP_RELEASE ||
        ((t->state[0] & 15) != 3) || (spi && r->sp_cursor != source + 8))
        r->flags |= BAD_SP;
    if (t->state[1] != end || t->state[2] & TLS_IDLE || !(r->pending & MI_SP) || (r->pending & MI_DP))
        r->flags |= BAD_DP;
    const bool unexpected_pi_irq = (r->pending & TC_PI_IRQ) != (pii ? TC_PI_IRQ : 0);
    const bool bad_pi_state = joint ? (r->pi_status & 15u) != 0 :
        t->state[3] != (pii ? 8u : 0) || r->pi_status != t->state[3] ||
        r->pi_dram != TC_PI_DEST + (pii ? TC_LENGTH : 0) ||
        r->pi_cart != p->cart + (pii ? TC_LENGTH : 0);
    if (unexpected_pi_irq || bad_pi_state)
        r->flags |= BAD_SETUP;

    const unsigned want_sp = spi ? SP_HIGH ^ k->swap : GUARD;
    if (dmem[PGO_SP_OWNER_DEST / 4 - 1] != GUARD || dmem[PGO_SP_OWNER_DEST / 4 + 2] != GUARD ||
        dmem[PGO_SP_OWNER_DEST / 4] != want_sp ||
        dmem[PGO_SP_OWNER_DEST / 4 + 1] != (spi ? SP_LOW ^ k->swap : GUARD) ||
        ram(source)[-1] != GUARD || ram(source)[2] != GUARD ||
        ram(list)[-1] != GUARD || ram(list)[0] || ram(list)[1] || ram(list)[2] != GUARD ||
        (!joint && (ram(TC_PI_DEST)[-1] != TC_GUARD || ram(TC_PI_DEST)[TC_LENGTH / 4] != TC_GUARD)) ||
        t->row_word != tag(probe))
        r->flags |= BAD_WORD;
    if (!joint)
        for (unsigned i = 0; i < TC_LENGTH / 4; ++i)
            if (ram(TC_PI_DEST)[i] != (pii ? tc_data(p, i * 4) : TC_GUARD))
                r->flags |= BAD_WORD;

    const bool pi_observer = k->observer == TC_PI_WORD || k->observer == TC_PI_TAIL;
    const unsigned offset = k->observer == TC_PI_TAIL ? TC_LENGTH - 4 : 0;
    const bool owner_pending = r->local >= TC_OCCUPIED && r->local < TC_OCCUPIED + TC_OWNER_BYTES;
    if ((k->observer == TC_SP_WORD && r->local != GUARD && r->local != want_sp) ||
        (k->observer == TC_DP_CURSOR && r->local != list && r->local != end &&
         !(k->cohort == TC_OWNER && owner_pending)) ||
        (k->observer == TC_OWNER_CURSOR && !owner_pending) ||
        (k->observer == TC_SP_STATUS && (r->local & 1)) ||
        (k->observer == TC_DP_STATUS && (r->local & ~0x7ffu)) ||
        ((k->observer == TC_DRY || pi_observer) && r->local) ||
        (pi_observer && !cart_observer && t->cpu_word != TC_GUARD &&
         t->cpu_word != (pii ? tc_data(p, offset) : TC_GUARD)) ||
        (!joint && !pi_observer && t->cpu_word))
        r->flags |= BAD_WORD;
    /* Wide PI-only and separated-order controls have deterministic
       payloads. Keep the transition, and any observer effects, in RAW. */
    if (pi_observer && !cart_observer) {
        const unsigned age = t->cpu.lo - t->pi.lo;
        const bool before = (k->cohort == TC_PI_ONLY && age <= 1140) ||
                            (k->cohort == TC_CAL && k->pi_age == 260);
        const bool after = (k->cohort == TC_PI_ONLY && age >= 1220) ||
                           (k->cohort == TC_CAL && k->pi_age == 100);
        if ((before && t->cpu_word != TC_GUARD) || (after && t->cpu_word != tc_data(p, offset)))
            r->flags |= BAD_TIMING;
    }
    const bool calibrated_edge = k->cohort == TC_PAIR && k->mask == (SP | DP) &&
                                 (k->dp_age == 1363 || k->dp_age == 1364);
    if (k->observer == TC_DRY && (k->cohort == TC_SOLO || k->cohort == TC_CAL || calibrated_edge)) {
        /* Forced disjoint offers calibrate the late dependent row read,
           including the different cold-page cost after a PI write. */
        unsigned last = k->mask;
        if (k->cohort == TC_CAL)
            last = pii ? (k->pi_age == 260 ? TC_PI_CLIENT : k->mask & ~TC_PI_CLIENT) :
                         (k->dp_age > TC_DP_CENTER ? DP : SP);
        if (calibrated_edge)
            last = k->dp_age == 1363 ? SP : DP;
        const unsigned target[] = {SP, DP, TC_PI_CLIENT};
        const unsigned expected = last == target[k->target] ? 18 : last == TC_PI_CLIENT ? 23 : 22;
        if (t->row.hi - t->row.lo != expected)
            r->flags |= BAD_TIMING;
    }

}

static void tc_ack(struct tc_row *r, bool acknowledge_pi)
{
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    if (acknowledge_pi)
        tc_pi[4] = 2;
    *mode = 0x800;
    dma_barrier();
    r->ack = *mi;
    if (r->ack & (MI_SP | MI_DP | TC_PI_IRQ))
        r->flags |= BAD_SETUP;
}

static void tc_visit(struct tc_packet *p, struct tc_row *r)
{
    const struct tc_cell *const k = &r->key;
    const unsigned pages[] = {PAGE_A, PAGE_B, OWNER_PAGE};
    const unsigned page = k->target == CPU_PAGE ? 2 : k->swap ^ k->target;
    const uint32_t source = pages[k->swap] + SP_WORD, list = pages[!k->swap] + DPC_WORD;
    const uint32_t end = list + (k->mask & DP ? 8 : 0), probe = pages[page] + CPU_WORD;
    const bool occupied = k->cohort == TC_OWNER;
    const bool joint = p->head.magic == JT_MAGIC;
    if (!tc_idle()) {
        r->flags |= BAD_SETUP;
        return;
    }
    tc_rsp(r, source);
    dp[0] = list;
    dma_barrier();
    dp[1] = list;
    dma_barrier();
    if (!wait_current(list)) {
        r->flags |= BAD_DP;
        return;
    }
    if (occupied) {
        dp[0] = TC_OCCUPIED;
        dma_barrier();
    }
    if (!joint) {
        for (int i = -1; i <= TC_LENGTH / 4; ++i)
            ram(TC_PI_DEST)[i] = TC_GUARD;
        tc_pi[0] = TC_PI_DEST;
        tc_pi[1] = p->head.cart;
    }

    TC_LIVE = (struct tc_live){.plan = {
        .origin = p->head.origin, .prime = (uintptr_t)ram(PRIME), .probe = (uintptr_t)ram(probe),
        .observe = (uintptr_t)ram(TC_PI_DEST + (k->observer == TC_PI_TAIL ? TC_LENGTH - 4 : 0)),
        .pi_age = k->pi_age, .sp_age = TC_SP_RELEASE,
        .dp_age = k->dp_age, .tap_age = k->tap_age, .start = list, .end = end, .owner_end = TC_OCCUPIED + TC_OWNER_BYTES, .dp_half = k->dp_half,
    }, .shift = k->shift, .bank_delay = TC_BANK_AGE + k->anchor};
    if (!joint) {
        tc_code(accu_tc_pi, k->mask & TC_PI_CLIENT);
        tc_code(accu_tc_read, k->observer == TC_PI_WORD || k->observer == TC_PI_TAIL);
        tc_code(accu_tc_owner, occupied);
    }
    dma_barrier();
    if (!joint)
        inst_cache_hit_invalidate(CODE, (accu_tc_cpu_end - accu_tc_cpu) * 4);
    typedef void (*worker)(const struct tc_plan *, struct tc_trace *, const void *);
    ((worker)(uintptr_t)CODE)(&TC_LIVE.plan, &TC_LIVE.trace, CODE);

    r->time = TC_LIVE.trace;
    r->local = dmem[(k->observer == TC_OWNER_CURSOR ? RTC_LOCAL_STATUS_BEFORE : PGO_SP_RESULT) / 4];
    r->sp_cursor = sp[1];
    r->pi_dram = tc_pi[0];
    r->pi_cart = tc_pi[1];
    r->pi_status = tc_pi[4];
    r->pending = *mi;
    tc_validate(&p->head, r, source, list, end, probe, 0, false);

    if (!(r->flags & (BAD_SP | BAD_DP))) {
        dp[0] = AUDIT;
        dma_barrier();
        dp[1] = AUDIT + 8;
        dma_barrier();
        const uint32_t start = TICKS_READ();
        while (!(*mi & MI_DP) && TICKS_READ() - start < LIMIT) {}
        if (!(*mi & MI_DP) || dp[2] != AUDIT + 8)
            r->flags |= BAD_DP;
    }
    tc_ack(r, !joint);
}

static bool tc_prepare(struct tc_header *p, struct accu_result *result,
                       const uint32_t *image, const uint32_t *end, bool occupied)
{
    const size_t bytes = (end - image) * 4;
    const bool joint = p->magic == JT_MAGIC;
    /* DragonFS is the existing generated PI test asset. No SDK or cached
       ROM lookup runs inside the measured worker. */
    if ((!joint && (dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS || dfs_rom_size("/payload.bin") != TC_ROM_BYTES)) ||
        !accu_guard_rcp_origin(&p->origin) || bytes > ACCU_grant_inc_code_BYTES || !tc_idle()) {
        p->flags |= BAD_SETUP;
        return false;
    }
    if (!joint) {
        p->asset = dfs_rom_addr("/payload.bin") & 0x1fffffffu;
        p->cart = (p->asset + 511u) & ~511u;
    } else {
        /* RTJ1 v2 describes the two Count deadlines in the fields that
           RTX1 uses for its inactive cartridge descriptor. */
        p->cart = JT_PRIME_AGE;
        p->asset = JT_OPEN_DELAY;
    }
    if ((!joint && (p->cart < 0x10000000u || p->cart + TC_LENGTH > p->asset + TC_ROM_BYTES)) ||
        !accu_probe_claim_rdp_sp_video(result)) {
        p->flags |= BAD_SETUP;
        return false;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *mask = 0x554;
    *mask = 2;
    if (!joint) {
        tc_pi_saved[0] = tc_pi[0];
        tc_pi_saved[1] = tc_pi[1];
        for (unsigned i = 0; i < COUNT(tc_domain); ++i)
            tc_pi_saved[2 + i] = tc_pi[5 + i];
        accu_on_cleanup(tc_restore);
        for (unsigned i = 0; i < COUNT(tc_domain); ++i) {
            tc_pi[5 + i] = tc_domain[i];
            p->domain[i] = tc_pi[5 + i];
            if (p->domain[i] != tc_domain[i])
                p->flags |= BAD_SETUP;
        }
    }
    if (!accu_probe_quiet_ntsc_video() || !(*ri & RI_ENABLE) ||
        *ram(0x04500004) || (*ram(0x0450000c) & 0xc0000000u) || (*ram(0x04800018) & 3u)) {
        p->flags |= BAD_SETUP;
        return false;
    }
    p->vi[0] = vi[0];
    p->vi[1] = vi[9];
    p->vi[2] = vi[10];
    p->ri = *ri;
    dp[3] = 0x15;
    prepare_pages();
    *ram(OWNER_PAGE + CPU_WORD) = tag(OWNER_PAGE + CPU_WORD);
    if (!joint) {
        data_cache_hit_writeback_invalidate((void *)(0x80000000u | (TC_PI_DEST - 16)), TC_LENGTH + 32);
        if (occupied) {
            data_cache_hit_writeback_invalidate((void *)(0x80000000u | TC_OCCUPIED), TC_OWNER_BYTES);
            for (unsigned i = 0; i < TC_OWNER_BYTES / 4; ++i)
                ram(TC_OCCUPIED)[i] = 0;
        }
    }
    for (unsigned i = 0; i < (unsigned)(accu_rtc_rsp_end - accu_rtc_rsp); ++i)
        imem[i] = accu_rtc_rsp[i];
    dma_barrier();
    accu_install_code(CODE, image, bytes);
    p->code = (uintptr_t)CODE;
    p->rsp_offer = 4 * (accu_rtc_rsp_offer - accu_rtc_rsp);
    p->rsp_tap = 4 * (accu_rtc_rsp_read - accu_rtc_rsp);
    return true;
}

static void tc_scope(struct accu_result *result, unsigned profile, bool joint)
{
    struct tc_packet *const p = &TC_PACKET;
    memset(p, 0, offsetof(struct tc_packet, rows));
    p->head.magic = joint ? JT_MAGIC : TC_MAGIC;
    p->head.version = joint ? 2 : 1;
    p->head.stride = sizeof *p->rows;
    p->head.profile = profile;
    const uint32_t state = C0_STATUS(), start = TICKS_READ();
    const uint32_t *const image = joint ? accu_jt_cpu : accu_tc_cpu;
    const uint32_t *const end = joint ? accu_jt_cpu_end : accu_tc_cpu_end;
    if (!tc_prepare(&p->head, result, image, end, true))
        goto capture;
    p->head.launch[0] = joint ? 0 : p->head.code + 4 * (accu_tc_pi - image);
    p->head.launch[1] = p->head.code + 4 * ((joint ? accu_jt_sp : accu_tc_sp) - image);
    p->head.launch[2] = p->head.code + 4 * ((joint ? accu_jt_dp : accu_tc_dp) - image);
    if (joint)
        jt_schedule(p);
    else
        tc_schedule(p);
    const bool reverse = joint ? profile && !(profile & 1) :
                         profile == TC_REVERSE || profile == TC_INSERT_REVERSE;
    for (unsigned j = 0; j < p->head.planned && !(p->head.flags & (BAD_SETUP | BAD_DP | BAD_SP)); ++j) {
        const unsigned i = order(j, p->head.planned, reverse);
        tc_visit(p, &p->rows[i]);
        p->head.flags |= p->rows[i].flags;
        ++p->head.count;
    }
    if (vi[0] & 3 || vi[9] || vi[10] != 0x03ff0000)
        p->head.flags |= BAD_PHASE;
    if (!p->head.planned || p->head.count != p->head.planned)
        p->head.flags |= BAD_SETUP;
    if (joint && !p->head.flags)
        jt_grade(p);
capture:
    p->head.elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(state);
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->head.flags, 0);
    const size_t size = offsetof(struct tc_packet, rows) + p->head.planned * sizeof *p->rows;
    data_cache_hit_writeback(p, size);
    accu_probe_capture(joint ? JT_ID : ID, p, size);
}
