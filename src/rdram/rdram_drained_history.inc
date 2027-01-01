/* Keep the RTX1 SP read and PI delivery, changing only the CPU
   commands between launch and the late dependent page probe. */
#include "rdram_drained_history_layout.h"
#include "cpu/count_phase.h"

enum {
    DC_ID = 4129, DC_MAGIC = 0x44434831, /* DCH1 */
    DC_EARLY = 1238, DC_LATE = 1284, DC_NEAR = 1300, DC_SPACING = 48, DC_ROWS = 1090,
    DC_SETUP = 0x100, DC_CLOCK = 0x200, DC_VALUE_BAD = 0x400, DC_DRAIN_BAD = 0x800,
    DC_PAGE = 0x1000, DC_RETURN = 0x2000, DC_WITNESS = 0x4000,
    DC_OVERLAP = 1, DC_CART_TAP = 2, DC_PI_OLD_CLOCKS = 2323,
};
enum dc_command { DC_SHAM, DC_MI, DC_VI, DC_RAM };
struct dc_sample { uint32_t stamp[6], value; };
struct dc_live {
    struct tc_plan plan;
    struct tc_trace trace;
    uint32_t address, first, second;
    int32_t pi_half;
    struct dc_sample sample[2];
    uint32_t drain, padding;
};
struct dc_row {
    struct tc_row core;
    uint8_t command, commands, mode;
    int8_t pi_half;
    struct dc_sample sample[2];
    uint32_t drain;
};
struct dc_packet { struct tc_header head; struct dc_row rows[DC_ROWS]; };
#define DC_PACKET (*(struct dc_packet *)ACCU_SCRATCH(probe_packet))
#define DC_LIVE (*(struct dc_live *)ACCU_SCRATCH(cache_pressure_live))

_Static_assert(sizeof(struct dc_row) == 240 && offsetof(struct dc_packet, rows) == 100 &&
               sizeof DC_PACKET <= ACCU_probe_packet_BYTES, "DCH1 row and mailbox");
_Static_assert(sizeof DC_LIVE <= ACCU_cache_pressure_live_BYTES && sizeof DC_LIVE % 16 == 0 &&
               offsetof(struct dc_live, address) - sizeof(struct tc_plan) == DC_REGISTER &&
               offsetof(struct dc_live, sample[0]) - sizeof(struct tc_plan) == DC_FIRST_TRACE &&
               offsetof(struct dc_live, sample[1]) - sizeof(struct tc_plan) == DC_SECOND_TRACE &&
               offsetof(struct dc_live, drain) - sizeof(struct tc_plan) == DC_DRAIN,
               "DCH1 warm live block and trace offsets");
extern const uint32_t accu_dc_cpu[], accu_dc_cpu_end[], accu_dc_pi[], accu_dc_owner[],
                      accu_dc_sp[], accu_dc_first[], accu_dc_second[], accu_dc_read[];

static struct dc_row *dc_add(struct dc_packet *p, unsigned swap, unsigned pi, int half, unsigned clients,
                             unsigned command, unsigned commands, unsigned age, unsigned cohort,
                             unsigned observer, unsigned tap_age, unsigned slot, unsigned target)
{
    if (p->head.planned == DC_ROWS) {
        p->head.flags |= DC_SETUP;
        return NULL;
    }
    struct dc_row *const r = &p->rows[p->head.planned++];
    *r = (struct dc_row){
        .core.key = {
            .pi_age = pi, .dp_age = age, .tap_age = tap_age, .slots = slot, .mask = clients,
            .observer = observer, .target = target, .swap = swap, .cohort = cohort,
        },
        .command = command, .commands = commands, .pi_half = half,
        .mode = age > DC_NEAR ? DC_OVERLAP : 0,
    };
    return r;
}

static void dc_pages(struct dc_packet *p, unsigned swap, unsigned pi, int half, unsigned clients,
                     unsigned command, unsigned commands, unsigned age, unsigned cohort)
{
    for (unsigned target = 0; target < 3; ++target)
        dc_add(p, swap, pi, half, clients, command, commands, age, cohort, TC_DRY, 1480, 4, target);
}

