enum {
    ORDER_PHASE_VERSION = 3, ORDER_PHASE_VISITS = 8, ORDER_PHASE_DELAY = 1,
    ORDER_PHASE_BEAM = 192, ORDER_PHASE_AGE = 768, ORDER_PHASE_VIDEOS = 2, ORDER_PHASE_COUNTS = 2,
    ORDER_PHASE_TUPLES = ORDERS * 2 * VARIANTS,
    ORDER_PHASE_ARMS = 2 * ORDER_PHASE_COUNTS * ORDER_PHASE_TUPLES,
    ORDER_PHASE_ROWS = ORDER_PHASE_VISITS * ORDER_PHASE_VIDEOS * ORDER_PHASE_ARMS,
    BAD_ORDER_STAMP = 16, BAD_ORDER_TIMING = 32,
};

struct order_phase_witness {
    uint32_t edge_next, issue_next, order_previous, order_next, sync_next;
};
struct order_phase_trial {
    struct trial arm;
    struct order_phase_witness witness;
};
struct order_phase_report {
    uint32_t magic, version, ready, failed, tv, complete, stride, low, high, distinct, screen_bus;
    uint32_t vi[VI_REGS];
    struct order_phase_trial rows[ORDER_PHASE_ROWS];
};
#define order_phase_packet (*(struct order_phase_report *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct order_phase_trial, witness.edge_next) == AT_PHASE_EDGE_NEXT &&
               offsetof(struct order_phase_trial, witness.sync_next) == AT_PHASE_SYNC_NEXT &&
               sizeof(struct order_phase_trial) == 164 &&
               offsetof(struct order_phase_report, rows) == 100 &&
               sizeof order_phase_packet <= ACCU_probe_packet_BYTES, "Ordered phase packet layout");

static uint32_t stamp_clocks(uint32_t end, unsigned end_half, uint32_t begin, unsigned begin_half)
{
    return 2 * (end - begin) + end_half - begin_half;
}

static unsigned order_phase_check(volatile const struct order_phase_trial *r, unsigned shift, unsigned order)
{
    const struct trace t = r->arm.trace;
    const struct order_phase_witness w = r->witness;
    const unsigned start_half = w.issue_next - t.issue_start;
    const unsigned order_half = 1 - (t.order_start - w.order_previous);
    const unsigned return_half = w.order_next - t.order_end;
    const unsigned final_half = w.sync_next - t.final_sync;
    const unsigned edge_half = w.edge_next - t.edge_hi;
    if ((t.previous_line & 0x3fe) != ORDER_PHASE_BEAM - 2 ||
        (t.current_line & 0x3fe) != ORDER_PHASE_BEAM ||
        start_half > 1 || order_half > 1 || return_half > 1 || final_half > 1 || edge_half > 1 ||
        stamp_clocks(t.issue_start, start_half, t.edge_hi, edge_half) != 2 * ORDER_PHASE_AGE + shift ||
        w.order_previous - t.issue_end != 1 || t.edge_hi - t.edge_lo > 128)
        return BAD_ORDER_STAMP;
    if (t.read_value != r->arm.expected_read)
        return BAD_DATA;
    const unsigned ordered = stamp_clocks(t.order_end, return_half, t.order_start, order_half);
    const unsigned settled = stamp_clocks(t.final_sync, final_half, t.order_end, return_half);
    if ((!accu_timing_at_least(2 * (int64_t)(t.issue_end - t.issue_start), INDICES * 4) ||
         !accu_timing_in_range(settled, 4, 4) ||
         (order == SYNC ? !accu_timing_in_range(ordered, 3, 3) : !accu_timing_in_range(ordered, 30, 512))))
        return BAD_ORDER_TIMING;
    return 0;
}

__attribute__((noinline, section(".text.accu64.after_timing.test_index_order_phase")))
static void test_index_order_phase(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&order_phase_packet, 0, sizeof order_phase_packet);
    data_cache_hit_writeback_invalidate(&order_phase_packet, sizeof order_phase_packet);
    volatile struct order_phase_report *const r = UncachedAddr(&order_phase_packet);
    r->magic = MAGIC;
    r->version = ORDER_PHASE_VERSION;
    r->tv = get_tv_type();
    r->stride = sizeof(struct order_phase_trial);
    r->low = PhysicalAddr(bank_low.line);
    r->high = PhysicalAddr(bank_high.line);
    r->distinct = PhysicalAddr(&bank_high.distinct);
    r->screen_bus = PhysicalAddr(screen);
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    if (r->low != LOW_BANK || r->high != HIGH_BANK || !drain_empty_ai()) {
        r->failed = BAD_DEVICE;
    } else {
        volatile uint16_t *const scan = UncachedAddr(screen);
        for (unsigned i = 0; i < 320 * 240; ++i)
            scan[i] = i / 320 & 8 ? 0x2a53 : 0xf52b;
        sync_bus();
        unsigned sequence = 0;
        for (unsigned visit = 0; visit < ORDER_PHASE_VISITS && !r->failed; ++visit) {
            for (unsigned v = 0; v < ORDER_PHASE_VIDEOS; ++v) {
                const unsigned video = v ^ (visit & 1);
                if (!configure_video(r->vi, BLANK + video)) {
                    r->failed |= BAD_VIDEO;
                    break;
                }
                for (unsigned a = 0; a < ORDER_PHASE_ARMS; ++a) {
                    const unsigned cell = visit & 1 ? ORDER_PHASE_ARMS - 1 - a : a;
                    const unsigned layout = cell / (ORDER_PHASE_COUNTS * ORDER_PHASE_TUPLES);
                    const unsigned count = cell / ORDER_PHASE_TUPLES % ORDER_PHASE_COUNTS ? 16 : 2;
                    const unsigned order = cell / (2 * VARIANTS) % ORDERS;
                    const unsigned shift = cell / VARIANTS % 2;
                    const bool dirty = cell % VARIANTS;
                    const unsigned base = (visit * ORDER_PHASE_VIDEOS + video) * ORDER_PHASE_ARMS;
                    volatile struct order_phase_trial *const t = &r->rows[base + cell];
                    t->arm.sequence = ++sequence;
                    t->arm.failed = measure(&t->arm, BLANK + video, ORDER_PHASE_DELAY, layout, count, order, dirty, shift);
                    r->failed |= t->arm.failed;
                    ++r->complete;
                }
            }
        }
    }
    C0_WRITE_STATUS(status);
    for (unsigned a = 0; a < ORDER_PHASE_ROWS; ++a) {
        volatile struct order_phase_trial *const t = &r->rows[a];
        if (t->arm.sequence && !t->arm.failed) {
            t->arm.failed = order_phase_check(t, a / VARIANTS % 2, a / (2 * VARIANTS) % ORDERS);
            r->failed |= t->arm.failed;
        }
    }
    vi[9] = 0;
    vi[0] = 0;
    r->ready = 1;
    sync_bus();
    accu_probe_capture(PROBE_ID, &order_phase_packet, sizeof order_phase_packet);
    accu_exact_scored(result, r->failed, BAD_ORDER_TIMING);
}
