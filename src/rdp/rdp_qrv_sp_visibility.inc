/* Included only by the QRV2 owner, so the generated scene is shared. */
#include "rdp_qrv_sp_layout.h"
#include "test_policy.h"

enum { QSV_ID = 2838, QSV_MAGIC = 0x51525633, QSV_ROW = 24 };
enum { PARKED_CPU, SHAM_CPU, PEER_CPU, SP_BEFORE, SP_AFTER, SP_DRAIN, QSV_ARMS };
enum {
    QSV_EARLY = 4256, QSV_LATE = 5408, QSV_MIDDLE = 4688,
    QSV_BAD_SP = 32, QSV_BAD_CLOCK = 64, QSV_BAD_VISIBILITY = 128,
    QSV_MI_SP = 1,
    QSV_BG_WORD = BG * 0x10001u, QSV_SENTINEL = 0x68b9572du,
    QSV_SIG = SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2,
    QSV_CLEAR_SIG = SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2,
    QSV_PEER = MARK(FIRST_X, QSV_ROW, TRI_WIDTH + 8),
};
static const uint32_t qsv_marker[] = {
    MARK(FIRST_X, QSV_ROW, SAMPLE_X), MARK(FIRST_X, QSV_ROW, 88),
};
static const uint16_t qsv_ages[] = {
    QSV_EARLY, 4480, 4528, 4544, 4560, 4576, 4592, 4608, 4624, 4640, 4656,
    4672, 4688, 4704, 4720, 4736, 4752, 4768, 4784, 4832, 4960, QSV_LATE,
};
struct qsv_plan { uint16_t age; uint8_t lane, arm; };
static const struct qsv_plan qsv_compact[] = {
    {QSV_EARLY, 0, SP_DRAIN},
    {QSV_MIDDLE, 0, SP_DRAIN}, {QSV_MIDDLE, 1, SP_DRAIN},
    {QSV_LATE, 1, SP_DRAIN},
};
enum { QSV_COHORT = 2 * LEN(qsv_ages) * QSV_ARMS, QSV_ROWS = 2 * QSV_COHORT };

struct qsv_clock {
    uint32_t start, end, unused[2], age, count, port, active, match;
    uint32_t prior_beam, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    struct cut release, cpu, sp_old, sp_new, dp_old, dp_new;
    uint32_t pad[12], done;
};

struct qsv_row {
    uint32_t visit, arm, lane, age, loops, source, flags;
    struct qsv_clock clock;
    uint32_t ri[2], vi_after, dpc, current, pending, ack;
    uint32_t sp_status, sp_pc, mem, dram, rd, wr;
    uint32_t guard[2], data[4], settled[4];
    uint32_t command_hash, color_hash, depth_hash, first_pixels, second_pixels, surface_guards;
};

struct qsv_header {
    uint32_t magic, version, count, completed, flags, stride, profile, per_visit;
    uint32_t start, end, color, depth, texture, scan, cpu, rsp, len_pc, lhu_pc, end_pc;
    uint32_t marker[2], peer, dest, phase, field, release_age, dp_age, horizontal;
};
struct qsv_packet {
    struct qsv_header header;
    struct qsv_row rows[QSV_ROWS];
};
#define QSV_PACKET (*(struct qsv_packet *)ACCU_SCRATCH(probe_packet))
#define QSV_LIVE (*(struct qsv_clock *)ACCU_SCRATCH(isolated_fill_live))
extern const uint32_t accu_qsv_code[], accu_qsv_end[], accu_qsv_offer[], accu_qsv_marker[];
extern const uint32_t accu_qsv_rsp[], accu_qsv_rsp_offer[], accu_qsv_rsp_break[], accu_qsv_rsp_end[];
static volatile uint32_t *const qsv_sp = (void *)0xa4040000;
static volatile uint32_t *const qsv_pc = (void *)0xa4080000;
static volatile uint32_t *const qsv_mask = (void *)0xa430000c;
static volatile uint32_t *const qsv_dmem = (void *)0xa4000000;
static volatile uint32_t *const qsv_imem = (void *)(0xa4001000 + QSV_IMEM);
static uint32_t qsv_saved_signals;

