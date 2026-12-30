/* #4061 SWE1 crosses the same cached SW with independent external loads.
 * The prefix, return and dependent-use closes are separate visits. */
#include "sysad_endpoint_grade.h"

enum {
    ENDPOINT_FORWARD = 0x0f, ENDPOINT_REVERSE,
    ENDPOINT_MAGIC = 0x53574531, /* SWE1 */
    ENDPOINT_PIF = 0xbfc007c4, ENDPOINT_VI = 0xa4400008,
    ENDPOINT_SP_PC = 0xa4080000, ENDPOINT_DPC = 0xa4100010,
    ENDPOINT_SI_STATUS = 0xa4800018, ENDPOINT_MI_MASK = 0xa430000c,
    ENDPOINT_SI_BUSY = 3, ENDPOINT_SI_ERROR = 8, ENDPOINT_SI_IRQ = 0x1000, ENDPOINT_MI_SI = 2,
    ENDPOINT_VI_IDLE = 320, ENDPOINT_VI_POST = 304,
    ENDPOINT_ROWS = 3078,
};

static const uint32_t endpoint_sinks[] = {ENDPOINT_PIF, ENDPOINT_VI, ENDPOINT_SP_PC, DMEM, RAM};
static const uint32_t endpoint_sources[] = {MI_VERSION_ADDR, ENDPOINT_DPC, ENDPOINT_VI, DMEM, RAM};
static const uint8_t endpoint_gaps[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, SWE_GAP_MAX, 2};

struct endpoint_live {
    uint32_t origin, phase, sink, source, prime[2], bank[4], stamp[6], value, seeds[2];
    uint32_t tags[SWE_TAGS], dependent, data, next_addr, next_data;
};

struct endpoint_row {
    uint8_t route, gap_index, mode, cut, port, phase;
    uint16_t flags;
    uint32_t bank[4], stamp[6], value, dependent, readback, dpc_before, si[4], mi;
};

struct endpoint_packet {
    uint32_t magic, version, stride, count, flags, profile, origin, store, elapsed;
    uint32_t saved_pif[16], saved_dmem[3], saved_ram[3], sp_status, sp_pc, si_mask, pending, error;
    struct endpoint_row rows[ENDPOINT_ROWS];
};

#define ENDPOINT_LIVE (*(struct endpoint_live *)ACCU_SCRATCH(cop1_zero_live))
#define ENDPOINT_PACKET (*(struct endpoint_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof ENDPOINT_LIVE <= ACCU_cop1_zero_live_BYTES &&
               sizeof ENDPOINT_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct endpoint_live, next_data) == SWE_NEXT_DATA &&
               offsetof(struct endpoint_live, dependent) == SWE_DEPENDENT &&
               offsetof(struct endpoint_live, stamp) == SWR_STAMP &&
               sizeof(struct endpoint_row) == 84 && offsetof(struct endpoint_packet, rows) == 144,
               "SWE1 scratch and packet layout");

extern const uint32_t accu_swe_image[], accu_swe_end[], accu_swe_store[], accu_swe_close[], accu_swe_ops[];

static bool endpoint_has_write(unsigned route, unsigned target)
{
    return route == target || (route >= E_PIF_DMEM && (target == E_PIF || target == E_DMEM));
}

static unsigned endpoint_data(const struct endpoint_packet *p, unsigned target)
{
    switch (target) {
    case E_PIF: return p->saved_pif[1];
    case E_VI: return ENDPOINT_VI_POST;
    case E_SP_PC: return p->sp_pc;
    default: return SWR_LOW;
    }
}

static bool endpoint_si(struct endpoint_packet *p, struct endpoint_row *r, bool posted)
{
    volatile uint32_t *const status = word(ENDPOINT_SI_STATUS);
    const unsigned watched = ENDPOINT_SI_BUSY | ENDPOINT_SI_ERROR | ENDPOINT_SI_IRQ;
    const unsigned expected = p->error | (posted ? ENDPOINT_SI_IRQ : 0);
    const uint32_t start = TICKS_READ();
    r->si[0] = start;
    r->si[1] = *status;
    r->si[2] = TICKS_READ();
    uint32_t sample = r->si[1];
    do {
        const uint32_t mi = *mi_pending;
        if ((sample & watched) == expected && ((mi ^ p->pending) == (posted ? ENDPOINT_MI_SI : 0))) {
            r->si[3] = TICKS_READ();
            r->mi = mi;
            if (posted) {
                *status = 0; /* ACK SI only after the independent terminal witness. */
                return (*mi_pending == p->pending) && !(*status & (ENDPOINT_SI_BUSY | ENDPOINT_SI_IRQ));
            }
            return true;
        }
        sample = *status;
    } while (posted && TICKS_READ() - start < 8192);
    r->mi = *mi_pending;
    return false;
}

