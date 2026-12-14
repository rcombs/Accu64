/* #396's incoming row, counted loop and queued write with a Cause-only
 * endpoint observer and independent one-shot halted cursor visits. */
#define TURN_CODE __attribute__((section(".text.accu64.after_scopes.final.52.imem_turn")))
#define TURN_DATA __attribute__((section(".rodata.accu64.after_scopes.final.52.imem_turn")))

enum {
    TURN_MAGIC = 0x494d5431, TURN_VISITS = 2, TURN_COUNT = 2,
    TURN_SETUP = 1, TURN_APERTURE = 2, TURN_MARKER = 4, TURN_QUEUE = 8,
    TURN_DRAIN = 16, TURN_PAYLOAD = 32, TURN_ACK = 64,
};
enum { TURN_DRY, TURN_ACTIVE, TURN_HALTED };
static const uint16_t turn_cuts[] TURN_DATA = {6400, 7296, 8192, 9984};
enum { TURN_RUNS = TURN_COUNT * 2 * 2, TURN_CUTS = sizeof turn_cuts / sizeof *turn_cuts,
       TURN_ROWS = TURN_VISITS * (TURN_RUNS + TURN_CUTS) };

struct imem_turn_row {
    uint32_t visit, mode, count, flags;
    struct imem_turn_clock clock;
    uint32_t handoff_status, handoff_dram, raw_mi;
    uint32_t cursor, counter, full, completion, promotion, drain_lo, drain_hi;
    uint32_t final_mem, final_dram, final_status, pc, ack, len, wr_len;
    uint32_t first, last, ri_after;
    uint32_t pre_mi, pre_dpc, ai_len, ai_status, pi_status, si_status;
};

struct imem_turn_packet {
    uint32_t magic, stride, count, flags, source, successor, end;
    uint32_t worker_rd, worker_marker, worker_cursor, worker_wr;
    uint32_t cpu_release, cause_tap, dram_tap;
    uint32_t h_start, v_start, control, initial_mask;
    struct imem_turn_row rows[TURN_ROWS];
};
#define TURN (*(struct imem_turn_packet *)ACCU_SCRATCH(probe_packet))
#define TURN_PC(label) (PROGRAM_OFFSET + (uint32_t)(accu_imem_turn_##label - accu_imem_turn_begin) * 4)
#define TURN_WORD(label) (accu_imem_turn_##label - accu_imem_turn_begin)
_Static_assert(offsetof(struct imem_turn_packet, rows) == 72 && sizeof TURN <= ACCU_probe_packet_BYTES,
               "IMT1 packet layout");
_Static_assert(sizeof(struct imem_turn_clock) == 48 && offsetof(struct imem_turn_clock, lo) == 32,
               "IMT1 clock ABI");
ACCU_SCRATCH_CHECK(imem_turn_code, 512, 32);
ACCU_SCRATCH_CHECK(imem_turn_clock, sizeof(struct imem_turn_clock), 16);
ACCU_SCRATCH_BEFORE(imem_turn_code, imem_turn_clock);
ACCU_SCRATCH_BEFORE(imem_turn_clock, probe_packet);

extern const uint32_t accu_imem_turn_begin[], accu_imem_turn_end[];
extern const uint32_t accu_imem_turn_signal_word[], accu_imem_turn_count[];
extern const uint32_t accu_imem_turn_read[], accu_imem_turn_marker[];
extern const uint32_t accu_imem_turn_cursor[], accu_imem_turn_write[];
extern const uint32_t accu_imem_turn_clock[], accu_imem_turn_clock_end[];
extern const uint32_t accu_imem_turn_release[], accu_imem_turn_cause_tap[], accu_imem_turn_dram_tap[];
static volatile const uint32_t *const turn_ri = (void *)0xa4700010u;

static TURN_CODE void imem_turn_restore(void)
{
    *vi_control = 0;
    accu_wrapping_imem_restore();
    uint32_t mask = 0x555;
    for (unsigned n = 0; n < 6; ++n)
        mask ^= ((TURN.initial_mask >> n) & 1u) * (3u << (n * 2));
    *mi_mask = mask;
    restore_beam_vi();
}

static TURN_CODE bool imem_turn_quiet(struct imem_turn_row *r)
{
    volatile const uint32_t *const ai = (void *)0xa4500000u;
    volatile const uint32_t *const pi = (void *)0xa4600000u;
    volatile const uint32_t *const si = (void *)0xa4800000u;
    r->pre_mi = *mi_irq;
    r->pre_dpc = irq_dpc[IRQ_DPC_STATUS];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->pi_status = pi[4];
    r->si_status = si[6];
    return !(r->pre_mi & 0x2fu) && !(r->pre_dpc & 0x740u) &&
           !r->ai_len && !(r->ai_status & 0xc0000000u) &&
           !(r->pi_status & 3u) && !(r->si_status & 3u);
}

