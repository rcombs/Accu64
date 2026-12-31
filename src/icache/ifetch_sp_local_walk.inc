#include "ifetch_sp_local_walk_layout.h"

enum {
    SLW_DMEM_ID = 4084, SLW_IMEM_ID = 4085, SLW_MAGIC = 0x534c5731, /* SLW1 */
    SLW_PHASES_COMPACT = 3,
    SLW_LOAD = 1, SLW_STORE = 2, SLW_ARMS = 4, SLW_GEOMETRIES = 4, SLW_LENGTHS = 3,
    SLW_ROWS = SCR_PHASES * SLW_GEOMETRIES * SLW_ARMS * SLW_LENGTHS,
    SLW_MAX_TRIPS = 4,
    SLW_TIMING = CBI_BAD_TIMING,
};

struct slw_row {
    struct dcc_row run;
    uint32_t geometry, pointer, clocks;
    uint32_t dest[SLW_MAX_TRIPS + 2];
};
struct slw_packet {
    struct spa_header header;
    uint32_t id, pc, origin, count, expected, stride, ri;
    struct slw_row rows[SLW_ROWS];
};

#define SLW_PACKET (*(struct slw_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t slw_images[], slw_shams[];
static struct refresh_vi_horizontal slw_horizontal;

_Static_assert(sizeof SLW_PACKET <= ACCU_probe_packet_BYTES && offsetof(struct slw_packet, rows) == 92 &&
               sizeof(struct slw_row) == 216 && SLW_IMAGE_BYTES <= DCC_CONFIG_OFF &&
               DCC_SOURCE + 4 * SLW_MAX_TRIPS < SCR_DMEM &&
               SCR_DMEM + DCC_CONFIG_OFF + 4 < DCC_DEST - 4 &&
               SCR_IMEM + SLW_IMAGE_BYTES <= 0xa4002000u, "Local walk code, payload and packet layout");

static struct slw_row slw_visit(unsigned index)
{
    struct slw_row r = {0};
    r.run.arm = index % SLW_ARMS;
    index /= SLW_ARMS;
    r.run.count = 1u << (index % SLW_LENGTHS);
    index /= SLW_LENGTHS;
    r.geometry = index % SLW_GEOMETRIES;
    r.run.phase = index / SLW_GEOMETRIES;
    r.run.age = SCR_AGE;
    r.run.source = DCC_SOURCE;
    return r;
}

static void slw_check_payload(struct slw_row *row)
{
    struct dcc_row *const r = &row->run;
    if (row->pointer != DCC_SOURCE + 4 * r->count || r->value != r->expected)
        r->flags |= DCC_DATA;
    for (int i = -1; i <= SLW_MAX_TRIPS; ++i) {
        uint32_t expected = DCC_GUARD ^ (uint32_t)i;
        if (i >= 0 && (unsigned)i < r->count && (r->arm & SLW_STORE))
            expected = DCC_SOURCE + 4 * (i + 1);
        if (row->dest[i + 1] != expected)
            r->flags |= DCC_DATA;
    }
}

static unsigned slw_step(const struct slw_row *row)
{
    const bool load = row->run.arm & SLW_LOAD;
    const bool store = row->run.arm & SLW_STORE;
    const bool delay_slot = !(row->geometry & 1);
    /* A taken branch brings the LW immediately after the delay-slot SW.
       The hardware excess requires both data transactions. The first
       trip and the pre-branch store have no such recurring excess. */
    return 150 + 30 * (row->geometry / 2) + 27 * load + 3 * store + 3 * (delay_slot && load && store);
}

static void slw_grade_visit(struct slw_row *row)
{
    static const uint8_t bias[] = {0, 2, 1};
    static const uint8_t entry[] = {253, 254, 253, 253, 254, 254};
    struct dcc_row *const r = &row->run;
    const bool load = r->arm & SLW_LOAD;
    const bool store = r->arm & SLW_STORE;
    const unsigned clocks = 869 + bias[r->phase % 3] + 27 * load + 3 * store +
                            (r->count - 1) * slw_step(row);
    const unsigned close_half = r->close[1] - r->close[0] - 1;
    /* The held terminal and drain stamps have Count precision. For the
       six-slot delay-store arm, a low-half close encodes a 29-Count
       drain interval. The other qualified apertures encode 30. */
    const unsigned drain = 30 - (row->geometry == 2 && store && !close_half);
    const unsigned returned = 17 - close_half;
    bool ok = accu_timing_in_range(row->clocks, clocks, clocks);
    ok &= accu_timing_in_range(2 * (r->entry - r->open[2]), 2 * entry[r->phase], 2 * entry[r->phase]);
    ok &= accu_timing_in_range(2 * (r->drain - r->terminal), 2 * drain, 2 * drain);
    ok &= accu_timing_in_range(2 * (r->close[0] - r->drain), 2 * returned, 2 * returned);
    if (!ok)
        r->flags |= SLW_TIMING;
}