static bool endpoint_select(unsigned route, unsigned g, unsigned mode, unsigned cut, unsigned port)
{
    const unsigned gap = endpoint_gaps[g];
    const bool timer = g == sizeof endpoint_gaps - 1;
    const bool edge = gap == 0 || gap == 2 || gap == 12 || gap == SWE_GAP_MAX;
    if (port >= E_DMEM_WORD)
        return edge && !timer && cut == E_USE && mode != E_DRAINED &&
               route == (port == E_DMEM_WORD ? E_DMEM : E_RAM);
    if (cut == E_PREFIX && port != E_MI)
        return false;
    if (mode == E_DRAINED)
        return route < E_PIF_DMEM && gap == 0 && cut == E_USE;
    if (mode == E_IDLE && route != E_PIF)
        return false;
    if (route >= E_PIF_DMEM)
        return edge && !timer && cut != E_RETURN;
    return cut != E_RETURN || edge;
}

static void endpoint_install(unsigned route, unsigned gap, bool timer, unsigned mode, unsigned cut, unsigned bytes)
{
    uint32_t image[ACCU_refresh_field_code_BYTES / 4];
    memcpy(image, accu_swe_image, bytes);
    uint32_t *const store = image + (accu_swe_store - accu_swe_image);
    const bool mixed = route >= E_PIF_DMEM;
    store[0] = mode == E_POSTED ? accu_swr_ops[SW] : 0;
    if (mixed)
        store[1] = accu_swe_ops[0];
    uint32_t *const load = store + 1 + mixed + gap;
    if (timer)
        load[-2] = load[-1] = accu_swe_ops[2];
    if (cut != E_PREFIX)
        load[0] = accu_swr_ops[WIDTHS + 1];
    if (cut == E_USE)
        load[1] = accu_swe_ops[1];
    /* No Count read occurs between the posted word and the selected LW.
       The two-MFC0 visit preserves their slots at the same PCs as the ALUs. */
    memcpy(load + cut, accu_swe_close, 4 * (accu_swe_end - accu_swe_close));
    accu_install_code(CODE, image, bytes);
}

static int endpoint_clocks(const struct endpoint_row *r)
{
    const uint32_t *const s = r->stamp;
    return (int)(2 * (s[3] - s[0]) + half(s + 3) - half(s));
}

