/* One RSP-local tap in the SWQ1 quiet window. Every other slot stays inert. */
#define SWF_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.127.sp_write_full_local")))
#define SWF_DATA __attribute__((section(".rodata.accu64.after_scopes.final.127.sp_write_full_local")))

enum { SWF_FULL, SWF_BUSY, SWF_SHAM };
enum {
    SWF_MAGIC = 0x53574631, /* SWF1 */
    SWI_MAGIC = 0x53574931, /* SWI1 */
    SWG_MAGIC = 0x53574731, /* SWG1 */
    SWP_MAGIC = 0x53575031, /* SWP1 */
    SWS_MAGIC = 0x53575331, /* SWS1 */
    SWF_SAMPLE = 0x180, SWF_SHAM_WORD = 0x6ce2,
    SWF_FIRST_GAP = 8, SWF_SECOND_GAP = 16,
};
enum { SWI_MEM = 1, SWI_DRAM = 2, SWI_BOTH = SWI_MEM | SWI_DRAM, SWI_PAIR };
enum { SWI_PAD_MAX = 7, SWI_BRANCH = SWD_WINDOW - SWI_PAD_MAX - 2 };
enum { SWG_MAX_WIDTH = 200, SWG_MAX_SHIFT = 2, SWG_SWEEP = 15, SWG_CELL = SWG_SWEEP + 3 };
#define SWF_MFC0_FULL UINT32_C(0x400c2800)
#define SWF_MFC0_BUSY UINT32_C(0x400c3000)
#define SWF_SAVE_SAMPLE (UINT32_C(0xac0c0000) | SWF_SAMPLE)

static const uint8_t swf_widths[] SWF_DATA = {128, 136, 152, 176};
/* Pin one-slot coverage around the direct-console transitions and
   keep sparse witnesses on either side and through the quiet window. */
static const uint8_t swf_early_full[] SWF_DATA = {9, 10, 11, 12, 13, 14, 15, 16, 23, 32, 56, 95};
static const uint8_t swf_late_full[] SWF_DATA = {17, 18, 19, 20, 21, 22, 26, 36, 56, 95};
static const uint8_t swf_early_pair_busy[] SWF_DATA = {
    9, 13, 17, 23, 27, 29, 30, 31, 32, 33, 39, 40, 41, 42, 43, 44, 45, 48, 56, 72, 95,
};
static const uint8_t swf_late_pair_busy[] SWF_DATA = {
    17, 21, 25, 30, 32, 33, 34, 35, 36, 37, 38, 39, 40, 44, 56, 72, 95,
};
/* Keep the two second-address writes and WR_LEN slot unmodified. */
static const uint8_t swf_early_first_busy[] SWF_DATA = {
    2, 5, 9, 13, 17, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 36, 56, 95,
};
static const uint8_t swf_late_first_busy[] SWF_DATA = {
    2, 5, 8, 12, 13, 17, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 36, 56, 95,
};
static const uint8_t swf_inert_full[] SWF_DATA = {1, 5, 12, 48}; /* Relative to the inert second offer. */
static const uint8_t swi_first_busy[] SWF_DATA = {
    2, 17, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 34, 38, 48,
};
static const uint8_t swi_pair_busy[] SWF_DATA = {17, 32, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 48};
static const uint8_t swg_widths[] SWF_DATA = {120, 128, 136, 144, 152, 160, 168, 176, 184, 192, SWG_MAX_WIDTH};
/* First low slot at the closed-beam aperture, in swg_widths order. */
static const uint8_t swg_clear[] SWF_DATA = {22, 24, 28, 28, 28, 30, 30, 32, 32, 34, 34};
static const uint8_t swp_starts[] SWF_DATA = {6, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 6, 13, 14, 15};
/* First BUSY-low slot in the closed-beam, +8 successor aperture. */
static const struct sws_shape { uint8_t first, second, clear; } sws_shapes[] SWF_DATA = {
    {136, 0, 26}, {136, 64, 40}, {136, 80, 42}, {136, 88, 42},
    {136, 96, 44}, {136, 112, 46}, {136, 128, 48},
    {176, 0, 30}, {176, 64, 40}, {176, 80, 42}, {176, 88, 42},
    {176, 96, 44}, {176, 112, 46}, {176, 128, 48},
    {128, 0, 22}, {128, 80, 31}, {128, 88, 31}, {128, 128, 37},
};

