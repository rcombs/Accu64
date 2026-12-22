#define CUT_CODE __attribute__((noinline, section(".text.accu64.after_timing.index_rsp_cuts")))

enum {
    RSP_CUT_MAGIC = 0x44495232, RSP_CUT_INDEX = 1,
    RSP_CUT_DELAYS = 3, RSP_CUT_PHASES = 6, RSP_CUT_POPULATIONS = 2,
};
enum { CUT_SHAM, CUT_BUSY, CUT_DRAM, CUT_LEN, CUT_DATA,
       CUT_DRAM_NEXT, CUT_DRAM_FOUR, CUT_LEN_NEXT, CUT_DRAM_SIX, CUT_DRAM_EIGHT,
       CUT_DRAM_TWELVE, CUT_DRAM_SIXTEEN, CUT_LEN_EIGHT, CUT_DATA_TWELVE, CUT_OBSERVERS,
       CUT_CLOCK = CUT_DRAM_NEXT * 2, CUT_SWEEP_ARMS = CUT_CLOCK + 1,
       CUT_PHASE_ARMS = CUT_OBSERVERS * 2,
       CUT_SWEEP_ROWS = RSP_CUT_POPULATIONS * RSP_CUT_DELAYS * CUT_SWEEP_ARMS,
       CUT_ISOLATED_ROWS = RSP_CUT_PHASES * CUT_PHASE_ARMS,
       CUT_ROWS = CUT_SWEEP_ROWS + CUT_ISOLATED_ROWS,
       BAD_RSP_CUT = 128 };
static const unsigned cut_delays[RSP_CUT_DELAYS] = {84, 88, 92};
/* BUSY, DRAM and LEN occupy their original positions after SIG0. A
   local LW probes the first destination word at the DRAM slot. */
static const struct { unsigned offset, opcode; } rsp_cuts[CUT_OBSERVERS] = {
    {0, 0x340f5a5a}, {0, 0x400f3000}, {1, 0x400f0800}, {2, 0x400f1000},
    {1, 0x8c0f0000 | INDEX_RSP_LOCAL},
    {2, 0x400f0800}, {3, 0x400f0800}, {3, 0x400f1000},
    {5, 0x400f0800}, {7, 0x400f0800}, {11, 0x400f0800}, {15, 0x400f0800},
    {7, 0x400f1000}, {11, 0x8c0f0000 | INDEX_RSP_LOCAL},
};

struct index_rsp_cut {
    struct index_rsp_trial trial;
    uint32_t observer, shift, before_mem, before_dram, before_len, terminal_pc;
    uint32_t anchor[2], release_next;
};
struct index_rsp_cut_report {
    uint32_t magic, version, ready, failed, tv, complete, base, screen_bus, local;
    uint32_t vi[VI_REGS], offer_pc, first_cut_pc, end_pc;
    struct index_rsp_cut rows[VISITS][CUT_ROWS];
};
#define index_rsp_cut_packet (*(struct index_rsp_cut_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct index_rsp_cut) == 312 &&
               offsetof(struct index_rsp_cut_report, rows) == 104 &&
               sizeof index_rsp_cut_packet <= ACCU_probe_packet_BYTES, "RSP cuts RAW layout");

extern const uint32_t index_rsp_cut_tail[], index_rsp_cut_slots[], index_rsp_cut_end[];
extern void accu_index_rsp_cut_release(volatile struct rsp_interval *, volatile uint32_t *, unsigned);

static CUT_CODE bool prime_index_rsp_cut(uint32_t source)
{
    const unsigned local = 0x440;
    /* Use a distinct qword so an old readback cannot look like the
       tested source or its terminal cursor. */
    index_sp[0] = local;
    index_sp[1] = source + LINE_BYTES;
    index_sp[2] = 7;
    const uint32_t start = TICKS_READ();
    do {
        if (!(index_sp[4] & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)))
            return index_sp[0] == local + 8 && index_sp[1] == source + LINE_BYTES + 8 &&
                   index_sp[2] == 0xff8 && index_dmem[local / 4] == INITIAL_WORD &&
                   index_dmem[local / 4 + 1] == neighbor(0, RSP_CUT_INDEX + 1, 1);
    } while (TICKS_READ() - start < 20000);
    return false;
}