static void endpoint_visit(struct endpoint_packet *p, unsigned route, unsigned g, unsigned mode,
                           unsigned cut, unsigned port, unsigned phase)
{
    struct endpoint_row *const r = &p->rows[p->count++];
    *r = (struct endpoint_row){.route = route, .gap_index = g, .mode = mode, .cut = cut,
        .port = port, .phase = phase};
    const unsigned target = route == E_PIF_DMEM ? E_PIF : route == E_DMEM_PIF ? E_DMEM : route;
    const unsigned next = route == E_DMEM_PIF ? E_PIF : E_DMEM;
    const bool pif_post = mode != E_IDLE && endpoint_has_write(route, E_PIF);
    const bool stores = mode != E_IDLE;
    const unsigned data = endpoint_data(p, target);
    volatile uint32_t *const dmem = word(DMEM);
    volatile uint32_t *const ram = word(RAM);
    vi[2] = ENDPOINT_VI_IDLE;
    dmem[0] = ram[0] = initial_word(2);
    if (mode == E_DRAINED) {
        *word(endpoint_sinks[target]) = data;
        if (!endpoint_si(p, r, pif_post)) {
            p->flags |= r->flags = BAD_SETUP;
            return;
        }
    }

    r->dpc_before = *word(ENDPOINT_DPC);
    ENDPOINT_LIVE = (struct endpoint_live){.origin = p->origin, .phase = phase,
        .sink = endpoint_sinks[target], .source = endpoint_sources[port],
        .prime = {PEER, RAM + 16}, .data = data,
        .next_addr = endpoint_sinks[next], .next_data = endpoint_data(p, next)};
    ((void (*)(struct endpoint_live *))CODE)(&ENDPOINT_LIVE);
    r->value = ENDPOINT_LIVE.value;
    r->dependent = ENDPOINT_LIVE.dependent;
    memcpy(r->bank, ENDPOINT_LIVE.bank, sizeof r->bank);
    memcpy(r->stamp, ENDPOINT_LIVE.stamp, sizeof r->stamp);
    if (mode != E_DRAINED && !endpoint_si(p, r, pif_post))
        r->flags |= BAD_SETUP;

    const uint32_t code_tag = ((SWR_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < SWE_TAGS; ++i)
        if ((ENDPOINT_LIVE.tags[i] & 0x0fffff80u) != code_tag)
            r->flags |= BAD_CACHE;
    const uint32_t *const s = r->stamp, *const b = r->bank;
    if (half(s) > 1 || half(s + 3) > 1 || s[2] - s[0] != 3 || s[5] - s[3] != 3 ||
        (2 * ((s[0] - p->origin) % 3) + half(s)) % PHASES != phase ||
        b[1] - b[0] > 96 || b[2] != (PAIR_REFRESH | RI_BANK) || b[2] != b[3] ||
        s[0] - b[1] < SWR_AGE || s[5] - b[0] > PAIR_LAST_AGE || s[3] - s[0] > 128)
        r->flags |= BAD_OPEN;

    const unsigned expected_vi = stores && endpoint_has_write(route, E_VI) ? ENDPOINT_VI_POST : ENDPOINT_VI_IDLE;
    const unsigned expected_dmem = stores && endpoint_has_write(route, E_DMEM) ? SWR_LOW : initial_word(2);
    const unsigned expected_ram = stores && endpoint_has_write(route, E_RAM) ? SWR_LOW : initial_word(2);
    const uint32_t observed[] = {*word(MI_VERSION_ADDR), *word(ENDPOINT_DPC), vi[2], dmem[0], ram[0]};
    const uint32_t expected[] = {VERSION_WORD, 0, expected_vi, expected_dmem, expected_ram};
    r->readback = observed[port];
    /* DPC_CLOCK keeps advancing while DPC is idle. Watch its 24-bit
       forward interval across the read and its separately captured use. */
    if (cut != E_PREFIX &&
        (!endpoint_read_valid(port, r->value, expected[port], r->dpc_before, r->readback) ||
         (cut == E_USE && r->dependent != (r->value ^ data))))
        r->flags |= BAD_WORD;
    if (observed[E_WIDTH] != expected_vi || observed[E_DMEM_WORD] != expected_dmem ||
        observed[E_RAM_WORD] != expected_ram || dmem[-1] != initial_word(1) || dmem[1] != initial_word(3) ||
        ram[-1] != initial_word(1) || ram[1] != initial_word(3) ||
        *word(ENDPOINT_SP_PC) != p->sp_pc || *word(STATUS_ADDR) != p->sp_status ||
        vi[0] || ENDPOINT_LIVE.seeds[0] != PEER_SEED || ENDPOINT_LIVE.seeds[1] != RAM_SEED)
        r->flags |= BAD_WORD;
    if (pif_post)
        for (unsigned i = 0; i < 16; ++i)
            if (word(ENDPOINT_PIF - 4)[i] != p->saved_pif[i])
                r->flags |= BAD_WORD;
    p->flags |= r->flags;
}

static void endpoint_restore(void)
{
    struct endpoint_packet *const p = &ENDPOINT_PACKET;
    volatile uint32_t *const status = word(ENDPOINT_SI_STATUS);
    const unsigned start = TICKS_READ();
    while ((*status & ENDPOINT_SI_BUSY) && TICKS_READ() - start < 8192) {}
    if (!(*status & ENDPOINT_SI_BUSY)) {
        if (*status & ENDPOINT_SI_IRQ)
            *status = 0;
        for (unsigned i = 0; i < 16; ++i)
            if (word(ENDPOINT_PIF - 4)[i] != p->saved_pif[i]) {
                p->flags |= BAD_RESTORE;
                accu_si_restore_idle_packet(p->saved_pif);
                break;
            }
        *word(ENDPOINT_MI_MASK) = p->si_mask & ENDPOINT_MI_SI ? 8 : 4;
    } else {
        p->flags |= BAD_RESTORE;
    }
    for (unsigned i = 0; i < 3; ++i) {
        (word(DMEM) - 1)[i] = p->saved_dmem[i];
        (word(RAM) - 1)[i] = p->saved_ram[i];
    }
    accu_probe_restore_video();
}

static void endpoint_finish(struct accu_result *result)
{
    struct endpoint_packet *const p = &ENDPOINT_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->count != ENDPOINT_ROWS)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        for (unsigned i = 0; !p->flags && i < p->count; ++i) {
            const struct endpoint_row *const r = &p->rows[i];
            const int clocks = endpoint_expected(r->route, r->mode, r->cut, r->port, endpoint_gaps[r->gap_index],
                                                r->gap_index == sizeof endpoint_gaps - 1, r->phase);
            if (clocks >= 0)
                accu_timing_check(result, endpoint_clocks(r), clocks, clocks);
        }
    }
    accu_probe_capture(ID, p, offsetof(struct endpoint_packet, rows) + p->count * sizeof p->rows[0]);
}