static TURN_CODE void imem_turn_stage(unsigned mode, unsigned count)
{
    uint32_t code[PROGRAM_WORDS + 8];
    const unsigned words = accu_imem_turn_end - accu_imem_turn_begin;
    memcpy(code, accu_imem_turn_begin, words * 4);
    code[TURN_WORD(count)] = (code[TURN_WORD(count)] & 0xffff0000u) | count;
    if (mode == TURN_DRY) {
        code[TURN_WORD(read)] = 0;
        code[TURN_WORD(write)] = 0;
    } else if (mode == TURN_HALTED) {
        code[TURN_WORD(signal_word)] = (code[TURN_WORD(signal_word)] & 0xffff0000u) | SP_STOP;
        code[TURN_WORD(count)] = code[TURN_WORD(marker)];
        code[TURN_WORD(count) + 1] = 0;
    }
    stage_wrapping_imem(code, words, 0, words, 0);
}

static TURN_CODE bool imem_turn_collect(struct imem_turn_row *r)
{
    const bool active = r->mode == TURN_ACTIVE, halted = r->mode == TURN_HALTED;
    const uint32_t terminal = active ? TURN.successor + IQ_BYTES : TURN.end;
    const uint32_t limit = TICKS_FROM_MS(20);
    uint32_t status = r->handoff_status, cursor = r->handoff_dram;
    do {
        r->drain_lo = progress_count() - r->clock.release;
        status = sp_registers[STATUS];
        cursor = sp_registers[DRAM_ADDR];
        r->drain_hi = progress_count() - r->clock.release;
        if (active && (status & SP_DMA_FLAGS) == SP_STATUS_DMA_BUSY &&
            cursor - TURN.successor < IQ_BYTES && !r->promotion)
            r->promotion = cursor;
        if (!(status & SP_DMA_FLAGS) && (r->mode == TURN_DRY || cursor == terminal))
            break;
    } while (r->drain_hi < limit);
    r->final_mem = sp_registers[MEM_ADDR];
    r->final_dram = cursor;
    r->len = sp_registers[READ_LEN];
    r->wr_len = sp_registers[WRITE_LEN];
    if ((status & SP_DMA_FLAGS) || (r->mode != TURN_DRY && cursor != terminal)) {
        r->flags |= TURN_DRAIN;
        return false;
    }
    if (!halted)
        sp_registers[STATUS] = SP_WSTATUS_SET_SIG0;
    while (!(sp_registers[STATUS] & SP_HALT) && progress_count() - r->clock.release < limit) {}
    r->final_status = sp_registers[STATUS];
    r->pc = *sp_pc;
    r->raw_mi = *mi_irq;
    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    r->ack = *mi_irq;
    r->ri_after = *turn_ri;
    r->full = sp_dmem[0x108 / 4];
    r->completion = sp_dmem[0x10c / 4];
    r->cursor = sp_dmem[0x110 / 4];
    r->counter = sp_dmem[0x114 / 4];

    const uint32_t stop = halted ? SP_HALT : SP_HALT | SP_BROKE;
    const uint32_t pc = halted ? TURN_PC(count) + 4 : TURN_PC(end);
    const uint32_t pending = r->pre_mi & 0x10u; /* Keep an idle loader's MI.PI latch. */
    if ((r->pc != pc && (!halted || r->pc != pc + 4)) ||
        (r->final_status & (SP_HALT | SP_BROKE | SP_DMA_FLAGS | SP_INTR_ON_BREAK)) != stop ||
        (r->raw_mi & 0x3f) != (pending | (halted ? 0u : 1u)) || (r->ack & 0x3f) != pending)
        r->flags |= TURN_ACK;
    if (!halted && (r->counter || r->completion != TURN.successor))
        r->flags |= TURN_MARKER;
    const int bytes = max_imem_bytes(TURN.source, halted ? r->clock.value : r->cursor);
    const bool incoming_position = bytes > 0 && bytes < MAX_IMEM_ROWS * PROGRESS_WIDTH;
    if (active && (r->full != 1 || r->len != 0xff8 || r->wr_len != 0xff8 ||
                   r->final_mem != 0x1000 || !r->promotion || !incoming_position))
        r->flags |= TURN_QUEUE;
    if (halted && (r->full != UINT32_MAX || r->completion != UINT32_MAX || r->len != ((PROGRESS_SKIP << 20) | 0xff8u) ||
                   r->final_mem != 0x1000 || !incoming_position))
        r->flags |= TURN_QUEUE;
    if (r->mode == TURN_DRY && r->full)
        r->flags |= TURN_QUEUE;

    const uint32_t *const incoming = max_imem_source +
        (r->mode == TURN_DRY ? 0 : (MAX_IMEM_ROWS - 1) * PROGRESS_STRIDE / 4);
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        if (sp_imem[i] != incoming[i])
            r->flags |= TURN_PAYLOAD;
    if (active) {
        if (!imem_queue_output_matches(TURN.successor, &r->first, &r->last))
            r->flags |= TURN_PAYLOAD;
    } else {
        volatile const uint32_t *const output = scratch_uncached(TURN.successor);
        r->first = output[0];
        r->last = output[IQ_BYTES / 4 - 1];
        for (int i = -2; i < IQ_BYTES / 4 + 2; ++i)
            if (output[i] != 0x5a5a5a5au)
                r->flags |= TURN_PAYLOAD;
    }
    return true;
}