enum {
    SWF_EARLY_CUTS = sizeof swf_early_full + sizeof swf_early_pair_busy + sizeof swf_early_first_busy +
        sizeof swf_inert_full + 2,
    SWF_LATE_CUTS = sizeof swf_late_full + sizeof swf_late_pair_busy + sizeof swf_late_first_busy +
        sizeof swf_inert_full + 2,
    SWF_PER_WIDTH = SWF_EARLY_CUTS + SWF_LATE_CUTS,
    SWF_PER_VISIT = SWF_PER_WIDTH * sizeof swf_widths,
    SWI_FIRST = (SWI_BOTH + 1) * sizeof swi_first_busy,
    SWI_TAPS = SWI_FIRST + sizeof swi_pair_busy,
    SWI_CELL = SWI_TAPS + SWI_PAIR + 1 + 2 * SWI_PAD_MAX,
    SWI_PER_VISIT = 4 * SWI_CELL,
    SWG_WIDTHS = sizeof swg_widths,
    SWG_SHIFT_WIDTHS = 7,
    SWG_CASES = SWG_WIDTHS + SWG_MAX_SHIFT * SWG_SHIFT_WIDTHS,
    SWG_PER_VISIT = SWG_CASES * SWG_CELL,
    SWP_PAIRS = 11, SWP_TAPS = 14, SWP_CELL = SWP_TAPS + SWI_PAD_MAX + 1,
    SWP_CASES = sizeof swp_starts, SWP_PER_VISIT = 2 * SWP_CASES * SWP_CELL,
    SWS_FIRST_TAP = 21, SWS_LAST_TAP = 54, SWS_SENTINEL = 72,
    SWS_CELL = SWS_LAST_TAP - SWS_FIRST_TAP + 3,
    SWS_PER_VISIT = (sizeof sws_shapes / sizeof sws_shapes[0]) * SWS_CELL,
};

/* Measured closed-beam first-low brackets in swp_starts order. */
static const struct swp_bound { uint8_t low, high; } swp_clear[2][SWP_CASES] SWF_DATA = {
    {{26, 26}, {22, 22}, {23, 23}, {22, 22}, {23, 23}, {22, 22}, {23, 23}, {22, 22},
     {23, 23}, {18, 20}, {19, 21}, {26, 26}, {26, 26}, {25, 25}, {26, 26}},
    {{30, 30}, {26, 26}, {27, 27}, {26, 26}, {27, 27}, {26, 26}, {27, 27}, {26, 26},
     {27, 27}, {26, 26}, {27, 27}, {30, 30}, {30, 30}, {29, 29}, {30, 30}},
};

struct swf_row {
    uint32_t visit, arm, width, gap, active, reg, slot, errors;
    uint32_t value, dpc_current, dpc_status;
    uint32_t previous, beam, edge_lo, edge_hi, release_lo, release_hi;
    uint32_t irq_last_lo, irq_last_hi, irq_lo, irq_hi, cause;
    uint32_t ri_before, ri_after;
    struct sdc_sp_state after;
    uint32_t pending, ack, ram_hash[2], local_hash[2];
};
struct swf_packet {
    uint32_t magic, version, count, complete, flags, stride, per_visit;
    uint32_t first_rdram, second_rdram, first_local, second_local, second_bytes, sample_local;
    uint32_t scan, scan_hash, dpc, line, release_age;
    uint32_t rsp_start, first_offer, early_offer, late_offer, save_pc, break_pc;
    uint32_t cpu, cpu_release, cpu_irq, vi_control, vi_origin, vi_h, vi_v, vi_width, vi_x, vi_y;
    struct swf_row rows[VISITS * SWP_PER_VISIT];
};

#define swf_report (*(struct swf_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct swf_row) == 144 && offsetof(struct swf_packet, rows) == 136 &&
    sizeof swf_report + 64 <= ACCU_probe_packet_BYTES, "SWF1 packet shape and mailbox capacity");
