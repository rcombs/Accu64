#define SLI_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.999.zz_sp_immediate")))

enum {
    SLI_ID = 4086, SLI_MAGIC = 0x534c4931, /* SLI1 */
    SLI_TRIPS = 8, SLI_TRIP_CHOICES = 4, SLI_COMPACT_TRIPS = 3,
    SLI_TAP_CHOICES = 2, SLI_SLOT_CHOICES = 2, SLI_LOAD_CHOICES = 2,
    SLI_COMPACT_PHASES = 2,
    SLI_TIMING = CBI_BAD_TIMING,
};
enum { SLI_REGISTER, SLI_INDEPENDENT, SLI_DEPENDENT, SLI_STORES };
enum {
    SLI_GEOMETRIES = SLI_TAP_CHOICES * SLI_SLOT_CHOICES * SLI_LOAD_CHOICES * SLI_STORES,
    SLI_FULL = SCR_PHASES * SLI_TRIP_CHOICES * SLI_GEOMETRIES,
    SLI_COMPACT = SLI_COMPACT_PHASES * SLI_COMPACT_TRIPS * SLI_GEOMETRIES,
};

struct sli_row {
    struct dcc_row run;
    uint32_t separation, tap_lead, load, source_end, dest_end, clocks;
    uint32_t dest[SLI_TRIPS + 2];
};
struct sli_packet {
    struct spa_header header;
    uint32_t id, pc, origin, count, expected, stride, ri;
    struct sli_row rows[SLI_FULL];
};
#define SLI_PACKET (*(struct sli_packet *)ACCU_SCRATCH(probe_packet))
#define SLI_VIDEO ((struct refresh_vi_horizontal *)(&SLI_PACKET + 1))
extern const uint32_t sli_runner_ops[], scr_close_first[], scr_close_first_spill[], scr_marker_spill[];

_Static_assert(sizeof SLI_PACKET + sizeof *SLI_VIDEO <= ACCU_probe_packet_BYTES &&
               offsetof(struct sli_packet, rows) == 92 &&
               sizeof(struct sli_row) == 244 && DCC_SOURCE + 4 * SLI_TRIPS < SCR_DMEM &&
               SCR_DMEM + DCC_CONFIG_OFF + 12 <= DCC_DEST - 4 &&
               DCC_DEST + 4 * SLI_TRIPS < 0xa4001000u,
               "SLI1 packet and fixed SP workspace");

static struct sli_row sli_visit(unsigned index, bool compact)
{
    struct sli_row row = {0};
    row.run.arm = index % SLI_STORES;
    index /= SLI_STORES;
    row.load = index % SLI_LOAD_CHOICES;
    index /= SLI_LOAD_CHOICES;
    row.separation = index % SLI_SLOT_CHOICES;
    index /= SLI_SLOT_CHOICES;
    row.tap_lead = 2 * (index % SLI_TAP_CHOICES);
    index /= SLI_TAP_CHOICES;
    const unsigned trip_index = index % (compact ? SLI_COMPACT_TRIPS : SLI_TRIP_CHOICES);
    row.run.count = 1u << trip_index;
    row.run.phase = compact ? 3 * (index / SLI_COMPACT_TRIPS) : index / SLI_TRIP_CHOICES;
    row.run.age = SCR_AGE;
    row.run.source = DCC_SOURCE;
    return row;
}

static void sli_check_payload(struct sli_row *row)
{
    struct dcc_row *const r = &row->run;
    if (row->source_end != DCC_SOURCE + 4 * r->count ||
        row->dest_end != DCC_DEST + 4 * r->count || r->value != r->expected)
        r->flags |= DCC_DATA;
    for (int i = -1; i <= SLI_TRIPS; ++i) {
        uint32_t want = DCC_GUARD ^ (uint32_t)i;
        if (i >= 0 && (unsigned)i < r->count && r->arm != SLI_REGISTER)
            want = r->arm == SLI_INDEPENDENT ? 0 : row->load ? scs_word(i + 1) : SCR_TAG;
        if (row->dest[i + 1] != want)
            r->flags |= DCC_DATA;
    }
}