static TURN_CODE bool imem_turn_trial(struct imem_turn_row *r)
{
    if (!imem_turn_quiet(r)) {
        r->flags = TURN_SETUP;
        return false;
    }
    imem_queue_output_init();
    volatile uint32_t *const mail = sp_dmem + 0x100 / 4;
    mail[0] = TURN.source;
    mail[1] = TURN.successor;
    for (unsigned i = 2; i < 6; ++i)
        mail[i] = UINT32_MAX;
    sp_dmem[0xfc0 / 4] = 0;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        sp_imem[i] = max_imem_source[i];
    *sp_pc = PROGRAM_OFFSET;
    *vi_control = BRANCH_VI_CONTROL;
    sync_access();

    struct imem_turn_clock *const clock = (void *)ACCU_SCRATCH(imem_turn_clock);
    *clock = r->clock;
    void *const code = ACCU_SCRATCH(imem_turn_code);
    ((void (*)(struct imem_turn_clock *, void *))code)(clock, code);
    r->clock = *clock;
    if (!clock->handoff || (clock->beam & 0x3feu) != BRANCH_PHASE ||
        clock->release - clock->edge_hi > 192 || !(clock->refresh & (1u << 17)) || *vi_control) {
        r->flags = TURN_APERTURE;
        return false;
    }
    if (clock->observer == IT_CAUSE && (!(clock->value & 0x400u) ||
        clock->hi - clock->release > clock->target || !clock->lo))
        r->flags |= TURN_MARKER;
    if (clock->observer == IT_DRAM &&
        (clock->lo - clock->release < clock->target || clock->lo - clock->release > clock->target + 32))
        r->flags |= TURN_APERTURE;

    r->handoff_status = sp_registers[STATUS];
    r->handoff_dram = sp_registers[DRAM_ADDR];
    const unsigned expected[] = {0, SP_DMA_FLAGS, SP_HALT | SP_STATUS_DMA_BUSY};
    if ((r->handoff_status & (SP_DMA_FLAGS | SP_HALT | SP_BROKE)) != expected[r->mode] ||
        !!(r->handoff_status & SP_STATUS_SIG1) != (r->mode != TURN_HALTED))
        r->flags |= TURN_QUEUE;
    return imem_turn_collect(r);
}

struct imem_turn_span { int32_t lo, hi; };

static TURN_CODE struct imem_turn_span imem_turn_difference(struct imem_turn_span end,
                                                            struct imem_turn_span start)
{
    return (struct imem_turn_span){end.lo - start.hi, end.hi - start.lo};
}

static TURN_CODE void imem_turn_score(void)
{
    for (unsigned v = 0; v < TURN_VISITS; ++v) {
        struct imem_turn_span edge[2][TURN_COUNT] = {0};
        for (unsigned i = 0; i < TURN_RUNS + TURN_CUTS; ++i) {
            const struct imem_turn_row *const r = &TURN.rows[v * (TURN_RUNS + TURN_CUTS) + i];
            if (r->clock.observer == IT_CAUSE) {
                edge[r->mode][r->count / 128 - 1] = (struct imem_turn_span){
                    (int32_t)(r->clock.lo - r->clock.release), (int32_t)(r->clock.hi - r->clock.release),
                };
            }
        }
        const struct imem_turn_span dry = imem_turn_difference(edge[TURN_DRY][1], edge[TURN_DRY][0]);
        const struct imem_turn_span active = imem_turn_difference(edge[TURN_ACTIVE][1], edge[TURN_ACTIVE][0]);
        const struct imem_turn_span initial = imem_turn_difference(edge[TURN_ACTIVE][0], edge[TURN_DRY][0]);
        const struct imem_turn_span extra = imem_turn_difference(active, dry);
        /* Compare independently sampled elapsed brackets in Count. */
        accu_timing_overlaps(dry.lo, dry.hi, 360, 410);
        accu_timing_overlaps(initial.lo, initial.hi, 1150, 1230);
        accu_timing_overlaps(extra.lo, extra.hi, 1050, 1160);
    }
}