_Static_assert(sizeof(struct qsv_clock) == QDR_CLOCK_BYTES &&
               offsetof(struct qsv_clock, prior_beam) == QDR_EDGE &&
               offsetof(struct qsv_clock, release) == QSV_RELEASE &&
               offsetof(struct qsv_clock, cpu) == QSV_CPU &&
               offsetof(struct qsv_clock, sp_old) == QSV_SP_OLD &&
               offsetof(struct qsv_clock, sp_new) == QSV_SP_NEW &&
               offsetof(struct qsv_clock, dp_old) == QSV_DP_OLD &&
               offsetof(struct qsv_clock, dp_new) == QSV_DP_NEW &&
               offsetof(struct qsv_clock, done) == QDR_DONE &&
               sizeof(struct qsv_row) == 328 && offsetof(struct qsv_packet, rows) == 112 &&
               sizeof QSV_PACKET + 64 <= ACCU_probe_packet_BYTES, "QRV3 sampler and capture layout");
_Static_assert((QSV_PEER >> 11) == (MARK(FIRST_X, QSV_ROW, SAMPLE_X) >> 11) &&
               (QSV_PEER >> 11) == (MARK(FIRST_X, QSV_ROW, 88) >> 11) &&
               !(QSV_PEER & 7) && (QSV_DEST % 8) == 0 && QSV_DEST > 32 &&
               FIRST_X + TRI_WIDTH + 12 <= SECOND_X, "Disjoint same-page peer and DMEM guards");

static void qsv_restore(void)
{
    accu_probe_restore_rdp_sp_video();
    *sp_status = (qsv_saved_signals & SP_STATUS_SIG0 ? SP_WSTATUS_SET_SIG0 : SP_WSTATUS_CLEAR_SIG0) |
                 (qsv_saved_signals & SP_STATUS_SIG1 ? SP_WSTATUS_SET_SIG1 : SP_WSTATUS_CLEAR_SIG1) |
                 (qsv_saved_signals & SP_STATUS_SIG2 ? SP_WSTATUS_SET_SIG2 : SP_WSTATUS_CLEAR_SIG2);
    dma_barrier();
}

static void qsv_stage(const struct qsv_row *r)
{
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK | QSV_CLEAR_SIG;
    *qsv_pc = QSV_IMEM;
    qsv_imem[accu_qsv_rsp_offer - accu_qsv_rsp] = r->arm >= PEER_CPU ? *accu_qsv_rsp_offer : 0;
    qsv_dmem[0] = r->source;
    qsv_dmem[1] = r->loops;
    qsv_dmem[2] = SP_WSTATUS_SET_SIG0 | (r->arm == SP_BEFORE ? SP_WSTATUS_SET_INTR : 0);
    qsv_dmem[3] = SP_WSTATUS_SET_SIG1 | (r->arm == SP_AFTER ? SP_WSTATUS_SET_INTR : 0);
    qsv_dmem[4] = SP_WSTATUS_SET_SIG2 | (r->arm == SP_DRAIN ? SP_WSTATUS_SET_INTR : 0);
    qsv_dmem[QSV_DEST / 4 - 1] = QSV_SENTINEL;
    qsv_dmem[QSV_DEST / 4] = QSV_SENTINEL;
    qsv_dmem[QSV_DEST / 4 + 1] = ~QSV_SENTINEL;
    qsv_dmem[QSV_DEST / 4 + 2] = ~QSV_SENTINEL;
    dma_barrier();
}

static bool qsv_stamps(const struct qsv_row *r)
{
    const struct qsv_clock *const c = &r->clock;
    if (!c->done || (c->prior_beam & 0x3fe) != QDR_LINE - 2 || (c->beam & 0x3fe) != QDR_LINE ||
            c->edge_hi - c->edge_lo > 96 || c->offer_lo - c->edge_hi < QDR_END_AGE ||
            c->offer_hi - c->edge_hi > QDR_END_AGE + 64 || c->offer_hi - c->offer_lo > 64 ||
            c->release.lo - c->offer_hi < QSV_RELEASE_AGE ||
            c->release.hi - c->release.lo > 64 ||
            !c->dp_old.hi || (c->dp_old.value & MI_DP) || !(c->dp_new.value & MI_DP))
        return false;
    if (r->arm < SP_BEFORE)
        return c->cpu.hi && c->cpu.lo - c->offer_hi >= r->age && c->cpu.hi - c->cpu.lo <= 96;
    return c->sp_old.hi && !(c->sp_old.value & 0x400) && (c->sp_new.value & 0x400) &&
           c->sp_new.hi - c->sp_old.lo <= 32;
}