_Static_assert(SWD_PRIME_LOCAL + 8 < SWF_SAMPLE && SWF_SAMPLE + 4 < SWD_LOCAL0 - 4 &&
    SWF_SECOND_GAP + 64 < SWD_WINDOW && 95 < SWD_WINDOW,
    "SWF1 result is disjoint and local taps stay before the retirement wait");
_Static_assert(SWI_PER_VISIT <= SWF_PER_VISIT && SWI_BRANCH > 48,
    "SWI1 shares the SWF1 packet and its late branch follows all local taps");
_Static_assert(SWG_PER_VISIT <= SWF_PER_VISIT && SWG_MAX_WIDTH <= SWD_RAM_WORDS * 4 &&
    sizeof swg_clear == sizeof swg_widths &&
    SWD_LOCAL0 + SWG_MAX_WIDTH + 4 < SWD_LOCAL1 - 4 &&
    SWG_MAX_SHIFT + 6 + 4 * ((SWG_MAX_WIDTH + 31) / 32) + 12 < SWI_BRANCH,
    "SWG1 payload guards and taps stay in the existing writer and packet");
_Static_assert(SWP_PER_VISIT >= SWF_PER_VISIT && 36 < SWI_BRANCH,
    "SWP1 taps precede the late path and the shared packet holds every profile");
_Static_assert(SWS_PER_VISIT <= SWP_PER_VISIT && (int)SWS_SENTINEL < SWI_BRANCH && 128 <= SWD_LOCAL_WORDS * 4,
    "SWS1 taps precede the late path and the packet and source fit");

static SWF_CODE void swf_key(struct swf_row *r, unsigned arm)
{
    r->arm = arm;
    r->width = swf_widths[arm / SWF_PER_WIDTH];
    unsigned cell = arm % SWF_PER_WIDTH;
    const bool late = cell >= SWF_EARLY_CUTS;
    r->gap = late ? SWF_SECOND_GAP : SWF_FIRST_GAP;
    if (late)
        cell -= SWF_EARLY_CUTS;
    const unsigned full = late ? sizeof swf_late_full : sizeof swf_early_full;
    if (cell < full) {
        r->active = 1;
        r->reg = SWF_FULL;
        r->slot = (late ? swf_late_full : swf_early_full)[cell];
        return;
    }
    cell -= full;
    const unsigned pair_busy = late ? sizeof swf_late_pair_busy : sizeof swf_early_pair_busy;
    if (cell < pair_busy) {
        r->active = 1;
        r->reg = SWF_BUSY;
        r->slot = (late ? swf_late_pair_busy : swf_early_pair_busy)[cell];
        return;
    }
    cell -= pair_busy;
    const unsigned first_busy = late ? sizeof swf_late_first_busy : sizeof swf_early_first_busy;
    if (cell < first_busy) {
        r->reg = SWF_BUSY;
        r->slot = (late ? swf_late_first_busy : swf_early_first_busy)[cell];
        return;
    }
    cell -= first_busy;
    if (cell < sizeof swf_inert_full) {
        r->reg = SWF_FULL;
        r->slot = r->gap + swf_inert_full[cell];
    } else {
        r->reg = SWF_SHAM;
        r->active = cell - sizeof swf_inert_full;
        r->slot = r->gap + 1;
    }
}

static SWF_CODE unsigned swi_key(struct swf_row *r, unsigned arm, int *pad)
{
    const unsigned group = arm / SWI_CELL;
    unsigned cell = arm % SWI_CELL;
    r->arm = arm;
    r->width = group < 2 ? 136 : 176;
    r->gap = group & 1 ? SWF_SECOND_GAP : SWF_FIRST_GAP;
    *pad = 0;
    if (cell < SWI_TAPS) {
        r->reg = SWF_BUSY;
        if (cell < SWI_FIRST) {
            r->slot = swi_first_busy[cell % sizeof swi_first_busy];
            return cell / sizeof swi_first_busy;
        }
        r->slot = swi_pair_busy[cell - SWI_FIRST];
        r->active = 1;
        return SWI_BOTH;
    }
    r->reg = SWF_SHAM;
    r->slot = r->gap + 1;
    cell -= SWI_TAPS;
    if (cell <= SWI_PAIR) {
        r->active = cell == SWI_PAIR;
        return r->active ? SWI_BOTH : cell;
    }
    cell -= SWI_PAIR + 1;
    *pad = 1 + cell % SWI_PAD_MAX;
    return cell < SWI_PAD_MAX ? 0 : SWI_BOTH;
}

