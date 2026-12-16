#include "sp_row_width_layout.h"

#define RWS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.126.sp_row_width")))
#define RWS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.126.sp_row_width_c")))

enum { RWS_DRY, RWS_READ, RWS_WRITE };
enum {
    RWS_MAGIC = 0x52575331, /* RWS1 */
    RWP_MAGIC = 0x52575031, /* RWP1 */
    RFH_MAGIC = 0x52464831, /* RFH1 */
    RHR_MAGIC = 0x52485231, /* RHR1 */
    RFH_ROWS = 4, RFH_PAGE_TURN = 2048, RFH_SAME_XOR = 1024,
    RFH_OTHER_XOR = RFH_SAME_XOR | RFH_PAGE_TURN,
    RFH_BACKING_BYTES = 4096,
    RWS_PAGE = RWS_SOURCE & ~(RWS_STRIDE - 1), RWS_OFFSET = RWS_SOURCE - RWS_PAGE,
    RWS_PRIME_LOCAL = 0x300,
    RWP_BACKING_BYTES = RWS_ROWS * 2048,
};
static const struct { uint16_t bytes, direction; } rws_profiles[] RWS_DATA = {
    {320, RWS_DRY},
    {32, RWS_READ}, {64, RWS_READ}, {72, RWS_READ}, {80, RWS_READ}, {128, RWS_READ},
    {136, RWS_READ}, {200, RWS_READ}, {216, RWS_READ}, {232, RWS_READ}, {256, RWS_READ},
    {320, RWS_READ},
    {32, RWS_WRITE}, {80, RWS_WRITE}, {272, RWS_WRITE}, {544, RWS_WRITE},
};
/* All sequences retain the same offer and inter-descriptor instruction slots. */
struct rws_sequence { uint32_t start; int16_t step; uint16_t toggle; };
static const struct rws_sequence rwp_sequences[] RWS_DATA = {
    {RWS_SOURCE, 1024, 0},
    {RWS_SOURCE + 1024, 1024, 0},
    {RWS_SOURCE, 2048, 0},
    {RWS_SOURCE, 0, 0},
    {RWS_SOURCE + 1024, 0, 0},
    {RWS_SOURCE, 0, 1024},
    {RWS_SOURCE + (RWS_ROWS - 1) * 1024, -1024, 0},
    {RWS_SOURCE, 512, 0},
};
static const uint16_t rwp_widths[] RWS_DATA = {32, 128, 200, 216};
static const struct rws_sequence rfh_sources[] RWS_DATA = {
    {RWS_SOURCE, 0, RFH_SAME_XOR}, {RWS_SOURCE, 0, RFH_OTHER_XOR},
};
static const struct { uint8_t width, misses; } rfh_cases[] RWS_DATA = {
    {200, 1}, {200, 2}, {32, 2}, {32, 3},
};

/* These phase-zero visits independently bracket the first descriptor. */
static const uint8_t rws_single[] RWS_DATA = {0, 1, 4, 7, 11, 15};
enum {
    RWS_PROFILES = sizeof rws_profiles / sizeof *rws_profiles,
    RWS_SINGLES = sizeof rws_single / sizeof *rws_single,
    RWS_ARMS = RWS_PROFILES * (RWS_PHASES + 1) + RWS_SINGLES,
    RWS_VISITS = RWS_ARMS * VISITS,
    RWP_SEQUENCES = sizeof rwp_sequences / sizeof *rwp_sequences,
    RWP_WIDTHS = sizeof rwp_widths / sizeof *rwp_widths,
    RWP_ARMS = RWP_SEQUENCES * RWP_WIDTHS * RWS_PHASES,
    RWP_VISITS = RWP_ARMS * VISITS,
};