static void qsv_inspect(struct qsv_row *r)
{
    /* Validate both full planes after DP and SP retire. Scan them
       separately so their matching D-cache indices stay resident. */
    data_cache_hit_invalidate(cached(COLOR), PIXELS * 2);
    data_cache_hit_invalidate(cached(DEPTH), PIXELS * 2);
    const uint16_t *const color = cached(COLOR), *const depth = cached(DEPTH);
    uint32_t hc = 2166136261u, hz = hc;
    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            const uint16_t pixel = color[y * WIDTH + x];
            hc = (hc ^ pixel) * 16777619u;
            if (pixel == BG)
                continue;
            if (y >= Y && y < Y + TRI_ROWS && x >= FIRST_X && x < FIRST_X + TRI_WIDTH)
                ++r->first_pixels;
            else if (y >= Y && y < Y + TRI_ROWS && x >= SECOND_X && x < SECOND_X + TRI_WIDTH)
                ++r->second_pixels;
            else
                r->surface_guards |= 4;
        }
    }
    for (unsigned i = 0; i < PIXELS; ++i) {
        const uint16_t z = depth[i];
        hz = (hz ^ z) * 16777619u;
        if (z != Z)
            r->surface_guards |= 2;
    }
    const volatile uint16_t *const cg = uncached(COLOR - 32), *const zg = uncached(DEPTH - 32);
    for (unsigned i = 0; i < 16; ++i)
        if (cg[i] != GUARD || zg[i] != GUARD || cg[PIXELS + 16 + i] != GUARD || zg[PIXELS + 16 + i] != GUARD)
            r->surface_guards |= 1;
    r->color_hash = hc;
    r->depth_hash = hz;
    if (r->surface_guards || r->first_pixels != TRI_WIDTH * TRI_ROWS || r->second_pixels != TRI_WIDTH * TRI_ROWS)
        r->flags |= BAD_DRAW;
}