static SLI_CODE void sli_grade_visit(struct sli_row *row)
{
    static const unsigned bias[] = {0, 2, 1};
    static const unsigned entry_at_phase[] = {310, 311, 310, 310, 311, 311};
    struct dcc_row *const r = &row->run;
    /* DCC2's 150-clock register slope gains 27 for each SP data LW
       and 3 for each SW. Both store slots and operand choices share
       the same exact slope, including the first trip. */
    const unsigned per_trip = 150 + 27 * row->load + 3 * (r->arm != SLI_REGISTER);
    const unsigned clocks = 713 + bias[r->phase % 3] + per_trip * r->count;
    const unsigned open_half = r->phase & 1;
    const unsigned close_half = (open_half + clocks) & 1;
    const unsigned entry = entry_at_phase[r->phase] - 15 * row->tap_lead;
    const unsigned drain = 30;
    const unsigned returned = 2 - close_half;
    /* The endpoints have known halves. The singleton interior stamps
       are graded in Count units, where the matching four intervals
       must tile the exact enclosing triplets. */
    const unsigned run = (clocks + open_half - close_half) / 2 - entry - drain - returned;
    if (row->clocks != clocks ||
        r->entry - r->open[2] != entry ||
        r->terminal - r->entry != run ||
        r->drain - r->terminal != drain ||
        r->close[0] - r->drain != returned)
        r->flags |= SLI_TIMING;
}