static inline unsigned swg_width_index(unsigned which)
{
    return which < SWG_WIDTHS ? which : (which - SWG_WIDTHS) % SWG_SHIFT_WIDTHS;
}

static SWF_CODE void swg_key(struct swf_row *r, unsigned arm)
{
    const unsigned which = arm / SWG_CELL;
    const unsigned cell = arm % SWG_CELL;
    r->arm = arm;
    r->width = swg_widths[swg_width_index(which)];
    /* For SWG1 gap is the first WR_LEN shift. There is no successor. */
    r->gap = which < SWG_WIDTHS ? 0 : 1 + (which - SWG_WIDTHS) / SWG_SHIFT_WIDTHS;
    const unsigned center = 6 + 4 * ((r->width + 31) / 32);
    r->reg = cell == SWG_CELL - 1 ? SWF_SHAM : SWF_BUSY;
    if (!cell || r->reg == SWF_SHAM)
        r->slot = 2;
    else
        r->slot = cell <= SWG_SWEEP ? center - 7 + cell : center + 12;
}

static SWF_CODE unsigned swp_key(struct swf_row *r, unsigned arm, int *pad)
{
    const unsigned which = arm / SWP_CELL, cell = arm % SWP_CELL;
    const unsigned plan = which % SWP_CASES;
    const unsigned start = swp_starts[plan];
    const unsigned writes = plan < SWP_PAIRS ? SWI_BOTH : plan == SWP_PAIRS ? 0 : SWI_MEM;
    r->arm = arm;
    r->width = which < SWP_CASES ? 136 : 176;
    /* The successor length is inert. Its slot fixes the address slots in swd_stage. */
    r->gap = start + 2;
    r->reg = cell < SWP_TAPS ? SWF_BUSY : SWF_SHAM;
    r->slot = cell < SWP_TAPS - 1 ? 19 + cell : 36;
    if (!cell)
        r->slot = start >= 15 ? start - 1 : 16;
    if (start == 19 && cell == 1)
        r->slot = 32; /* Slot 20 holds the second address write. */
    *pad = cell < SWP_TAPS ? 0 : cell - SWP_TAPS;
    return writes;
}

static SWF_CODE void sws_key(struct swf_row *r, unsigned arm)
{
    const struct sws_shape *const shape = &sws_shapes[arm / SWS_CELL];
    const unsigned cell = arm % SWS_CELL;
    r->arm = arm;
    r->width = shape->first;
    r->active = shape->second; /* SWS1 stores bytes in the existing active field. */
    r->gap = SWF_FIRST_GAP;
    r->reg = SWF_BUSY;
    r->slot = !cell ? 9 : cell == SWS_CELL - 1 ? SWS_SENTINEL : SWS_FIRST_TAP + cell - 1;
}