static void dc_observations(struct dc_packet *p, unsigned swap, unsigned pi,
                            unsigned clients, unsigned command, unsigned age)
{
    static const uint8_t sp_slots[] = {1, 5, 9, 13, 21, 33, 41, 49, 65, 81};
    if (clients & SP)
        for (unsigned i = 0; i < COUNT(sp_slots); ++i)
            dc_add(p, swap, pi, 0, clients, command, 1, age,
                   TC_PAIR, TC_SP_WORD, 1480, sp_slots[i], SP_PAGE);
    if (!(clients & TC_PI_CLIENT))
        return;
    for (unsigned t = (age == DC_EARLY ? 1330 : 1390); t <= 1420; t += 10)
        dc_add(p, swap, pi, 0, clients, command, 1, age,
               TC_PAIR, TC_PI_WORD, t, 4, CPU_PAGE);
    if (clients == TC_PI_CLIENT && age == DC_EARLY) {
        struct dc_row *const cart = dc_add(p, swap, pi, 0, clients, command, 1, age,
                                           TC_PAIR, TC_PI_WORD, 1330, 4, CPU_PAGE);
        if (cart)
            cart->mode |= DC_CART_TAP;
    }
}

static void dc_schedule(struct dc_packet *p)
{
    const unsigned profile = (p->head.profile + 1) / 2;
    const unsigned pair = SP | TC_PI_CLIENT;
    for (unsigned swap = 0; swap < 2; ++swap) {
        if (!profile) {
            for (unsigned pi = 199; pi <= 200; ++pi)
                for (int half = -1; half <= 0; ++half)
                    for (unsigned cmd = DC_SHAM; cmd <= DC_VI; ++cmd) {
                        dc_pages(p, swap, pi, half, pair, cmd, 1, DC_LATE, TC_PAIR);
                        dc_pages(p, swap, pi, half, pair, cmd, 2, DC_NEAR, TC_PAIR);
                    }
            for (unsigned pi = 100; pi <= 260; pi += 160)
                dc_pages(p, swap, pi, 0, pair, DC_SHAM, 1, DC_LATE, TC_CAL);
        } else if (profile == 1) {
            for (unsigned pi = 194; pi <= 205; ++pi)
                for (int half = -1; half <= 0; ++half)
                    for (unsigned cmd = DC_SHAM; cmd <= DC_VI; ++cmd)
                        dc_pages(p, swap, pi, half, pair, cmd, 1, DC_LATE, TC_PAIR);
        } else if (profile == 2) {
            for (unsigned pi = 198; pi <= 201; ++pi)
                for (int half = -1; half <= 0; ++half)
                    for (unsigned ago = DC_EARLY; ago <= DC_NEAR; ago += DC_NEAR - DC_EARLY)
                        for (unsigned count = 1; count <= 2; ++count)
                            for (unsigned cmd = DC_SHAM; cmd <= DC_VI; ++cmd)
                                dc_pages(p, swap, pi, half, pair, cmd, count, ago, TC_PAIR);
        } else if (profile == 3) {
            for (unsigned pi = 100; pi <= 260; pi += 160)
                dc_pages(p, swap, pi, 0, pair, DC_SHAM, 1, DC_LATE, TC_CAL);
            for (unsigned cmd = DC_SHAM; cmd <= DC_VI; ++cmd)
                for (unsigned ago = DC_EARLY; ago <= DC_NEAR; ago += DC_NEAR - DC_EARLY) {
                    for (unsigned clients = 0; clients <= pair; ++clients) {
                        dc_pages(p, swap, 199, 0, clients, cmd, 1, ago, clients == pair ? TC_PAIR : TC_SOLO);
                        dc_observations(p, swap, 199, clients, cmd, ago);
                    }
                    dc_pages(p, swap, 200, 0, pair, cmd, 1, ago, TC_PAIR);
                    dc_observations(p, swap, 200, pair, cmd, ago);
                }
        } else {
            for (unsigned pi = 198; pi <= 201; ++pi)
                for (int half = -1; half <= 0; ++half)
                    for (unsigned cmd = DC_SHAM; cmd <= DC_RAM; ++cmd)
                        for (unsigned ago = 1346; ago <= 1370; ago += 6)
                            dc_pages(p, swap, pi, half, pair, cmd, 1, ago, TC_PAIR);
        }
    }
}