static void endpoint_test(struct accu_result *result, unsigned profile)
{
    struct endpoint_packet *const p = &ENDPOINT_PACKET;
    const unsigned bytes = 4 * (accu_swe_end - accu_swe_image);
    const bool reverse = profile == ENDPOINT_REVERSE;
    *p = (struct endpoint_packet){.magic = ENDPOINT_MAGIC, .version = 2, .stride = sizeof p->rows[0],
        .profile = profile, .store = SWR_CODE + 4 * (accu_swe_store - accu_swe_image), .elapsed = TICKS_READ()};
    p->sp_status = *word(STATUS_ADDR);
    p->sp_pc = *word(ENDPOINT_SP_PC);
    p->pending = *mi_pending;
    p->error = *word(ENDPOINT_SI_STATUS) & ENDPOINT_SI_ERROR;
    if (bytes > ACCU_refresh_field_code_BYTES || !(p->sp_status & SP_STATUS_HALTED) ||
        !accu_guard_rcp_origin(&p->origin) || (*ri & ~RI_BANK) != PAIR_REFRESH ||
        (*word(ENDPOINT_SI_STATUS) & (ENDPOINT_SI_BUSY | ENDPOINT_SI_IRQ)) ||
        (p->pending & ENDPOINT_MI_SI) || (word(ENDPOINT_PIF - 4)[15] & 255) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        endpoint_finish(result);
        return;
    }
    for (unsigned i = 0; i < 16; ++i)
        p->saved_pif[i] = word(ENDPOINT_PIF - 4)[i];
    p->si_mask = *word(ENDPOINT_MI_MASK);
    data_cache_hit_writeback_invalidate((void *)((RAM & 0x9fffffffu) - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PEER & 0x9fffffffu) - 16), 64);
    for (unsigned i = 0; i < 3; ++i) {
        p->saved_dmem[i] = (word(DMEM) - 1)[i];
        p->saved_ram[i] = (word(RAM) - 1)[i];
    }
    accu_probe_save_video();
    accu_on_cleanup(endpoint_restore);
    accu_after_cleanup(endpoint_finish);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    *word(ENDPOINT_MI_MASK) = 4;
    p->pending = *mi_pending;
    (word(DMEM) - 1)[0] = (word(RAM) - 1)[0] = initial_word(1);
    (word(DMEM) + 1)[0] = (word(RAM) + 1)[0] = initial_word(3);
    *word(RAM + 16) = RAM_SEED;
    *word(PEER) = PEER_SEED;
    for (unsigned i = 0; i < E_ROUTES; ++i)
        for (unsigned j = 0; j < sizeof endpoint_gaps; ++j)
            for (unsigned k = 0; k < E_MODES; ++k)
                for (unsigned l = 0; l < E_CUTS; ++l) {
                    const unsigned route = ordered(i, E_ROUTES, reverse);
                    const unsigned g = ordered(j, sizeof endpoint_gaps, reverse);
                    const unsigned mode = ordered(k, E_MODES, reverse);
                    const unsigned cut = ordered(l, E_CUTS, reverse);
                    bool installed = false;
                    for (unsigned t = 0; t < E_PORTS; ++t) {
                        const unsigned port = ordered(t, E_PORTS, reverse);
                        if (!endpoint_select(route, g, mode, cut, port))
                            continue;
                        if (!installed) {
                            endpoint_install(route, endpoint_gaps[g], g == sizeof endpoint_gaps - 1, mode, cut, bytes);
                            installed = true;
                        }
                        for (unsigned phase = 0; phase < PHASES; ++phase)
                            endpoint_visit(p, route, g, mode, cut, port, ordered(phase, PHASES, reverse));
                    }
                }
}