static void qsv_capture(struct qsv_row *r)
{
    if (!quiet()) {
        r->flags |= BAD_SETUP;
        return;
    }
    fill_surface(COLOR, BG);
    fill_surface(DEPTH, Z);
    if (!prime(modes[0])) {
        r->flags |= BAD_SETUP;
        return;
    }
    generate(false);
    r->command_hash = hash(uncached(START), WORDS);
    r->source = r->arm == PEER_CPU ? QSV_PEER : qsv_marker[r->lane] & ~7u;
    r->loops = (r->age - QSV_RELEASE_AGE - QSV_RSP_BIAS) / 3;
    qsv_stage(r);
    if (*qsv_mask != QSV_MI_SP || (C0_CAUSE() & 0x400) || (*mi_interrupt & (QSV_MI_SP | MI_DP))) {
        r->flags |= BAD_SETUP;
        return;
    }
    QSV_LIVE = (struct qsv_clock){
        .start = START, .end = END, .age = r->age, .active = r->arm != PARKED_CPU,
        .port = r->arm < SP_BEFORE ? (uintptr_t)uncached(qsv_marker[r->lane]) : 0,
    };
    r->ri[0] = *ri;
    ((void (*)(struct qsv_clock *, void *))CODE)(&QSV_LIVE, CODE);
    r->clock = QSV_LIVE;

    const bool drained = accu_rdp_wait_dp();
    r->vi_after = vi[4];
    r->dpc = dpc[DPC_STATUS];
    r->current = dpc[DPC_CURRENT];
    r->pending = *mi_interrupt;
    r->sp_pc = *sp_pc;
    r->sp_status = *sp_status;
    r->mem = qsv_sp[0];
    r->dram = qsv_sp[1];
    r->rd = qsv_sp[2];
    r->wr = qsv_sp[3];
    if (drained && !(r->dpc & IDLE_DPC) && (r->sp_status & 0xd) == SP_STATUS_HALTED)
        r->ri[1] = *ri;
    *mi_mode = 0x800;
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->ack = *mi_interrupt;

    if (!drained || (r->dpc & IDLE_DPC) || r->current != END ||
            dpc[DPC_START] != START || dpc[DPC_END] != END ||
            !(r->pending & MI_DP) || (r->ack & (QSV_MI_SP | MI_DP)))
        r->flags |= BAD_DP;
    const bool run = r->arm != PARKED_CPU;
    const unsigned pc = QSV_IMEM + (run ? 4 * (accu_qsv_rsp_break - accu_qsv_rsp + 1) : 0);
    const unsigned sp = SP_STATUS_HALTED | (run ? SP_STATUS_BROKE | QSV_SIG : 0);
    if (r->sp_pc != pc || (r->sp_status & (QSV_SIG | 0xf)) != sp ||
            !!(r->pending & QSV_MI_SP) != (r->arm >= SP_BEFORE) ||
            (r->arm >= PEER_CPU && (r->mem != QSV_DEST + 8 || r->dram != r->source + 8 ||
                                    r->rd != 0xff8 || r->wr != r->rd)))
        r->flags |= QSV_BAD_SP;
    if (!(r->ri[0] & r->ri[1] & 0x20000) || ((r->ri[0] ^ r->ri[1]) & ~0x10000u) ||
            vi[9] != 0x006c02ec || !qsv_stamps(r))
        r->flags |= QSV_BAD_CLOCK;
    if (r->flags & (BAD_DP | QSV_BAD_SP))
        return;

    r->guard[0] = qsv_dmem[QSV_DEST / 4 - 1];
    r->guard[1] = qsv_dmem[QSV_DEST / 4 + 2];
    const uint32_t words[] = {qsv_dmem[QSV_DEST / 4], qsv_dmem[QSV_DEST / 4 + 1]};
    const volatile uint16_t *const pixels = uncached(qsv_marker[r->lane] & ~7u);
    for (unsigned i = 0; i < LEN(r->data); ++i) {
        r->data[i] = (words[i / 2] >> (16 * (1 - i % 2))) & 0xffff;
        r->settled[i] = pixels[i];
        if (r->arm >= SP_BEFORE && r->data[i] != BG && r->data[i] != r->settled[i])
            r->flags |= BAD_PROBE;
    }
    if (r->guard[0] != QSV_SENTINEL || r->guard[1] != ~QSV_SENTINEL ||
            (r->arm < PEER_CPU && (words[0] != QSV_SENTINEL || words[1] != ~QSV_SENTINEL)) ||
            (r->arm == PEER_CPU && (words[0] != QSV_BG_WORD || words[1] != QSV_BG_WORD)))
        r->flags |= BAD_PROBE;
    if (r->arm < SP_BEFORE && r->clock.cpu.value != BG && r->clock.cpu.value != r->settled[0])
        r->flags |= BAD_PROBE;

    qsv_inspect(r);

    /* The SP drain bounds sample time from above. The exact row state
       near publication can vary with request phase. Grade the payload
       and timing there, and require clear and settled values at the
       separated reference gates. */
    if (r->age == QSV_EARLY || r->age == QSV_LATE) {
        const bool old = r->age == QSV_EARLY;
        if (r->arm < SP_BEFORE) {
            if (r->clock.cpu.value != (old ? BG : r->settled[0]))
                r->flags |= QSV_BAD_VISIBILITY;
        } else {
            for (unsigned i = 0; i < LEN(r->data); ++i)
                if (r->data[i] != (old ? BG : r->settled[i]))
                    r->flags |= QSV_BAD_VISIBILITY;
        }
    }
}

