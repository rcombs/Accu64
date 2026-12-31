#include "ifetch_sp_dma_port_layout.h"

enum {
    SDP_FORWARD = 0x18a, SDP_REVERSE,
    SDP_MAGIC = 0x53444631, /* SDF1 */
    SDP_SHORT = 320, SDP_LONG = 1536, SDP_LOCAL = 0x100,
    SDP_MAIN_CODES = 6, SDP_DELAY_CODES = 3, SDP_TRANSFERS = 8, SDP_AGES = 3,
    SDP_GROUP = SDP_TRANSFERS * SCR_PHASES * 2,
    SDP_DELAY_BASE = SDP_MAIN_CODES * SDP_AGES * SDP_GROUP,
    SDP_ROWS = SDP_DELAY_BASE + SDP_DELAY_CODES * SDP_GROUP,
    ACCU_sdp_ram_OFFSET = 0x59000 - 4, ACCU_sdp_ram_BYTES = SDP_LONG + 8,
};
enum { SDP_DMEM_SHORT, SDP_DMEM_LONG, SDP_IMEM_SHORT, SDP_IMEM_LONG, SDP_HOT, SDP_LW };
enum { SDP_MEM, SDP_DRAM, SDP_RD, SDP_WR, SDP_STATUS, SDP_FULL, SDP_BUSY_REG };
static const unsigned sdp_lead[SDP_AGES] = {0, 96, 432};
static volatile uint32_t *const sdp_sp = (void *)0xa4040000;
static volatile uint32_t *const sdp_ram = (void *)(0xa0000000 | ((ACCU_SCRATCH_BASE + ACCU_sdp_ram_OFFSET) & 0x1fffffff));
static volatile uint32_t *const sdp_local_load = (void *)(0xa4000000 + SDP_LOCAL_LOAD - 4);
extern const uint32_t sdp_runner[], sdp_body[], sdp_tail[], sdp_load[];

struct sdp_case { unsigned code, age, phase, bytes; bool delay, out, bank, armed; };
struct sdp_sample {
    uint32_t anchor[3], open[3], close[3], edge[2], ri, offer_after, first;
    uint32_t busy[3], word, tag, done;
};
struct sdp_live {
    struct sdp_sample sample;
    uint32_t command, value, lead, delay;
    uint64_t saved[8];
};
struct sdp_row {
    uint32_t cell, flags, clocks;
    struct sdp_sample s;
    uint32_t local, dram, len, end_ri, end_status;
    uint32_t initial[2];
};
struct sdp_packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin;
    uint32_t ram, initial_ri, initial_sp, restored, video[2][14], status[2], saved;
    struct sdp_row rows[SDP_ROWS];
    uint32_t backup[(SDP_LONG + 8) / 4];
};

#define SDP_LIVE (*(struct sdp_live *)(SCR_RUNNER + SDP_RUN_BYTES))
#define SDP_PACKET (*(struct sdp_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct sdp_packet, rows) == 172 && sizeof(struct sdp_row) == 120 &&
               sizeof SDP_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct sdp_sample) == SDP_COMMAND &&
               offsetof(struct sdp_live, saved) == SDP_SAVED &&
               SCR_RUNNER + SDP_RUN_BYTES + sizeof SDP_LIVE <= SCR_BODY, "SDF1 packet and warm caller storage");
ACCU_SCRATCH_CHECK(sdp_ram, SDP_LONG + 8, 4);
ACCU_SCRATCH_BEFORE(sdp_ram, probe_packet);
_Static_assert(SDP_LOCAL + SDP_LONG + 4 < (SCR_DMEM & 0xfff) &&
               (SCR_DMEM & 0xfff) + SCR_BODY_BYTES < SDP_LOCAL_LOAD - 4 &&
               (ACCU_sdp_ram_OFFSET + 4) % 0x800 == 0 && SDP_LONG <= 0x800,
               "SDF1 disjoint guarded DMA aperture and code in both SP banks");