struct rws_row {
    struct sdc_row run;
    uint32_t arm, width, direction, phase, repetitions, local_hash, polls[RWS_ROWS];
};
struct rws_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t source, step, max_bytes, local, code, live, sp_start, sp_issue, sp_poll, sp_break;
    uint32_t beam, end_age, release_age, scan, scan_hash, command;
    uint32_t cpu_first, cpu_hot, cpu_alias, cpu_sink, issue_to_poll, poll_period;
    uint32_t phases, repetitions, profiles, singles;
    struct rws_row rows[];
};

#define rws_report (*(struct rws_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t accu_rws_rsp[], accu_rws_rsp_end[], accu_rws_issue[], accu_rws_poll[];
extern const uint32_t accu_rws_after_pad[], accu_rws_break[], accu_rws_advance[];

_Static_assert(sizeof(struct rws_row) == 596 && offsetof(struct rws_packet, rows) == 128 &&
    RWP_VISITS >= RWS_VISITS && sizeof rws_report + RWP_VISITS * sizeof(struct rws_row) + 64 <= ACCU_probe_packet_BYTES, "RWS packet layout");
_Static_assert(RWS_PAGE + RWP_BACKING_BYTES < PRESS_COMMAND &&
    RWS_OFFSET + 216 <= 512, "RWP1 backing and in-page reads");
_Static_assert((RWS_PAGE & 0x7ff) == 0 && 2048 % RWS_STRIDE == 0 &&
    RWS_OFFSET + RWS_MAX_BYTES < RWS_STRIDE &&
    RWS_PAGE + RWS_ROWS * RWS_STRIDE <= SCA_DEST &&
    RWS_POLLS + RWS_ROWS * 4 < RWS_PRIME_LOCAL &&
    RWS_PRIME_LOCAL + 8 < RWS_LOCAL - 4 && RWS_LOCAL + RWS_MAX_BYTES + 4 < 4096,
    "RWS1 in-page backing rows and separate local witnesses");

static inline uint32_t rws_sp_pc(const uint32_t *word)
{
    return SCA_RSP_PC + 4 * (word - accu_rws_rsp);
}

static inline uint32_t rws_source(const struct rws_sequence *seq, unsigned index)
{
    if (!seq)
        return RWS_SOURCE + index * RWS_STRIDE;
    return (seq->start + (int)index * seq->step) ^ (index & 1 ? seq->toggle : 0);
}

static inline uint32_t rwp_source_word(uint32_t address)
{
    const unsigned offset = address - RWS_PAGE;
    return sca_source_word(offset / RWS_STRIDE, offset % RWS_STRIDE / 4);
}