static struct slw_row *slw_at(struct slw_packet *p, unsigned index)
{
    return &p->rows[p->header.profile == ACCU_RECIPROCAL_REVERSE ? p->expected - 1 - index : index];
}

static void slw_grade(struct slw_packet *p)
{
    for (unsigned index = 0; index < p->count; ++index) {
        struct slw_row *const row = slw_at(p, index);
        slw_grade_visit(row);
        if (row->run.count > 1) {
            const struct slw_row *const prior = slw_at(p, index - SLW_ARMS);
            const unsigned step = (row->run.count - prior->run.count) * slw_step(row);
            if (!accu_timing_in_range((int32_t)row->clocks - (int32_t)prior->clocks, step, step))
                row->run.flags |= SLW_TIMING;
        }
        p->header.flags |= row->run.flags;
    }
}

static void slw_measure(const struct slw_packet *p, struct slw_row *row)
{
    struct dcc_row *const r = &row->run;
    uint32_t image[SLW_IMAGE_BYTES / 4];
    memcpy(image, slw_images + row->geometry * (SLW_IMAGE_BYTES / 4), sizeof image);
    if (!(r->arm & SLW_LOAD))
        image[SLW_LOAD_OFF / 4] = slw_shams[0];
    if (!(r->arm & SLW_STORE)) {
        const unsigned store = 2 + (row->geometry / 2) + ((row->geometry & 1) ? 0 : 2);
        image[SLW_LOAD_OFF / 4 + store] = slw_shams[1];
    }
    volatile uint32_t *const code = (void *)(uintptr_t)p->pc;
    for (unsigned i = 0; i < sizeof image / sizeof *image; ++i)
        code[i] = image[i];
    dcc_code[DCC_CONFIG_OFF / 4] = DCC_SOURCE + 4 * r->count;
    for (int i = -1; i <= SLW_MAX_TRIPS; ++i) {
        dcc_source[i] = scs_word(i + 1);
        dcc_dest[i] = DCC_GUARD ^ (uint32_t)i;
    }
    SCR_LIVE.sample.done = 0;
    __asm__ volatile("sync" ::: "memory");

    r->sp[0] = *cbi_sp_status;
    r->pi[0] = *PI_STATUS;
    r->mi[0] = refresh_read(0xa4300008u);
    r->cause[0] = C0_CAUSE();
    if (!cbi_halted(r->sp[0]) || (r->pi[0] & 15) || accu_refresh_devices_busy()) {
        r->flags = DCC_IDLE;
        return;
    }
    if (!strobe_edge(&r->bank[0], true) || !strobe_edge(&r->bank[1], false) || !strobe_edge(&r->bank[2], false)) {
        r->flags = DCC_BANK;
        return;
    }

    /* The shared runner warms its own code before it acquires the
       rising BANK and phase gates. All time taps stay in registers
       through the final SYNC and the cached closing triplet. */
    scs_launch(p->pc, p->origin, r->phase);
    const bool held = strobe_edge(&r->bank[4], false);
    const struct scr_sample *const s = &SCR_LIVE.sample;
    memcpy(r->open, s->open, sizeof r->open);
    memcpy(r->close, s->close, sizeof r->close);
    r->entry = s->late;
    r->terminal = s->gpr;
    r->drain = s->seed;
    r->value = s->early;
    r->expected = r->arm & SLW_LOAD ? scs_word(r->count) : SCR_TAG;
    row->pointer = SCR_LIVE.early_copy;
    r->sp[1] = *cbi_sp_status;
    r->pi[1] = *PI_STATUS;
    r->mi[1] = refresh_read(0xa4300008u);
    r->cause[1] = C0_CAUSE();
    r->ri[0] = s->ri[0];
    r->ri[1] = s->ri[1];
    r->bank[3] = (struct strobe_edge){s->edge[0], s->edge[1], s->ri[0]};
    if (r->sp[0] != r->sp[1] || r->pi[0] != r->pi[1] || s->vi || accu_refresh_devices_busy() ||
        ((r->mi[0] ^ r->mi[1]) & ~8u) || ((r->cause[0] ^ r->cause[1]) & ~0x400u) ||
        ((r->ri[1] ^ p->ri) & ~RI_BANK))
        r->flags |= DCC_IDLE;
    if (!held || !dcc_bank_fit(r, p->ri) ||
        r->close[2] - r->bank[3].lo + 1 >= (unsigned)(r->period[0] / STROBE_Q))
        r->flags |= DCC_BANK;

    const uint32_t age = r->open[2] - r->bank[3].hi;
    if (!s->done || s->marker != p->pc || s->prime != SCR_PRIME_WORD ||
        !dcc_elapsed(r, &row->clocks) || age - SCR_AGE > 63 ||
        2 * ((r->open[2] - p->origin) % 3) + (r->open[1] - r->open[0] - 1) != r->phase ||
        r->entry - r->open[2] >= r->terminal - r->open[2] ||
        r->terminal - r->open[2] >= r->drain - r->open[2] ||
        r->drain - r->open[2] >= r->close[0] - r->open[2])
        r->flags |= DCC_TIMELINE;
    for (int i = -1; i <= SLW_MAX_TRIPS; ++i) {
        row->dest[i + 1] = dcc_dest[i];
        if (dcc_source[i] != scs_word(i + 1))
            r->flags |= DCC_DATA;
    }
    slw_check_payload(row);
    for (unsigned i = 0; i < sizeof image / sizeof *image; ++i)
        if (code[i] != image[i])
            r->flags |= DCC_DATA;
    if (dcc_code[DCC_CONFIG_OFF / 4] != DCC_SOURCE + 4 * r->count)
        r->flags |= DCC_DATA;
}