static struct sdp_case sdp_case(unsigned cell)
{
    struct sdp_case c = {.delay = cell >= SDP_DELAY_BASE};
    if (c.delay)
        cell -= SDP_DELAY_BASE;
    c.armed = cell % 2;
    cell /= 2;
    c.phase = cell % SCR_PHASES;
    cell /= SCR_PHASES;
    c.bytes = (cell & 1) ? SDP_LONG : SDP_SHORT;
    c.out = (cell >> 1) & 1;
    c.bank = (cell >> 2) & 1;
    cell /= SDP_TRANSFERS;
    if (c.delay) {
        const uint8_t delay_codes[] = {SDP_DMEM_SHORT, SDP_IMEM_SHORT, SDP_HOT};
        c.code = delay_codes[cell];
    } else {
        c.age = cell % SDP_AGES;
        c.code = cell / SDP_AGES;
    }
    return c;
}

static uint32_t sdp_word(unsigned index, bool local)
{
    return (local ? 0x42bb5731u : 0x93d5ca68u) ^ (0x018711b5u * index);
}

static bool sdp_drain(void)
{
    const uint32_t start = TICKS_READ();
    while (sdp_sp[SDP_BUSY_REG] | sdp_sp[SDP_FULL])
        if (TICKS_READ() - start > TICKS_FROM_MS(4))
            return false;
    return true;
}

static bool sdp_busy_expected(struct sdp_case c)
{
    return c.armed && c.code == SDP_HOT && (c.age == 0 || (c.age == 1 && c.bytes == SDP_LONG));
}

static void sdp_grade(struct accu_result *result, const struct sdp_row *r, struct sdp_case c)
{
    /* Idle timings repeat on the three CPU/RCP phases. The other three
       visits keep that phase and reverse the Count half. */
    const unsigned phase = c.phase % 3;
    const bool fetch = c.code < SDP_HOT;
    const bool long_dma = c.bytes == SDP_LONG;
    const unsigned extra_code = c.code == SDP_DMEM_LONG || c.code == SDP_IMEM_LONG ? 16 * 30 : 0;
    const uint16_t fetch_idle[2][3] = {{304, 303, 305}, {308, 307, 306}};
    unsigned clocks = fetch ? fetch_idle[c.delay][phase] + extra_code :
                      c.code == SDP_LW ? 43 + (phase == 2) : 15;
    unsigned first_tail = c.delay ? 214 : 215;
    const bool overlap = c.armed && (c.age == 0 || (c.age == 1 && long_dma));
    if (overlap && c.code != SDP_HOT) {
        /* Measured at the zero-lead opening, by direction and length.
           The middle lead consumes exactly 288 CPU clocks of the hold. */
        const uint16_t fetch_wait[2][2] = {{84, 351}, {63, 318}};
        const uint16_t delay_wait[2][2] = {{93, 363}, {75, 330}};
        const uint16_t load_wait[2][2] = {{81, 349}, {61, 316}};
        if (c.delay) {
            clocks += delay_wait[c.out][long_dma];
            first_tail += c.out || long_dma;
        } else {
            const unsigned wait = fetch ? fetch_wait[c.out][long_dma] : load_wait[c.out][long_dma];
            const unsigned bias = phase == 1 && (c.out || long_dma) ? (fetch ? 3 : 1) : 0;
            clocks += wait + bias - (c.age == 1 ? 288 : 0);
        }
    }

    const struct sdp_sample *const s = &r->s;
    const unsigned half = s->open[1] - s->open[0] - 1;
    const unsigned first_cycles = fetch ? clocks - extra_code - first_tail : 3;
    const unsigned first = (first_cycles + half) / 2;
    const unsigned opening = ((c.delay ? 11 : 15) + 3 * sdp_lead[c.age] + 1 - half) / 2;
    /* Keep the result in CPU clocks. The single Count taps still have
       only two-clock resolution, with the opening half pinned above. */
    accu_timing_check(result, 2 * (s->open[2] - s->anchor[2]), 2 * opening, 2 * opening);
    accu_timing_check(result, r->clocks, clocks, clocks);
    accu_timing_check(result, 2 * (s->first - s->open[2]), 2 * first, 2 * first);
}