static TURN_CODE void imem_turn_run(struct accu_result *result)
{
    TURN.magic = TURN_MAGIC;
    TURN.stride = sizeof(struct imem_turn_row);
    TURN.count = TURN.flags = 0;
    const uint32_t saved_mask = *mi_mask;
    if (!claim_rsp(result, &restore.state))
        return;
    max_imem_source = accu_expansion_workspace(ACCU_EXPANSION_BASE + 16, MAX_IMEM_SPAN + 8);
    if (!max_imem_source) {
        accu_skip(result, 2);
        return;
    }
    const unsigned regs[] = {7, 8, 9, 10, 11, 12};
    const size_t image = (accu_imem_turn_clock_end - accu_imem_turn_clock) * 4;
    if (accu_imem_turn_end - accu_imem_turn_begin > PROGRAM_WORDS + 8 ||
        image > ACCU_imem_turn_code_BYTES || get_tv_type() != TV_NTSC ||
        !save_wrapping_imem(regs, sizeof regs / sizeof *regs, 0, 0x100, 6)) {
        TURN.flags = TURN_SETUP;
        goto done;
    }
    save_data(sp_dmem + 0xfc0 / 4, 1);
    restore.restore_signals = (SP_WSTATUS_CLEAR_SIG0 << !!(restore.state.status & SP_STATUS_SIG0)) |
                              (SP_WSTATUS_CLEAR_SIG1 << !!(restore.state.status & SP_STATUS_SIG1));
    TURN.initial_mask = saved_mask;
    configure_branch_beam(imem_turn_restore);
    *mi_mask = 0x556;
    vi_control[4] = 0;  /* Acknowledge the previous VI compare before the new field. */
    vi_control[10] = 0x03ff0000;
    sync_access();
    if (!wait_beam_line(BRANCH_PHASE) || !wait_beam_line(0) || !wait_beam_line(2)) {
        TURN.flags = TURN_APERTURE;
        goto done;
    }

    TURN.source = (uintptr_t)max_imem_source & 0x007fffffu;
    TURN.successor = TURN.source + IQ_OFFSET;
    TURN.end = TURN.source + MAX_IMEM_SPAN;
    TURN.worker_rd = TURN_PC(read);
    TURN.worker_marker = TURN_PC(marker);
    TURN.worker_cursor = TURN_PC(cursor);
    TURN.worker_wr = TURN_PC(write);
    TURN.h_start = vi_control[9];
    TURN.v_start = vi_control[10];
    TURN.control = *vi_control;
    void *const code = ACCU_SCRATCH(imem_turn_code);
    accu_install_code(code, accu_imem_turn_clock, image);
    TURN.cpu_release = (uintptr_t)code + (accu_imem_turn_release - accu_imem_turn_clock) * 4;
    TURN.cause_tap = (uintptr_t)code + (accu_imem_turn_cause_tap - accu_imem_turn_clock) * 4;
    TURN.dram_tap = (uintptr_t)code + (accu_imem_turn_dram_tap - accu_imem_turn_clock) * 4;

    unsigned last_mode = 0, last_count = 0;
    for (unsigned v = 0; v < TURN_VISITS; ++v) {
        for (unsigned i = 0; i < TURN_RUNS + TURN_CUTS; ++i) {
            const unsigned slot = v ? TURN_RUNS + TURN_CUTS - 1 - i : i;
            const unsigned mode = slot < TURN_RUNS ? TURN_DRY + (slot / 4) : TURN_HALTED;
            const unsigned count = mode == TURN_HALTED ? 0 : 128 * (1 + (slot / 2) % 2);
            if (mode != last_mode || count != last_count)
                imem_turn_stage(mode, count);
            last_mode = mode;
            last_count = count;
            struct imem_turn_row *const r = &TURN.rows[TURN.count++];
            *r = (struct imem_turn_row){.visit = v, .mode = mode, .count = count};
            if (mode == TURN_HALTED) {
                r->clock.observer = IT_DRAM;
                r->clock.target = turn_cuts[slot - TURN_RUNS];
            } else if (slot & 1u) {
                r->clock.observer = IT_CAUSE;
                r->clock.target = IT_HANDOFF - 128;
            }
            const bool complete = imem_turn_trial(r);
            TURN.flags |= r->flags;
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact(result, TURN.flags, 0);
    if (!TURN.flags)
        imem_turn_score();
    const size_t used = offsetof(struct imem_turn_packet, rows) + TURN.count * sizeof TURN.rows[0];
    data_cache_hit_writeback(&TURN, used);
    accu_probe_capture(SP_IMEM_CURSOR_ID, &TURN, used);
}

TURN_CODE __attribute__((noipa)) void accu_rsp_imem_cursor_select(struct accu_result *r)
{
    if (accu_memory_map_argument() == SP_IMEM_TURN_SCOPE) {
        imem_cursor_runs[0][0].source = 0;
        imem_turn_run(r);
    } else {
        accu_rsp_imem_cursor(r);
    }
}