static RWS_CODE bool rws_stage(const struct rws_row *row, const struct rws_sequence *seq)
{
    volatile uint32_t *const imem = (void *)0xa4001000u;
    const unsigned end = rws_sp_pc(accu_rws_rsp_end);
    if (end > 4096)
        return false;
    for (unsigned pc = SCA_RSP_PC; pc < end; pc += 4)
        imem[pc / 4] = accu_rws_rsp[(pc - SCA_RSP_PC) / 4];
    const unsigned offer = rws_sp_pc(accu_rws_issue) / 4;
    if (row->direction == RWS_DRY) {
        imem[offer - 2] = 0;
        imem[offer - 1] = 0;
        imem[offer] = 0;
    } else if (row->direction == RWS_WRITE) {
        imem[offer] = *accu_rws_issue ^ (1u << 11);
    }

    if (seq)
        imem[rws_sp_pc(accu_rws_advance) / 4] = seq->toggle ?
            0x3a100000u | seq->toggle : 0x26100000u | (uint16_t)seq->step;
    for (unsigned i = 0; i < RWS_ROWS; ++i) {
        if (!seq) {
            volatile uint32_t *const ram = sca_ram(RWS_PAGE + i * RWS_STRIDE);
            for (unsigned j = 0; j < RWS_STRIDE / 4; ++j)
                ram[j] = sca_source_word(i, j);
        }
        sca_dmem[RWS_POLLS / 4 + i] = 0;
    }

    volatile uint32_t *const local = sca_dmem + RWS_LOCAL / 4;
    local[-1] = local[RWS_MAX_BYTES / 4] = SCA_GUARD;
    for (unsigned i = 0; i < RWS_MAX_BYTES / 4; ++i)
        local[i] = sca_write_word(i);
    sca_dmem[RWS_ADDRESS / 4] = rws_source(seq, 0);
    sca_dmem[RWS_LENGTH / 4] = row->width - 1;
    sca_dmem[RWS_COUNT / 4] = row->repetitions;
    sca_dmem[RWS_PRE_PC / 4] = rws_sp_pc(accu_rws_poll) - row->phase * 4;
    sca_dmem[RWS_POST_PC / 4] = rws_sp_pc(accu_rws_after_pad) - (RWS_PHASES - 1 - row->phase) * 4;
    sca_dmem[RWS_DONE / 4] = sca_dmem[RWS_SUM / 4] = 0;

    /* Give every visit the same prior short descriptor and terminal registers. */
    if (sca_arm_rsp())
        return false;
    sca_regs[0] = RWS_PRIME_LOCAL;
    sca_regs[1] = PCR_PRIME;
    fence();
    sca_regs[2] = 7;
    fence();
    const uint32_t start = TICKS_READ();
    while ((sca_regs[5] | sca_regs[6]) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    return quiet() && !(sca_regs[5] | sca_regs[6]) &&
        sca_dmem[RWS_PRIME_LOCAL / 4] == PCR_PRIME_WORD &&
        sca_dmem[RWS_PRIME_LOCAL / 4 + 1] == ~PCR_PRIME_WORD;
}

static RWS_CODE void rws_payload(struct rws_row *row)
{
    struct sdc_row *const r = &row->run;
    const bool read = row->direction == RWS_READ, write = row->direction == RWS_WRITE;
    const unsigned words = row->width / 4;
    const volatile uint32_t *const local = sca_dmem + RWS_LOCAL / 4;
    unsigned bad = (local[-1] != SCA_GUARD) + (local[RWS_MAX_BYTES / 4] != SCA_GUARD);
    uint32_t sum = 0;
    for (unsigned i = 0; i < RWS_ROWS; ++i) {
        const volatile uint32_t *const ram = sca_ram(RWS_PAGE + i * RWS_STRIDE);
        for (unsigned j = 0; j < RWS_STRIDE / 4; ++j) {
            const unsigned offset = j - RWS_OFFSET / 4;
            const bool written = write && i < row->repetitions && offset < words;
            bad += ram[j] != (written ? sca_write_word(offset) : sca_source_word(i, j));
        }
        row->polls[i] = sca_dmem[RWS_POLLS / 4 + i];
        if (i >= row->repetitions) {
            bad += row->polls[i] != 0;
            continue;
        }
        bad += !row->polls[i] || (row->direction == RWS_DRY && row->polls[i] != 1);
        sum += read ? sca_source_word(i, RWS_OFFSET / 4) + sca_source_word(i, RWS_OFFSET / 4 + words - 1) :
            sca_write_word(0) + sca_write_word(words - 1);
    }
    for (unsigned i = 0; i < RWS_MAX_BYTES / 4; ++i)
        bad += local[i] != (read && i < words ?
            sca_source_word(row->repetitions - 1, RWS_OFFSET / 4 + i) : sca_write_word(i));
    bad += r->sum != sum;
    r->bad_payload = bad;
    r->output_hash = hash(sca_ram(RWS_PAGE), RWS_ROWS * RWS_STRIDE / 4);
    row->local_hash = hash(local - 1, RWS_MAX_BYTES / 4 + 2);
    if (bad)
        r->errors |= SCA_BAD_PAYLOAD;
}

static inline uint32_t rfh_source_word(uint32_t address)
{
    /* The alternate source and its guard words have identical contents. */
    if ((address - RWS_PAGE) / RWS_STRIDE == RFH_OTHER_XOR / RWS_STRIDE)
        address -= RFH_PAGE_TURN;
    return rwp_source_word(address);
}

static inline uint32_t rws_sequence_word(uint32_t address, bool mirror)
{
    return mirror ? rfh_source_word(address) : rwp_source_word(address);
}

static RWS_CODE void rwp_payload(struct rws_row *row, const struct rws_sequence *seq, bool mirror)
{
    struct sdc_row *const r = &row->run;
    const unsigned words = row->width / 4;
    const bool read = row->direction == RWS_READ;
    const volatile uint32_t *const local = sca_dmem + RWS_LOCAL / 4;
    const uint32_t last = rws_source(seq, row->repetitions - 1);
    unsigned bad = (local[-1] != SCA_GUARD) + (local[RWS_MAX_BYTES / 4] != SCA_GUARD);
    uint32_t sum = 0;
    for (unsigned i = 0; i < RWS_ROWS; ++i) {
        row->polls[i] = sca_dmem[RWS_POLLS / 4 + i];
        if (i >= row->repetitions) {
            bad += row->polls[i] != 0;
            continue;
        }
        const uint32_t source = rws_source(seq, i);
        bad += !row->polls[i] || (!read && row->polls[i] != 1);
        sum += read ? rws_sequence_word(source, mirror) + rws_sequence_word(source + row->width - 4, mirror) :
            sca_write_word(0) + sca_write_word(words - 1);
    }
    for (unsigned i = 0; i < RWS_MAX_BYTES / 4; ++i)
        bad += local[i] != (read && i < words ? rws_sequence_word(last + 4 * i, mirror) : sca_write_word(i));
    r->bad_payload = bad + (r->sum != sum);
    r->output_hash = hash(sca_ram(last), words);
    row->local_hash = hash(local - 1, RWS_MAX_BYTES / 4 + 2);
    if (r->bad_payload)
        r->errors |= SCA_BAD_PAYLOAD;
}

#include "sp_clean_refill_prefix.inc"

static const int8_t rfh_dry_slots[] RWS_DATA = {RFH_DIRECT, 0, RFH_NOPS};
static const int8_t rhr_slots[] RWS_DATA = {RFH_DIRECT, 0, 1, 6, 7};
enum { RHR_SHARED_CPU = RWS_PAGE + RFH_PAGE_TURN, RHR_REGION = 0x100000 };
static const uint32_t rhr_cpu_first[] RWS_DATA = {
    SCA_CPU_FIRST, SCA_CPU_FIRST + RHR_REGION, SCA_CPU_FIRST + PRESS_REGION, RHR_SHARED_CPU,
};
enum {
    RFH_PHASES = RFH_NOPS - RFH_DIRECT + 1,
    RFH_LIVE_PROFILES = 2 * RFH_PHASES,
    RFH_PROFILES = RFH_LIVE_PROFILES + sizeof rfh_dry_slots / sizeof *rfh_dry_slots,
    RFH_ARMS = sizeof rfh_cases / sizeof *rfh_cases * RFH_PROFILES * RFP_REPEATS,
    RHR_PHASES = sizeof rhr_slots / sizeof *rhr_slots,
    RHR_REGIONS = sizeof rhr_cpu_first / sizeof *rhr_cpu_first,
    RHR_PROFILES = RHR_REGIONS * (2 * RHR_PHASES + 1),
    RHR_SHORT = 2 * RHR_PROFILES,
    RHR_ARMS = (RHR_SHORT + RHR_REGIONS * 3) * RFP_REPEATS,
};
_Static_assert(sizeof(struct rws_packet) + VISITS * RFH_ARMS * sizeof(struct rws_row) + 64 <= ACCU_probe_packet_BYTES &&
    RFH_OTHER_XOR + RWS_OFFSET + RWS_MAX_BYTES <= RFH_BACKING_BYTES,
    "RFH1 uses the row packet and leaves all four source blocks in bounds");
_Static_assert(sizeof(struct rws_packet) + VISITS * RHR_ARMS * sizeof(struct rws_row) + 64 <= ACCU_probe_packet_BYTES &&
    (RHR_SHARED_CPU & 0x1fff) == (SCA_CPU_FIRST & 0x1fff) &&
    RWS_SOURCE + RFH_SAME_XOR + RWS_MAX_BYTES < RHR_SHARED_CPU &&
    RHR_SHARED_CPU + 16 < RWS_SOURCE + RFH_OTHER_XOR &&
    RHR_SHARED_CPU + PRESS_D_ALIAS >= RWS_PAGE + RFH_BACKING_BYTES &&
    SCA_CPU_ALIAS + RHR_REGION + 16 < PRESS_TEXTURE,
    "RHR1 keeps the conflict index and leaves the SP source windows disjoint");

static RWS_CODE void rfh_arm(struct rws_row *row, unsigned visit, unsigned arm, unsigned profile,
                             unsigned width, bool live)
{
    const unsigned descriptors = live ? RFH_ROWS : 0;
    *row = (struct rws_row){
        .run = {.visit = visit, .profile = profile, .mode = SCA_CLEAN,
                .bytes = width * descriptors, .descriptors = descriptors},
        .arm = arm, .width = width, .direction = live ? RWS_READ : RWS_DRY, .repetitions = RFH_ROWS,
    };
}

static RWS_CODE const struct rws_sequence *rfh_plan(struct rws_row *row, unsigned visit, unsigned arm,
                                                     unsigned *misses)
{
    const unsigned key = arm / RFP_REPEATS;
    const unsigned profile = key % RFH_PROFILES;
    const unsigned which = key / RFH_PROFILES;
    const bool live = profile < RFH_LIVE_PROFILES;
    *misses = rfh_cases[which].misses;
    rfh_arm(row, visit, arm, profile, rfh_cases[which].width, live);
    const int nops = live ? RFH_DIRECT + (int)(profile % RFH_PHASES) : rfh_dry_slots[profile - RFH_LIVE_PROFILES];
    rfp_install(*misses, true, nops);
    return &rfh_sources[live ? profile / RFH_PHASES : 0];
}

static RWS_CODE const struct rws_sequence *rhr_plan(struct rws_row *row, unsigned visit, unsigned arm,
                                                     unsigned *misses, uint32_t *first)
{
    const unsigned key = arm / RFP_REPEATS;
    const bool wide = key >= RHR_SHORT;
    const unsigned phases = wide ? 1 : RHR_PHASES;
    const unsigned profiles = 2 * phases + 1;
    const unsigned profile = wide ? key - RHR_SHORT : key % RHR_PROFILES;
    const unsigned region = profile / profiles;
    const unsigned leg = profile % profiles;
    const bool live = leg < 2 * phases;
    const int nops = live ? rhr_slots[leg % phases] : RFH_DIRECT;
    *first = rhr_cpu_first[region];
    *misses = wide ? 2 : 2 + key / RHR_PROFILES;
    rfh_arm(row, visit, arm, profile, wide ? 200 : 32, live);
    rfp_install(*misses, true, nops);
    return &rfh_sources[live ? leg / phases : 0];
}

static RWS_CODE void rws_trial(struct rws_row *row, const struct rws_packet *p,
                               const struct rws_sequence *seq, unsigned misses, bool observed, uint32_t first)
{
    struct sdc_row *const r = &row->run;
    if (!quiet() || !pcr_parked() || *sca_mi_mask != SCA_MI_SP || !rws_stage(row, seq)) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->setup = 3;
    r->before = sdc_sp();
    if (misses != RFP_SUSTAINED || observed)
        rfp_stage(r->mode, misses, observed, first);
    else
        sca_stage_cpu(r->mode, PRESS_COMMAND, SCA_CURSOR);
    fence();
    r->ri_before = *(volatile const uint32_t *)FOOTPRINT_RI;
    ((void (*)(struct sca_clock *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&sca_live);
    r->clock = sca_live;
    /* A short worker can already have interrupted at the first Cause sample.
       In that case the retained positive bracket also closes the first group. */
    if (observed && r->clock.iterations == 1 && r->clock.stage == 3)
        r->clock.reserved[1] = r->clock.sp_first_lo;
    r->after = sdc_sp();
    r->groups = sca_dmem[RWS_DONE / 4];
    r->sum = sca_dmem[RWS_SUM / 4];
    r->pending = *mi;
    r->dpc_start = dp[0];
    r->dpc_end = dp[1];
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    if ((r->after.status & 15u) != 3 || r->after.pc != p->sp_break + 4 ||
        r->groups != row->repetitions || !(r->clock.cause & 0x400))
        r->errors |= SCA_BAD_SP;
    if (row->direction == RWS_DRY ?
        (r->after.dram != r->before.dram || r->after.mem != r->before.mem ||
         r->after.rd != r->before.rd || r->after.wr != r->before.wr) :
        (r->after.dram != rws_source(seq, row->repetitions - 1) + row->width ||
         r->after.mem != RWS_LOCAL + row->width || r->after.rd != 0xff8 || r->after.wr != 0xff8))
        r->errors |= BAD_DMA;
    if (!sdc_clock_matches(&r->clock))
        r->errors |= BAD_PHASE;
    if (!pcr_parked() || r->clock.before_sp.value != PRESS_COMMAND ||
        r->clock.current.value != PRESS_COMMAND || (r->clock.dpc_status & SCA_IDLE_DPC))
        r->errors |= BAD_DMA;
    if ((r->pending & (SCA_MI_SP | MI_DP)) != SCA_MI_SP)
        r->errors |= BAD_IRQ;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;
    if (r->ack & (SCA_MI_SP | MI_DP))
        r->errors |= BAD_IRQ;
    if (r->errors & SCA_BAD_SP)
        return;

    r->ri_after = *(volatile const uint32_t *)FOOTPRINT_RI;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    if (!(r->ri_before & r->ri_after & 0x20000) || r->vi_control != VI_CONTROL ||
        r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH || r->vi_h ||
        r->vi_v != V_WINDOW || r->vi_x != 512 || r->vi_y != 1024 || !quiet())
        r->errors |= BAD_SETUP;
    if (observed && (r->clock.reserved[0] - r->clock.release_hi >= 64 ||
                     r->clock.reserved[1] - r->clock.reserved[0] - 1 >= 2048))
        r->errors |= BAD_PHASE;
    r->errors |= misses == RFP_SUSTAINED ? sca_finish_cpu(&r->clock, r->mode, &r->cpu_backing) :
        rfp_finish(&r->clock, misses, first, &r->cpu_backing);
    if (seq)
        rwp_payload(row, seq, p->magic == RFH_MAGIC || p->magic == RHR_MAGIC);
    else
        rws_payload(row);
    if (first == RHR_SHARED_CPU) {
        volatile uint32_t *const ram = sca_ram(first);
        for (unsigned word = 0; word < 4; ++word)
            ram[word] = rfh_source_word(first + 4 * word);
        fence();
    }
}

static RWS_CODE void raster_sp_row_width(struct accu_result *result, unsigned profile_id)
{
    const bool page_order = profile_id == ACCU_RDP_PUBLICATION_SP_ROW_PAGE_ORDER;
    const bool prefix = profile_id == ACCU_RDP_PUBLICATION_SP_CLEAN_REFILL_PREFIX;
    const bool regions = profile_id == ACCU_RDP_PUBLICATION_SP_REFILL_REGION;
    const bool handoff = regions || profile_id == ACCU_RDP_PUBLICATION_SP_FIRST_REFILL_HANDOFF;
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct rws_packet *const p = &rws_report;
    const unsigned arms = regions ? RHR_ARMS : handoff ? RFH_ARMS : prefix ? RFP_ARMS : page_order ? RWP_ARMS : RWS_ARMS;
    *p = (struct rws_packet){
        .magic = regions ? RHR_MAGIC : handoff ? RFH_MAGIC : prefix ? RFP_MAGIC : page_order ? RWP_MAGIC : RWS_MAGIC,
        .version = 1,
        .count = VISITS * arms, .stride = sizeof(struct rws_row),
        .source = RWS_SOURCE, .step = RWS_STRIDE, .max_bytes = RWS_MAX_BYTES, .local = RWS_LOCAL,
        .code = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)), .live = PhysicalAddr(&sca_live),
        .sp_start = SCA_RSP_PC, .sp_issue = rws_sp_pc(accu_rws_issue), .sp_poll = rws_sp_pc(accu_rws_poll),
        .sp_break = rws_sp_pc(accu_rws_break), .beam = SCA_LINE, .end_age = SCA_END_AGE,
        .release_age = SCA_SP_AGE, .scan = PRESS_SCAN, .command = PRESS_COMMAND,
        .cpu_first = SCA_CPU_FIRST, .cpu_hot = SCA_CPU_HOT, .cpu_alias = SCA_CPU_ALIAS, .cpu_sink = SCA_CPU_SINK,
        .issue_to_poll = 3, .poll_period = 3, .phases = prefix || handoff ? 1 : RWS_PHASES,
        .repetitions = handoff ? RFH_ROWS : RWS_ROWS,
        .profiles = regions ? RHR_PROFILES : handoff ? RFH_PROFILES : prefix ? RFP_PROFILES : page_order ? RWP_SEQUENCES : RWS_PROFILES,
        .singles = prefix || handoff || page_order ? 0 : RWS_SINGLES,
    };

    memset(p->rows, 0, (handoff ? p->count : RWP_VISITS) * sizeof(struct rws_row));
    const unsigned backing = handoff ? RFH_BACKING_BYTES : page_order ? RWP_BACKING_BYTES : RWS_ROWS * RWS_STRIDE;
    data_cache_hit_writeback_invalidate(pressure_ram(RWS_PAGE), backing);
    if (page_order || handoff) {
        volatile uint32_t *const ram = sca_ram(RWS_PAGE);
        for (unsigned offset = 0; offset < backing; offset += 4)
            ram[offset / 4] = rws_sequence_word(RWS_PAGE + offset, handoff);
    }
    data_cache_hit_writeback_invalidate(pressure_ram(PCR_PRIME), 16);
    sca_ram(PCR_PRIME)[0] = PCR_PRIME_WORD;
    sca_ram(PCR_PRIME)[1] = ~PCR_PRIME_WORD;
    pressure_surface_init(PRESS_SCAN, 0x39cf);
    const volatile uint32_t *const scan = sca_ram(PRESS_SCAN);
    p->scan_hash = hash(scan - 8, PRESS_PIXELS / 2 + 16);
    data_cache_hit_writeback_invalidate(pressure_ram(PRESS_COMMAND), 16);
    sca_ram(PRESS_COMMAND)[0] = SDC_COMMAND_GUARD;
    sca_ram(PRESS_COMMAND)[1] = ~SDC_COMMAND_GUARD;
    fence();
    if (!texture_scanout_video(PRESS_SCAN, 0)) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    dp[0] = PRESS_COMMAND;
    dp[1] = PRESS_COMMAND;
    *sca_mi_mask = 0x556;
    fence();
    const uint32_t start = TICKS_READ();
    while (!pcr_parked() && TICKS_READ() - start < SCA_LIMIT) {}
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_sustained_cpu, SCA_CODE_BYTES);

    if ((prefix || handoff) &&
        (rfp_code_slot(accu_sca_cpu_padding) * 4 + 32 + (handoff ? RFH_RUNWAY_BYTES : 0) > SCA_CODE_BYTES ||
         accu_crf_repeat - accu_crf_prepare != 4 || accu_crf_repeat_end - accu_crf_repeat != 2)) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned arm = visit ? arms - 1 - i : i;
            struct rws_row *const row = &p->rows[p->completed++];
            const struct rws_sequence *seq = NULL;
            unsigned misses = RFP_SUSTAINED;
            bool observed = false;
            uint32_t first = SCA_CPU_FIRST;
            if (regions) {
                observed = true;
                seq = rhr_plan(row, visit, arm, &misses, &first);
            } else if (handoff) {
                observed = true;
                seq = rfh_plan(row, visit, arm, &misses);
            } else if (prefix) {
                const unsigned profile = arm / RFP_REPEATS % RFP_PROFILES;
                const unsigned width = rfp_widths[arm / (RFP_REPEATS * RFP_PROFILES)];
                misses = rfp_prefixes[profile / 2];
                observed = profile % 2;
                *row = (struct rws_row){
                    .run = {.visit = visit, .profile = profile, .mode = misses ? SCA_CLEAN : SCA_HOT,
                            .bytes = width * RWS_ROWS, .descriptors = RWS_ROWS},
                    .arm = arm, .width = width, .direction = RWS_READ, .repetitions = RWS_ROWS,
                };
                rfp_install(misses, observed, RFH_DIRECT);
            } else if (page_order) {
                const unsigned profile = arm % RWP_SEQUENCES;
                const unsigned width = rwp_widths[arm / RWP_SEQUENCES % RWP_WIDTHS];
                seq = &rwp_sequences[profile];
                *row = (struct rws_row){
                    .run = {.visit = visit, .profile = profile, .mode = SCA_HOT,
                            .bytes = width * RWS_ROWS, .descriptors = RWS_ROWS},
                    .arm = arm, .width = width, .direction = RWS_READ,
                    .phase = arm / (RWP_SEQUENCES * RWP_WIDTHS), .repetitions = RWS_ROWS,
                };
            } else {
                const bool single = arm >= RWS_ARMS - RWS_SINGLES;
                const unsigned group = arm / RWS_PROFILES;
                const unsigned profile = single ? rws_single[arm - (RWS_ARMS - RWS_SINGLES)] : arm % RWS_PROFILES;
                const unsigned width = rws_profiles[profile].bytes;
                const unsigned direction = rws_profiles[profile].direction;
                const unsigned repetitions = single ? 1 : RWS_ROWS;
                *row = (struct rws_row){
                    .run = {.visit = visit, .profile = profile, .mode = !single && group == 1 ? SCA_CLEAN : SCA_HOT,
                            .bytes = direction == RWS_DRY ? 0 : width * repetitions,
                            .descriptors = direction == RWS_DRY ? 0 : repetitions},
                    .arm = arm, .width = width, .direction = direction,
                    .phase = !single && group > 1 ? group - 1 : 0, .repetitions = repetitions,
                };
            }
            rws_trial(row, p, seq, misses, observed, first);
            p->errors |= row->run.errors;
            if (row->run.errors & (BAD_SETUP | SCA_BAD_SP | BAD_DMA | BAD_IRQ))
                goto done;
        }
    if (page_order || handoff) {
        const volatile uint32_t *const ram = sca_ram(RWS_PAGE);
        for (unsigned offset = 0; offset < backing; offset += 4)
            if (ram[offset / 4] != rws_sequence_word(RWS_PAGE + offset, handoff))
                p->errors |= SCA_BAD_PAYLOAD;
    }
done:
    if (hash(scan - 8, PRESS_PIXELS / 2 + 16) != p->scan_hash ||
        sca_ram(PRESS_COMMAND)[0] != SDC_COMMAND_GUARD || sca_ram(PRESS_COMMAND)[1] != ~SDC_COMMAND_GUARD)
        p->errors |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct rws_packet, rows) + p->completed * sizeof(struct rws_row));
    accu_exact(result, p->errors, 0);
}

#undef RWS_DATA
#undef RWS_CODE