static void slw_cleanup(void)
{
    refresh_vi_restore_horizontal(&slw_horizontal);
    accu_probe_restore_rdp_sp_video();
}

static void slw_capture(struct accu_result *result)
{
    struct slw_packet *const p = &SLW_PACKET;
    if (p->count != p->expected)
        p->header.flags |= DCC_SETUP;
    spa_finish(&p->header, result);
    accu_probe_capture(p->id, p, offsetof(struct slw_packet, rows) + p->count * sizeof *p->rows);
}

static void slw_test(struct accu_result *result, unsigned id, unsigned pc)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct slw_packet *const p = &SLW_PACKET;
    const unsigned profile = accu_test_argument();
    const bool expanded = profile == ACCU_RECIPROCAL_FORWARD || profile == ACCU_RECIPROCAL_REVERSE;
    memset(p, 0, offsetof(struct slw_packet, rows));
    p->header = (struct spa_header){.magic = SLW_MAGIC, .version = 1, .profile = profile, .groups = 1,
                                  .elapsed = TICKS_READ()};
    p->id = id;
    p->pc = pc;
    p->expected = expanded ? SLW_ROWS : SLW_ROWS / SCR_PHASES * SLW_PHASES_COMPACT;
    p->stride = sizeof *p->rows;
    spa_snapshot(&p->header, 0);
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_after_cleanup(slw_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin)) {
        p->header.flags |= DCC_SETUP;
        return;
    }
    refresh_vi_match_ntsc(&slw_horizontal, DCC_TOTAL);
    accu_on_cleanup(slw_cleanup);
    const uint32_t settle = TICKS_READ();
    while (TICKS_READ() - settle < TICKS_FROM_US(400)) {}
    p->ri = refresh_read(0xa4700010u);
    if (refresh_read(0xa440001cu) != DCC_TOTAL || refresh_read(0xa4400020u) != (DCC_TOTAL << 16 | DCC_TOTAL) ||
        refresh_read(0xa4400000u) || refresh_read(0xa4400024u) || refresh_read(0xa4400028u) != 0x03ff0000u ||
        !(p->ri & RI_ENABLE)) {
        p->header.flags |= DCC_SETUP;
        return;
    }
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    const uintptr_t taps = SCR_RUNNER + 4 * (scr_ledger_capture - scr_runner);
    accu_install_code((void *)taps, dcc_taps, 8);
    refresh_write(SCR_PRIME | 0x20000000u, SCR_PRIME_WORD);

    for (unsigned i = 0; i < p->expected; ++i) {
        struct slw_row *const row = &p->rows[p->count++];
        *row = slw_visit(profile == ACCU_RECIPROCAL_REVERSE ? p->expected - 1 - i : i);
        slw_measure(p, row);
        p->header.flags |= row->run.flags;
    }
    if (!p->header.flags)
        slw_grade(p);
}

static void slw_dmem(struct accu_result *result) { slw_test(result, SLW_DMEM_ID, SCR_DMEM); }
static void slw_imem(struct accu_result *result) { slw_test(result, SLW_IMEM_ID, SCR_IMEM); }