static void dc_check_insert(const struct tc_header *p, struct dc_row *r, unsigned third_page)
{
    const struct tc_cell *const key = &r->core.key;
    const struct tc_trace *const time = &r->core.time;
    const unsigned origin = time->open[2];
    const unsigned expect = r->command == DC_MI ? 0x02020102 : r->command == DC_RAM ? tag(third_page) : 0;
    for (unsigned i = 0; i < 2; ++i) {
        const struct dc_sample *const w = &r->sample[i];
        const unsigned age = key->dp_age - (i ? 0 : DC_SPACING);
        const bool active = r->command && (i || r->commands == 2);
        uint32_t clocks;
        if (w->stamp[0] - origin != age || !accu_count_phase_cycles(w->stamp, &clocks))
            r->core.flags |= DC_CLOCK;
        if (w->value != (active ? expect : 0))
            r->core.flags |= DC_VALUE_BAD;
    }
    if (!(r->mode & DC_OVERLAP)) {
        /* Bound the earliest RSP offer from the release and scalar
           runway. The positive overlap scope retains its late close. */
        const unsigned sp_floor = 4 * TC_SP_RELEASE +
            3 * (accu_rtc_rsp_offer - accu_rtc_rsp + 39 * 3);
        if (r->sample[0].stamp[5] - origin >= key->dp_age ||
            4 * (r->sample[1].stamp[5] - origin) + 16 >= sp_floor ||
            r->drain - origin != key->dp_age + DC_DRAIN_DELAY)
            r->core.flags |= DC_DRAIN_BAD;
        /* PSB1 measured the aligned cartridge cursor two bytes short
           and the first destination word old at this earlier boundary. */
        if ((key->mask & TC_PI_CLIENT) && r->command &&
            2 * (r->sample[1].stamp[5] - time->pi.lo) + 8 >= DC_PI_OLD_CLOCKS)
            r->core.flags |= DC_DRAIN_BAD;
    }
    if (r->mode & DC_CART_TAP) {
        const unsigned sent = time->cpu_word - p->cart;
        if (sent != 124)
            r->core.flags |= DC_VALUE_BAD;
    }
}

static unsigned dc_grade(const struct dc_row *r)
{
    const struct tc_cell *const k = &r->core.key;
    unsigned flags = 0;
    for (unsigned i = 0; i < 2; ++i) {
        const bool active = r->command && (i || r->commands == 2);
        unsigned expected = active ? 0 : 3;
        if (active && !(r->mode & DC_OVERLAP)) {
            expected = r->command == DC_MI ? 14 + (k->dp_age != DC_EARLY) :
                                            25 + (k->dp_age == DC_LATE);
        }
        uint32_t clocks;
        if (expected && (!accu_count_phase_cycles(r->sample[i].stamp, &clocks) || clocks != expected))
            flags |= DC_RETURN;
    }
    if (!(r->mode & DC_OVERLAP) && k->cohort == TC_PAIR && k->observer == TC_DRY &&
        k->mask == (SP | TC_PI_CLIENT)) {
        const bool pi_last = k->pi_age >= 200;
        const unsigned expect = pi_last ? (k->target == CPU_PAGE ? 18 : 23) :
                                         (k->target == SP_PAGE ? 18 : 22);
        if (r->core.time.row.hi - r->core.time.row.lo != expect)
            flags |= DC_PAGE;
    }
    if (k->pi_age == 199 && k->observer == TC_PI_WORD && !(r->mode & DC_CART_TAP) &&
        (k->mask & TC_PI_CLIENT) && (r->core.time.cpu_word != TC_GUARD) != (k->tap_age >= 1370))
        flags |= DC_WITNESS;
    if (k->pi_age == 199 && k->observer == TC_SP_WORD) {
        const bool fresh = r->core.local != GUARD;
        if ((k->mask == SP && fresh != (k->slots >= 13)) ||
            (k->mask == (SP | TC_PI_CLIENT) && k->slots <= 33 && fresh))
            flags |= DC_WITNESS;
    }
    return flags;
}