static CUT_CODE unsigned measure_index_rsp_cut(volatile struct index_rsp_cut *row, unsigned *last_slot)
{
    volatile struct index_rsp_trial *const r = &row->trial;
    const bool sweep = r->dirty && r->mode != INDEX_RSP_CLOCK;
    if (!setup_index_rsp(r, sweep))
        return BAD_DEVICE;
    if (!r->dirty && !prime_index_rsp_cut(r->source))
        return BAD_DEVICE;
    volatile const struct bank *const backing = UncachedAddr(&bank_low);
    const unsigned first = index_rsp_offer - index_rsp_program + 1 +
                           (index_rsp_cut_slots - index_rsp_cut_tail);
    const unsigned slot = first + rsp_cuts[row->observer].offset;
    index_imem[*last_slot] = *last_slot == first ? rsp_cuts[CUT_SHAM].opcode : 0;
    index_imem[slot] = rsp_cuts[row->observer].opcode;
    *last_slot = slot;
    sync_bus();
    row->before_mem = index_sp[0];
    row->before_dram = index_sp[1];
    row->before_len = index_sp[2];

    if (sweep) {
        if (accu_dcache_index_rsp_work(UncachedAddr(plan), &r->trace.cpu, UncachedAddr(&config)))
            return BAD_PHASE;
        const volatile struct trace *const t = &r->trace.cpu;
        const uint32_t tag = r->dirty > RSP_CUT_INDEX ? DIRTY_TAG : BACKING_TAG;
        r->guard_errors = verify_bank(backing, 0, LEADING, r->dirty);
        if (t->pre_cache_errors || t->pre_back_errors || t->writeback_errors || t->invalid_errors ||
            t->read_value != (tag ^ r->index))
            return BAD_DATA;
    } else if (r->mode == INDEX_RSP_CLOCK) {
        if (!clock_rsp_read(r))
            return BAD_PHASE;
    } else {
        if (!wait_index_rsp_edge(&r->trace.cpu))
            return BAD_PHASE;
        accu_index_rsp_cut_release(&r->trace.release, row->anchor, row->shift);
        r->trace.halt = TICKS_READ();
        const uint32_t anchor_half = row->anchor[1] - row->anchor[0];
        const uint32_t release_half = row->release_next - r->trace.release.lo;
        if (anchor_half > 1 || release_half > 1 ||
            2 * (r->trace.release.lo - row->anchor[0]) + release_half - anchor_half != 4 + row->shift)
            return BAD_PHASE;
    }

    row->terminal_pc = *index_pc;
    const unsigned faults = read_rsp_result(r, sweep);
    const uint32_t old = BACKING_TAG ^ r->index;
    const uint32_t newer = DIRTY_TAG ^ r->index;
    if (!sweep && (backing->line[r->index][0] != old ||
                   backing->line[r->index][1] != neighbor(0, r->index, 1)))
        return BAD_RSP_DATA;
    if (row->terminal_pc != (first + (index_rsp_cut_end - index_rsp_cut_slots)) * 4 ||
        (r->after.sp & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) || r->sp_len != r->rsp[6] ||
        (r->mode != INDEX_RSP_SHAM && r->sp_len != 0xff8) ||
        (r->copied[0] == newer && r->dirty <= RSP_CUT_INDEX))
        return faults | BAD_RSP_EDGE;

    const uint32_t sample = r->rsp[1];
    const bool active = r->mode != INDEX_RSP_SHAM;
    bool valid;
    switch (row->observer) {
    case CUT_SHAM: valid = sample == 0x5a5a; break;
    case CUT_BUSY: valid = sample <= (unsigned)active; break;
    case CUT_DRAM:
    case CUT_DRAM_NEXT:
    case CUT_DRAM_FOUR:
    case CUT_DRAM_SIX:
    case CUT_DRAM_EIGHT:
    case CUT_DRAM_TWELVE:
    case CUT_DRAM_SIXTEEN:
        valid = sample == row->before_dram || (active && (sample == r->source || sample == r->source + 8));
        break;
    case CUT_LEN:
    case CUT_LEN_NEXT:
    case CUT_LEN_EIGHT:
        valid = sample == row->before_len || (active && (sample == 0 || sample == 7 || sample == 0xff8));
        break;
    case CUT_DATA:
    case CUT_DATA_TWELVE:
        valid = sample == INDEX_RSP_GUARD || (active && sample == r->copied[0]);
        break;
    default: valid = false; break;
    }
    return faults | (valid ? 0 : BAD_RSP_CUT);
}