static SWF_CODE bool swf_stage(const struct swf_row *r, const struct swd_case *shape, struct swd_row *witness,
                               unsigned writes, int pad, unsigned magic)
{
    const bool length = magic == SWG_MAGIC;
    const unsigned offer = accu_sp_drain_rsp_offer - accu_sp_drain_rsp;
    const unsigned save = accu_sp_drain_rsp_break - accu_sp_drain_rsp;
    const unsigned slot = r->slot + (length ? r->gap : 0);
    if (r->slot < 2 || r->slot >= SWD_WINDOW ||
        (!length && magic != SWP_MAGIC && r->slot >= r->gap - 2 && r->slot <= r->gap) ||
        swd_pc(accu_sp_drain_rsp_break) + 8 > 4096)
        return false;
    swd_seed(length ? SWG_MAX_WIDTH / 4 : SWD_LOCAL_WORDS);
    swd_stage(witness, shape);
    volatile uint32_t *const code = (void *)(0xa4001000u + SWD_RSP_PC);
    if (length) {
        code[offer - 1] = 0;
        code[offer] = 0;
        code[offer + 1] = 0;
        code[offer + r->gap] = *accu_sp_drain_rsp_offer;
    } else {
        if (magic == SWS_MAGIC && r->active) {
            const unsigned immediate = accu_sp_drain_rsp_second_length - accu_sp_drain_rsp;
            code[immediate] = (code[immediate] & 0xffff0000u) | (r->active - 1);
        }
        if (!(writes & SWI_MEM))
            code[offer + r->gap - 2] = 0;
        if (!(writes & SWI_DRAM))
            code[offer + r->gap - 1] = 0;
    }
    if (pad >= 0) {
        /* Branch across a selected number of warm NOPs. All paths
           reach the same late save and BREAK without a drain poll. */
        code[offer + SWI_BRANCH] = 0x10000000u | (SWD_WINDOW - SWI_BRANCH - 1 - pad);
        const unsigned wait = accu_sp_drain_rsp_wait - accu_sp_drain_rsp;
        code[wait] = 0;
        code[wait + 1] = 0;
    }
    if (code[offer + slot] != 0)
        return false;
    const uint32_t tap = r->reg == SWF_FULL ? SWF_MFC0_FULL :
        r->reg == SWF_BUSY ? SWF_MFC0_BUSY : (0x340c0000u | SWF_SHAM_WORD);
    code[offer + slot] = tap;
    code[save + 1] = code[save];
    code[save] = SWF_SAVE_SAMPLE;
    sca_dmem[SWF_SAMPLE / 4] = UINT32_MAX;
    fence();
    return true;
}