static SLI_CODE void sli_measure(const struct sli_packet *p, struct sli_row *row)
{
    struct dcc_row *const r = &row->run;
    uint32_t image[DCC_BODY_BYTES / 4];
    memcpy(image, dcc_five, sizeof image);
    const unsigned load_slot = dcc_five_lw - dcc_five;
    if (!row->load)
        image[load_slot] = dcc_shams[0];
    if (r->arm == SLI_REGISTER)
        image[load_slot + 1] = dcc_shams[1];
    if (r->arm == SLI_INDEPENDENT)
        image[load_slot + 1] = *dcc_independent_sw;
    if (row->separation) {
        const uint32_t store = image[load_slot + 1];
        image[load_slot + 1] = image[load_slot + 2];
        image[load_slot + 2] = store;
    }
    if (row->tap_lead) {
        image[load_slot - 1 - row->tap_lead] = image[load_slot - 1];
        image[load_slot - 1] = 0;
    }

    for (unsigned i = 0; i < sizeof image / sizeof *image; ++i)
        dcc_code[i] = image[i];
    volatile uint32_t *const config = dcc_code + DCC_CONFIG_OFF / 4;
    const uint32_t last = DCC_DEST + 4 * (r->count - 1);
    config[0] = DCC_SOURCE;
    config[1] = DCC_DEST;
    config[2] = last;
    for (int i = -1; i <= SLI_TRIPS; ++i) {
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

    scs_launch(SCR_DMEM, p->origin, r->phase);
    const bool held = strobe_edge(&r->bank[4], false);
    const struct scr_sample *const s = &SCR_LIVE.sample;
    memcpy(r->open, s->open, sizeof r->open);
    memcpy(r->close, s->close, sizeof r->close);
    r->entry = s->late;
    r->terminal = s->gpr;
    r->drain = s->seed;
    r->value = s->early;
    r->expected = row->load ? scs_word(r->count) : SCR_TAG;
    row->source_end = SCR_LIVE.early_copy;
    row->dest_end = s->marker;
    r->sp[1] = *cbi_sp_status;
    r->pi[1] = *PI_STATUS;
    r->mi[1] = refresh_read(0xa4300008u);
    r->cause[1] = C0_CAUSE();
    r->ri[0] = s->ri[0];
    r->ri[1] = s->ri[1];
    r->bank[3] = (struct strobe_edge){s->edge[0], s->edge[1], s->ri[0]};
    if (r->sp[0] != r->sp[1] || r->pi[0] != r->pi[1] || s->vi || accu_refresh_devices_busy() ||
        ((r->mi[0] ^ r->mi[1]) & ~8u) || ((r->cause[0] ^ r->cause[1]) & ~0x8400u) ||
        ((r->ri[1] ^ p->ri) & ~RI_BANK))
        r->flags |= DCC_IDLE;
    /* Compare ages so a warm dispatch can span the free-running Count wrap. */
    if (!held || !dcc_bank_fit(r, p->ri) ||
        r->close[2] - r->bank[3].lo + 1 >= (unsigned)(r->period[0] / STROBE_Q))
        r->flags |= DCC_BANK;

    const uint32_t age = r->open[2] - r->bank[3].hi;
    if (!s->done || s->prime != SCR_PRIME_WORD || !dcc_elapsed(r, &row->clocks) ||
        age - SCR_AGE > 63 ||
        2 * ((r->open[2] - p->origin) % 3) + r->open[1] - r->open[0] - 1 != r->phase ||
        r->entry - r->open[2] >= r->terminal - r->open[2] ||
        r->terminal - r->open[2] >= r->drain - r->open[2] ||
        r->drain - r->open[2] >= r->close[0] - r->open[2])
        r->flags |= DCC_TIMELINE;
    for (int i = -1; i <= SLI_TRIPS; ++i) {
        row->dest[i + 1] = dcc_dest[i];
        if (dcc_source[i] != scs_word(i + 1))
            r->flags |= DCC_DATA;
    }
    sli_check_payload(row);
    for (unsigned i = 0; i < sizeof image / sizeof *image; ++i)
        if (dcc_code[i] != image[i])
            r->flags |= DCC_DATA;
    if (config[0] != DCC_SOURCE || config[1] != DCC_DEST || config[2] != last)
        r->flags |= DCC_DATA;
}

static SLI_CODE void sli_restore(void)
{
    refresh_vi_restore_horizontal(SLI_VIDEO);
    accu_probe_restore_rdp_sp_video();
}

static SLI_CODE void sli_capture(struct accu_result *result)
{
    struct sli_packet *const p = &SLI_PACKET;
    if (p->count != p->expected)
        p->header.flags |= DCC_SETUP;
    spa_finish(&p->header, result);
    accu_probe_capture(SLI_ID, p, offsetof(struct sli_packet, rows) + p->count * sizeof *p->rows);
}

static SLI_CODE void sli_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct sli_packet *const p = &SLI_PACKET;
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == ACCU_RECIPROCAL_REVERSE;
    const bool compact = profile != ACCU_RECIPROCAL_FORWARD && !reverse;
    memset(p, 0, offsetof(struct sli_packet, rows));
    p->header = (struct spa_header){.magic = SLI_MAGIC, .version = 1, .profile = profile,
                                  .groups = 1, .elapsed = TICKS_READ()};
    p->id = SLI_ID;
    p->pc = SCR_DMEM;
    p->expected = compact ? SLI_COMPACT : SLI_FULL;
    p->stride = sizeof *p->rows;
    spa_snapshot(&p->header, 0);
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_after_cleanup(sli_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin)) {
        p->header.flags |= DCC_SETUP;
        return;
    }
    refresh_vi_match_ntsc(SLI_VIDEO, DCC_TOTAL);
    accu_on_cleanup(sli_restore);
    const uint32_t settle = TICKS_READ();
    while (TICKS_READ() - settle < TICKS_FROM_US(400)) {}
    p->ri = refresh_read(0xa4700010u);
    if (refresh_read(0xa440001cu) != DCC_TOTAL || refresh_read(0xa4400020u) != (DCC_TOTAL << 16 | DCC_TOTAL) ||
        refresh_read(0xa4400000u) || refresh_read(0xa4400024u) || refresh_read(0xa4400028u) != V_EMPTY ||
        !(p->ri & RI_ENABLE)) {
        p->header.flags |= DCC_SETUP;
        return;
    }

    /* Keep the measured SP epilogue byte-identical to DCC2. Change
       the closing Count destination and spill both pointers in the caller. */
    uint32_t caller[SCR_RUN_BYTES / 4];
    memcpy(caller, scr_runner, sizeof caller);
    const unsigned ledger = scr_ledger_capture - scr_runner;
    caller[scr_close_first - scr_runner] = sli_runner_ops[0];
    caller[scr_close_first_spill - scr_runner] = sli_runner_ops[1];
    caller[scr_marker_spill - scr_runner] = sli_runner_ops[2];
    caller[ledger] = dcc_taps[0];
    caller[ledger + 1] = dcc_taps[1];
    caller[ledger + 2] = sli_runner_ops[3];
    accu_install_code((void *)SCR_RUNNER, caller, sizeof caller);
    refresh_write(SCR_PRIME | 0x20000000u, SCR_PRIME_WORD);

    for (unsigned i = 0; i < p->expected; ++i) {
        struct sli_row *const row = &p->rows[p->count++];
        *row = sli_visit(reverse ? p->expected - 1 - i : i, compact);
        sli_measure(p, row);
        if (!row->run.flags)
            sli_grade_visit(row);
        p->header.flags |= row->run.flags;
    }
}