static void dc_visit(const struct tc_header *p, struct dc_row *r)
{
    struct tc_row *const q = &r->core;
    const struct tc_cell *const k = &q->key;
    const unsigned pages[] = {PAGE_A, PAGE_B, OWNER_PAGE};
    const unsigned page = k->target == CPU_PAGE ? 2 : k->swap ^ k->target;
    const uint32_t source = pages[k->swap] + SP_WORD, list = pages[!k->swap] + DPC_WORD;
    const uint32_t probe = pages[page] + CPU_WORD;
    const uint32_t third_page = pages[!k->swap] + CPU_WORD;
    if (!tc_idle()) {
        q->flags |= DC_SETUP;
        return;
    }
    tc_rsp(q, source);
    dp[0] = list;
    dma_barrier();
    dp[1] = list;
    dma_barrier();
    if (!wait_current(list)) {
        q->flags |= BAD_DP;
        return;
    }
    for (int i = -1; i <= TC_LENGTH / 4; ++i)
        ram(TC_PI_DEST)[i] = TC_GUARD;
    tc_pi[0] = TC_PI_DEST;
    tc_pi[1] = p->cart;

    DC_LIVE = (struct dc_live){
        .plan = {
            .origin = p->origin, .prime = (uintptr_t)ram(PRIME), .probe = (uintptr_t)ram(probe),
            .observe = r->mode & DC_CART_TAP ? (uintptr_t)(tc_pi + 1) : (uintptr_t)ram(TC_PI_DEST),
            .pi_age = k->pi_age, .sp_age = TC_SP_RELEASE,
            .tap_age = k->tap_age,
        },
        .address = r->command == DC_VI ? 0xa4400024u :
                   r->command == DC_RAM ? (uintptr_t)ram(third_page) : 0xa4300004u,
        .first = k->dp_age - DC_SPACING, .second = k->dp_age, .pi_half = r->pi_half,
    };
    tc_code_at(accu_dc_cpu, accu_dc_pi, k->mask & TC_PI_CLIENT);
    tc_code_at(accu_dc_cpu, accu_dc_owner, false);
    tc_code_at(accu_dc_cpu, accu_dc_first, r->command && r->commands == 2);
    tc_code_at(accu_dc_cpu, accu_dc_second, r->command);
    tc_code_at(accu_dc_cpu, accu_dc_read, k->observer == TC_PI_WORD);
    dma_barrier();
    inst_cache_hit_invalidate(CODE, (accu_dc_cpu_end - accu_dc_cpu) * 4);
    typedef void (*worker)(const struct tc_plan *, struct tc_trace *, const void *);
    ((worker)(uintptr_t)CODE)(&DC_LIVE.plan, &DC_LIVE.trace, CODE);

    q->time = DC_LIVE.trace;
    r->sample[0] = DC_LIVE.sample[0];
    r->sample[1] = DC_LIVE.sample[1];
    r->drain = DC_LIVE.drain;
    q->local = dmem[PGO_SP_RESULT / 4];
    q->sp_cursor = sp[1];
    q->pi_dram = tc_pi[0];
    q->pi_cart = tc_pi[1];
    q->pi_status = tc_pi[4];
    q->pending = *mi;
    tc_validate(p, q, source, list, list, probe, r->pi_half, r->mode & DC_CART_TAP);
    dc_check_insert(p, r, third_page);
    q->flags |= dc_grade(r);
    tc_ack(q, true);
}

static void dc_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct dc_packet *const p = &DC_PACKET;
    struct tc_header *const header = &p->head;
    *header = (struct tc_header){
        .magic = DC_MAGIC, .version = 1, .stride = sizeof p->rows[0], .profile = accu_test_argument(),
    };
    const uint32_t state = C0_STATUS(), start = TICKS_READ();
    if (header->profile <= 8 && tc_prepare(header, result, accu_dc_cpu, accu_dc_cpu_end, false)) {
        header->launch[0] = header->code + 4 * (accu_dc_pi - accu_dc_cpu);
        header->launch[1] = header->code + 4 * (accu_dc_sp - accu_dc_cpu);
        header->launch[2] = header->code + 4 * (accu_dc_second - accu_dc_cpu);
        dc_schedule(p);
        const bool reverse = header->profile && !(header->profile & 1);
        for (unsigned j = 0; j < header->planned && !(header->flags & (BAD_SETUP | BAD_SP | BAD_DP)); ++j) {
            struct dc_row *const row = &p->rows[order(j, header->planned, reverse)];
            dc_visit(header, row);
            header->flags |= row->core.flags;
            ++header->count;
        }
        if ((vi[0] & 3) || vi[9] || vi[10] != 0x03ff0000)
            header->flags |= BAD_PHASE;
    }
    if (!header->planned || header->count != header->planned)
        header->flags |= DC_SETUP;
    header->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(state);
    if (result->kind != ACCU_FAULT)
        accu_exact(result, header->flags, 0);
    const size_t bytes = offsetof(struct dc_packet, rows) + header->planned * sizeof p->rows[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(DC_ID, p, bytes);
}

static const struct accu_parameter_range dc_ranges[] = {
    {1, 2, 1, "Drained command crossover, forward/reverse"},
    {3, 4, 1, "One and two commands at two gaps, forward/reverse"},
    {5, 6, 1, "Solo, forced-order and destination observations, forward/reverse"},
    {7, 8, 1, "Overlapping command controls, forward/reverse"},
};
static const struct accu_parameters dc_parameters = {.ranges = dc_ranges, .range_count = COUNT(dc_ranges)};
const struct accu_test_meta accu_meta_4129 = {.parameters = &dc_parameters};