static SWF_CODE void swf_trial(struct swf_row *r, const struct swf_packet *p, unsigned writes, int pad)
{
    const bool length = p->magic == SWG_MAGIC;
    const unsigned second_bytes = p->magic == SWS_MAGIC ? r->active : r->active ? SWD_SECOND_BYTES : 0;
    if (!quiet() || !pcr_parked() || (*mi & (SCA_MI_SP | MI_DP))) {
        r->errors |= BAD_SETUP;
        return;
    }
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
        SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_SET_INTR_BREAK;
    sca_regs[0] = SWD_PRIME_LOCAL;
    sca_regs[1] = SWD_PRIME;
    const struct swd_case shape = {.bytes = r->width, .gap = length ? 0 : r->gap};
    struct swd_row witness = {.kind = SWQ_HEAD, .active = r->active, .clock.mode = SWD_IRQ};
    if (!swf_stage(r, &shape, &witness, writes, pad, p->magic)) {
        r->errors |= BAD_SETUP;
        return;
    }

    swd_live = (struct swd_clock){.mode = SWD_IRQ};
    r->ri_before = *(volatile const uint32_t *)FOOTPRINT_RI;
    const void *const code = ACCU_SCRATCH(cache_pressure_code);
    typedef unsigned (*run_fn)(struct swd_clock *, const void *);
    if (((run_fn)(uintptr_t)code)(&swd_live, code)) {
        r->errors |= BAD_PHASE;
        return;
    }
    const struct swd_clock *const c = &swd_live;
    r->previous = c->previous;
    r->beam = c->beam;
    r->edge_lo = c->edge_lo;
    r->edge_hi = c->edge_hi;
    r->release_lo = c->release_lo;
    r->release_hi = c->release_hi;
    r->irq_last_lo = c->negative_lo;
    r->irq_last_hi = c->negative_hi;
    r->irq_lo = c->sample[0].lo;
    r->irq_hi = c->sample[0].hi;
    r->cause = c->sample[0].value;
    r->value = sca_dmem[SWF_SAMPLE / 4];
    r->after = sdc_sp();
    r->pending = *mi;
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    r->ri_after = *(volatile const uint32_t *)FOOTPRINT_RI;

    const unsigned local = r->active ? SWD_LOCAL1 + second_bytes : SWD_LOCAL0 + r->width;
    const uint32_t dram = r->active ? SWD_SECOND + second_bytes : SWD_BASE + r->width;
    const bool mem_ok = r->after.mem == local ||
        (!r->active && (writes & SWI_MEM) && r->after.mem == SWD_LOCAL1);
    const bool dram_ok = r->after.dram == dram ||
        (!r->active && (writes & SWI_DRAM) && r->after.dram == SWD_SECOND);
    if ((r->after.status & 15u) != 3 || r->after.pc != p->break_pc + 4 ||
        !mem_ok || !dram_ok || r->after.rd != 0xff8 || r->after.wr != 0xff8)
        r->errors |= SCA_BAD_SP;
    if ((p->magic == SWP_MAGIC || p->magic == SWS_MAGIC) && (r->after.status & (SP_STATUS_SIG0 | SP_STATUS_SIG1)) !=
        (SP_STATUS_SIG0 | SP_STATUS_SIG1))
        r->errors |= SCA_BAD_SP;
    if ((r->pending & (SCA_MI_SP | MI_DP)) != SCA_MI_SP || !(r->cause & 0x400))
        r->errors |= BAD_IRQ;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    fence();
    r->ack = *mi;
    if (r->ack & (SCA_MI_SP | MI_DP))
        r->errors |= BAD_IRQ;
    if (!pcr_parked() || !quiet() || (r->reg == SWF_SHAM ? r->value != SWF_SHAM_WORD : r->value > 1))
        r->errors |= BAD_DMA;
    if ((r->previous & 0x3fe) != SWD_LINE - 2 || (r->beam & 0x3fe) != SWD_LINE ||
        r->edge_hi - r->edge_lo >= 128 || r->release_hi - r->release_lo >= 64 ||
        r->release_lo - r->edge_hi < SWD_RELEASE_AGE ||
        r->release_lo - r->edge_hi >= SWD_RELEASE_AGE + 32 ||
        !r->irq_last_hi || r->irq_hi - r->irq_lo >= 128)
        r->errors |= BAD_PHASE;
    if (!(r->ri_before & r->ri_after & 0x20000) || vi[9] != p->vi_h || vi[10] != p->vi_v)
        r->errors |= BAD_SETUP;
    if (!(r->errors & SCA_BAD_SP)) {
        r->errors |= swd_payload(&witness, &shape, length ? SWG_MAX_WIDTH / 4 : SWD_LOCAL_WORDS, second_bytes);
        for (unsigned i = 0; i < 2; ++i) {
            r->ram_hash[i] = witness.ram_hash[i];
            r->local_hash[i] = witness.local_hash[i];
        }
    }
}

static SWF_CODE void swf_score_busy(struct accu_result *result, const struct swf_packet *p)
{
    const bool aperture = p->magic == SWP_MAGIC;
    const bool successor = p->magic == SWS_MAGIC;
    const unsigned cell = successor ? SWS_CELL : aperture ? SWP_CELL : SWG_CELL;
    for (unsigned start = 0; start < p->count; start += cell) {
        const struct swf_row *const rows = &p->rows[start];
        const unsigned which = rows[0].arm / cell;
        int32_t first, last;
        if (successor) {
            first = last = sws_shapes[which].clear;
        } else if (aperture) {
            const struct swp_bound *const reference = &swp_clear[rows[0].width == 176][which % SWP_CASES];
            first = reference->low;
            last = reference->high;
        } else {
            first = last = swg_clear[swg_width_index(which)];
        }
        int32_t lower = 0, upper = SWD_WINDOW;
        for (unsigned i = 0; i < cell; ++i) {
            if (rows[i].reg != SWF_BUSY)
                continue;
            const int32_t slot = rows[i].slot;
            if (rows[i].value && slot >= lower)
                lower = slot + 1;
            if (!rows[i].value && slot < upper)
                upper = slot;
        }
        /* Use the nearest supported bound when the sampled edge
           excludes the reference. Keep both directions if taps disagree. */
        const int32_t early = upper < first ? upper : first;
        const int32_t late = lower > last ? lower : last;
        accu_timing_check(result, early, first, last);
        accu_timing_check(result, late, first, last);
    }
}