static void sdp_restore(void)
{
    struct sdp_packet *const p = &SDP_PACKET;
    if (!sdp_drain()) {
        p->restored |= SCR_BAD_RESTORE;
    } else {
        for (unsigned i = 0; i < sizeof p->backup / 4; ++i)
            sdp_ram[i] = p->backup[i];
        owner_fence();
        for (unsigned i = 0; i < sizeof p->backup / 4; ++i)
            if (sdp_ram[i] != p->backup[i])
                p->restored |= SCR_BAD_RESTORE;
    }
    accu_probe_restore_rdp_sp_video();
}

static void sdp_capture(struct accu_result *result)
{
    struct sdp_packet *const p = &SDP_PACKET;
    p->status[1] = C0_STATUS();
    for (unsigned i = 0; i < 14; ++i) {
        p->video[1][i] = vi[i];
        if (p->saved && i != 4 && p->video[1][i] != p->video[0][i])
            p->restored |= SCR_BAD_RESTORE;
    }
    if (p->count != p->expected || p->status[0] != p->status[1])
        p->restored |= SCR_BAD_RESTORE;
    p->flags |= p->restored;
    for (unsigned i = 0; !p->flags && i < p->count; ++i)
        if (p->rows[i].s.busy[1] != sdp_busy_expected(sdp_case(p->rows[i].cell)))
            p->flags |= SCR_BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            for (unsigned i = 0; i < p->count; ++i)
                sdp_grade(result, &p->rows[i], sdp_case(p->rows[i].cell));
    }
    const unsigned bytes = offsetof(struct sdp_packet, rows) + p->count * p->stride;
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(PROBE_ID, p, bytes);
}

static unsigned sdp_taps(const struct sdp_packet *p, struct sdp_row *r, struct sdp_case c)
{
    const struct sdp_sample *const s = &r->s;
    unsigned flags = 0;
    if (!s->done || s->edge[1] - s->edge[0] > 96 || s->anchor[2] - s->edge[1] < SCR_AGE ||
        s->busy[2] - s->edge[0] > 1850 ||
        (s->ri & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) || s->ri != r->end_ri ||
        ((s->ri ^ p->initial_ri) & ~RI_BANK))
        flags |= SCR_BAD_EDGE;
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    const unsigned half = s->anchor[1] - s->anchor[0] - 1;
    if (half > 1 || s->anchor[2] - s->anchor[0] != 4 ||
        2 * ((s->anchor[2] - p->origin) % 3) + half != c.phase ||
        !accu_count_phase_cycles(stamps, &r->clocks))
        flags |= SCR_BAD_PHASE;
    const uint32_t start = s->anchor[2];
    if (s->close[0] - start <= s->first - start || s->first - start <= s->open[2] - start ||
        s->busy[0] - start <= s->close[2] - start || s->busy[2] - start <= s->busy[0] - start ||
        (!c.delay && s->offer_after - start >= s->open[0] - start) || s->busy[1] > 1 ||
        ((!c.armed || c.age == SDP_AGES - 1) && s->busy[1]))
        flags |= SCR_BAD_SETUP;
    if (s->word != SDP_MARKER || s->tag != SDP_LINK_TAG)
        flags |= SCR_BAD_WORD;
    return flags;
}