static void qsv_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    qsv_saved_signals = *sp_status & QSV_SIG;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_on_cleanup(qsv_restore);
    C0_WRITE_STATUS((C0_STATUS() & ~0xff01u) | 0x400u);
    *qsv_mask = 0x556; /* Only SP propagates to the CPU Cause.IP2 latch. */
    dma_barrier();

    const unsigned profile = accu_test_argument();
    struct qsv_packet *const p = &QSV_PACKET;
    struct qsv_header *const h = &p->header;
    *h = (struct qsv_header){
        .magic = QSV_MAGIC, .version = 1, .stride = sizeof(struct qsv_row),
        .profile = profile, .per_visit = profile ? QSV_COHORT : LEN(qsv_compact),
        .count = profile ? QSV_ROWS : LEN(qsv_compact),
        .start = START, .end = END, .color = COLOR, .depth = DEPTH, .texture = TEXTURE, .scan = SCAN,
        .cpu = (uintptr_t)CODE, .rsp = QSV_IMEM, .len_pc = QSV_IMEM + 4 * (accu_qsv_rsp_offer - accu_qsv_rsp),
        .lhu_pc = (uintptr_t)CODE + 4 * (accu_qsv_marker - accu_qsv_code),
        .end_pc = (uintptr_t)CODE + 4 * (accu_qsv_offer - accu_qsv_code),
        .marker = {qsv_marker[0], qsv_marker[1]}, .peer = QSV_PEER, .dest = QSV_DEST,
        .phase = QDR_LINE, .field = QSV_ROW, .release_age = QSV_RELEASE_AGE, .dp_age = QSV_DP_AGE,
        .horizontal = 0x006c02ec,
    };
    const size_t bytes = 4 * (accu_qsv_end - accu_qsv_code);
    if (bytes > ACCU_cache_pressure_code_BYTES || !quiet() || !configure_video()) {
        h->flags = BAD_SETUP;
        goto done;
    }
    uint32_t *const tex = cached(TEXTURE);
    for (unsigned i = 0; i < 32; ++i)
        tex[i] = 0xd687d687;
    data_cache_hit_writeback(tex, 128);
    accu_install_code(CODE, accu_qsv_code, bytes);
    for (unsigned i = 0; i < (unsigned)(accu_qsv_rsp_end - accu_qsv_rsp); ++i)
        qsv_imem[i] = accu_qsv_rsp[i];
    dma_barrier();

    uint32_t color = 0, depth = 0, command = 0;
    for (unsigned i = 0; i < h->count; ++i) {
        const unsigned visit = i / h->per_visit;
        const unsigned index = visit ? h->count - 1 - i : i;
        const struct qsv_plan plan = profile ?
            (struct qsv_plan){qsv_ages[index / (2 * QSV_ARMS)], index / QSV_ARMS % 2, index % QSV_ARMS} :
            qsv_compact[index];
        struct qsv_row *const r = &p->rows[h->completed++];
        *r = (struct qsv_row){.visit = visit, .arm = plan.arm, .lane = plan.lane, .age = plan.age};
        qsv_capture(r);
        if (!r->flags) {
            if (i && (r->color_hash != color || r->depth_hash != depth || r->command_hash != command))
                r->flags |= BAD_DRAW;
            color = r->color_hash;
            depth = r->depth_hash;
            command = r->command_hash;
            const struct qsv_clock *const c = &r->clock;
            accu_timing_overlaps((int32_t)(c->dp_old.lo - c->offer_hi),
                                 (int32_t)(c->dp_new.hi - c->offer_lo), 18200, 19000);
            if (r->arm >= SP_BEFORE) {
                const bool drain = r->arm == SP_DRAIN;
                accu_timing_overlaps((int32_t)(c->sp_old.lo - c->offer_hi),
                                     (int32_t)(c->sp_new.hi - c->offer_lo),
                                     r->age - (drain ? 48 : 80), r->age + (drain ? 96 : 32));
            }
        }
        h->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_DP | QSV_BAD_SP | QSV_BAD_CLOCK))
            break;
    }
done:
    accu_probe_capture(QSV_ID, p, offsetof(struct qsv_packet, rows) + h->completed * sizeof(struct qsv_row));
    accu_exact(result, h->completed == h->count ? h->flags : h->flags | BAD_SETUP, 0);
}

static const struct accu_parameter_range qsv_ranges[] = {
    {1, 1, 1, "Reciprocal CPU, sham, peer, and SP marker sweep"},
};
static const struct accu_parameters qsv_parameters = {.ranges = qsv_ranges, .range_count = LEN(qsv_ranges)};
const struct accu_test_meta accu_meta_2838 = {.parameters = &qsv_parameters};