static SWF_CODE void raster_sp_write_full_local(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);

    struct swf_packet *const p = &swf_report;
    struct swd_packet setup;
    const bool issue = profile == ACCU_RDP_PUBLICATION_SP_OUTGOING_ADDRESS_ISSUE;
    const bool length = profile == ACCU_RDP_PUBLICATION_SP_WRITE_LAST_GROUP;
    const bool aperture = profile == ACCU_RDP_PUBLICATION_SP_WRITE_ISSUE_APERTURE;
    const bool successor = profile == ACCU_RDP_PUBLICATION_SP_WRITE_SUCCESSOR_LENGTH;
    const unsigned magic = successor ? SWS_MAGIC : aperture ? SWP_MAGIC : length ? SWG_MAGIC : issue ? SWI_MAGIC : SWF_MAGIC;
    const unsigned per_visit = successor ? SWS_PER_VISIT : aperture ? SWP_PER_VISIT :
        length ? SWG_PER_VISIT : issue ? SWI_PER_VISIT : SWF_PER_VISIT;
    swd_header(&setup, magic, 0);
    *p = (struct swf_packet){
        .magic = magic, .version = 1, .count = VISITS * per_visit, .stride = sizeof(struct swf_row), .per_visit = per_visit,
        .first_rdram = SWD_BASE, .second_rdram = SWD_SECOND, .first_local = SWD_LOCAL0, .second_local = SWD_LOCAL1,
        .second_bytes = length || aperture || successor ? 0 : SWD_SECOND_BYTES,
        .sample_local = SWF_SAMPLE, .scan = PRESS_SCAN, .dpc = PRESS_COMMAND,
        .line = SWD_LINE, .release_age = SWD_RELEASE_AGE, .rsp_start = SWD_RSP_PC, .first_offer = setup.rsp_offer,
        .early_offer = setup.rsp_offer + 4 * (length ? 1 : SWF_FIRST_GAP),
        .late_offer = setup.rsp_offer + 4 * (length ? 2 : SWF_SECOND_GAP),
        .save_pc = setup.rsp_break, .break_pc = setup.rsp_break + 4,
        .cpu = setup.cpu, .cpu_release = setup.cpu_release, .cpu_irq = setup.cpu_irq,
    };
    if (!swd_prepare(&setup)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    p->scan_hash = setup.scan_hash;
    p->vi_control = vi[0];
    p->vi_origin = vi[1];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    p->vi_width = vi[2];
    p->vi_x = vi[12];
    p->vi_y = vi[13];
    if (p->vi_control != VI_CONTROL || p->vi_origin != PRESS_SCAN || p->vi_h ||
        p->vi_v != V_WINDOW || p->vi_width != PRESS_WIDTH || p->vi_x != 512 || p->vi_y != 1024) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < per_visit; ++i) {
            struct swf_row *const r = &p->rows[p->complete++];
            *r = (struct swf_row){.visit = visit};
            const unsigned arm = visit ? per_visit - 1 - i : i;
            unsigned writes = SWI_BOTH;
            int pad = -1;
            if (successor) {
                sws_key(r, arm);
                pad = 0;
            } else if (aperture)
                writes = swp_key(r, arm, &pad);
            else if (length) {
                swg_key(r, arm);
                writes = 0;
                pad = 0;
            } else if (issue)
                writes = swi_key(r, arm, &pad);
            else
                swf_key(r, arm);
            swf_trial(r, p, writes, pad);
            p->flags |= r->errors;
            if (r->errors & (BAD_SETUP | SCA_BAD_SP | BAD_IRQ))
                goto done;
        }
    if (hash(sca_ram(PRESS_SCAN), PRESS_PIXELS / 2) != p->scan_hash)
        p->flags |= BAD_RENDER;
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct swf_packet, rows) + p->complete * sizeof(struct swf_row));
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
    if ((length || aperture || successor) && !p->flags && p->complete == p->count)
        swf_score_busy(result, p);
}

#undef SWF_DATA
#undef SWF_CODE