static CUT_CODE void test_index_rsp_cuts(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&index_rsp_cut_packet, 0, sizeof index_rsp_cut_packet);
    data_cache_hit_writeback_invalidate(&index_rsp_cut_packet, sizeof index_rsp_cut_packet);
    volatile struct index_rsp_cut_report *const p = UncachedAddr(&index_rsp_cut_packet);
    p->magic = RSP_CUT_MAGIC;
    p->version = 1;
    p->tv = get_tv_type();
    p->base = PhysicalAddr(bank_low.line);
    p->screen_bus = PhysicalAddr(screen);
    p->local = INDEX_RSP_LOCAL;
    const unsigned offer = index_rsp_offer - index_rsp_program;
    const unsigned tail = offer + 1;
    const unsigned first = tail + (index_rsp_cut_slots - index_rsp_cut_tail);
    const unsigned end = tail + (index_rsp_cut_end - index_rsp_cut_tail);
    p->offer_pc = offer * 4;
    p->first_cut_pc = first * 4;
    p->end_pc = end * 4;
    if (ai[AI_LEN] || (ai[AI_STATUS] & 0xc0000000u)) {
        p->failed = BAD_DEVICE;
    } else if (!configure_video(p->vi, BLANK)) {
        p->failed = BAD_VIDEO;
    } else {
        for (unsigned i = 0; i < tail; ++i)
            index_imem[i] = index_rsp_program[i];
        for (unsigned i = tail; i < end; ++i)
            index_imem[i] = index_rsp_cut_tail[i - tail];
        unsigned last_slot = first;
        for (unsigned visit = 0; visit < VISITS && !p->failed; ++visit) {
            for (unsigned i = 0; i < CUT_ROWS && !p->failed; ++i) {
                const unsigned cell = visit ? CUT_ROWS - 1 - i : i;
                const bool isolated = cell >= CUT_SWEEP_ROWS;
                const unsigned arm = isolated ? cell - CUT_SWEEP_ROWS : cell;
                const unsigned visit_mode = isolated ? arm % CUT_PHASE_ARMS : arm % CUT_SWEEP_ARMS;
                const bool clock = !isolated && visit_mode == CUT_CLOCK;
                volatile struct index_rsp_cut *const row = &p->rows[visit][cell];
                volatile struct index_rsp_trial *const r = &row->trial;
                r->sequence = visit * CUT_ROWS + i + 1;
                r->mode = clock ? INDEX_RSP_CLOCK : visit_mode % 2;
                row->observer = clock ? CUT_SHAM : visit_mode / 2;
                row->shift = isolated ? arm / CUT_PHASE_ARMS : 0;
                r->dirty = isolated ? 0 : 1 + arm / (RSP_CUT_DELAYS * CUT_SWEEP_ARMS);
                r->index = RSP_CUT_INDEX;
                r->delay = isolated ? cut_delays[1] : cut_delays[arm / CUT_SWEEP_ARMS % RSP_CUT_DELAYS];
                r->source = p->base + r->index * LINE_BYTES;
                r->failure = measure_index_rsp_cut(row, &last_slot);
                p->failed |= r->failure;
                p->complete += !r->failure;
            }
        }
    }
    p->ready = 1;
    sync_bus();
    accu_probe_capture(PROBE_ID, &index_rsp_cut_packet, sizeof index_rsp_cut_packet);
    accu_exact(result, p->failed, 0);
}

#undef CUT_CODE