static void sdp_visit(struct sdp_packet *p, struct sdp_row *r, struct sdp_case c)
{
    const unsigned local = SDP_LOCAL + 0x1000 * c.bank;
    volatile uint32_t *const local_guard = (void *)(0xa4000000 + local - 4);
    const uintptr_t entry = c.code < SDP_IMEM_SHORT ? SCR_DMEM : c.code < SDP_HOT ? SCR_IMEM : SCR_BODY;
    volatile uint32_t *const code = UncachedAddr((void *)entry);
    const unsigned length = c.code == SDP_DMEM_LONG || c.code == SDP_IMEM_LONG ? 24 : 8;
    uint32_t image[SCR_BODY_BYTES / 4] = {0};
    memcpy(image, sdp_body, length * 4);
    memcpy(image + length, sdp_tail, 8);
    if (c.code == SDP_LW)
        memcpy(image + 1, sdp_load, 12);
    if (c.code >= SDP_HOT)
        accu_install_code((void *)entry, image, sizeof image);
    else
        for (unsigned i = 0; i < sizeof image / 4; ++i)
            code[i] = image[i];
    for (unsigned i = 0; i < (SDP_LONG + 8) / 4; ++i) {
        sdp_ram[i] = sdp_word(i, false);
        local_guard[i] = sdp_word(i, true);
    }
    sdp_local_load[0] = SDP_LINK_TAG;
    sdp_local_load[1] = SDP_MARKER;
    sdp_local_load[2] = ~SDP_LINK_TAG;
    owner_fence();

    /* Address writes stage the next descriptor. Public cursors stay
       on the previous descriptor until a real length write. */
    r->initial[0] = sdp_sp[SDP_MEM];
    r->initial[1] = sdp_sp[SDP_DRAM];
    sdp_sp[SDP_MEM] = local;
    sdp_sp[SDP_DRAM] = p->ram;
    SDP_LIVE = (struct sdp_live){
        .command = 0xa4040000 + 4 * (c.armed ? (c.out ? SDP_WR : SDP_RD) : SDP_MEM),
        .value = c.armed ? c.bytes - 1 : local,
        .lead = sdp_lead[c.age], .delay = c.delay,
    };
    owner_fence();
    ((void (*)(struct sdp_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SDP_LIVE, entry, p->origin, c.phase);
    r->s = SDP_LIVE.sample;
    if (!sdp_drain()) {
        r->flags |= SCR_BAD_SETUP;
        return;
    }
    r->end_ri = *ri;
    r->end_status = sdp_sp[SDP_STATUS];
    r->local = sdp_sp[SDP_MEM];
    r->dram = sdp_sp[SDP_DRAM];
    r->len = sdp_sp[c.out ? SDP_WR : SDP_RD];
    r->flags |= sdp_taps(p, r, c);
    const unsigned moved = c.armed ? c.bytes : 0;
    if (r->local != (c.armed ? local + moved : r->initial[0]) ||
        r->dram != (c.armed ? p->ram + moved : r->initial[1]) ||
        !cbi_halted(r->end_status) || r->end_status != p->initial_sp ||
        accu_refresh_devices_busy() || vi[0] || vi[9])
        r->flags |= SCR_BAD_SETUP;
    for (unsigned i = 0; i < (SDP_LONG + 8) / 4; ++i) {
        const bool transferred = i > 0 && i <= moved / 4;
        if (sdp_ram[i] != sdp_word(i, transferred && c.out) ||
            local_guard[i] != sdp_word(i, !transferred || c.out))
            r->flags |= SCR_BAD_WORD;
    }
    for (unsigned i = 0; i < sizeof image / 4; ++i)
        if (code[i] != image[i])
            r->flags |= SCR_BAD_CODE;
    if (sdp_local_load[0] != SDP_LINK_TAG || sdp_local_load[1] != SDP_MARKER ||
        sdp_local_load[2] != (uint32_t)~SDP_LINK_TAG)
        r->flags |= SCR_BAD_WORD;
}

static void sdp_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct sdp_packet *const p = &SDP_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SDP_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof p->rows[0];
    p->expected = SDP_ROWS;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    p->status[0] = C0_STATUS();
    for (unsigned i = 0; i < 14; ++i)
        p->video[0][i] = vi[i];
    p->saved = true;
    p->ram = PhysicalAddr(sdp_ram + 1);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)sdp_ram), sizeof p->backup);
    for (unsigned i = 0; i < sizeof p->backup / 4; ++i)
        p->backup[i] = sdp_ram[i];
    accu_on_cleanup(sdp_restore);
    accu_after_cleanup(sdp_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= SCR_BAD_SETUP;
        return;
    }
    p->initial_sp = sdp_sp[SDP_STATUS];
    p->initial_ri = *ri;
    accu_install_code((void *)SCR_RUNNER, sdp_runner, SDP_RUN_BYTES);
    for (unsigned i = 0; i < p->expected; ++i) {
        struct sdp_row *const r = &p->rows[p->count++];
        r->cell = profile == SDP_FORWARD ? i : p->expected - 1 - i;
        sdp_visit(p, r, sdp_case(r->cell));
        p->flags |= r->flags;
        if (r->flags)
            break;
    }
}
