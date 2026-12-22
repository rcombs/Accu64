#include "count_target_successor_layout.h"

enum {
    CTS_ID = 2465, CTS_MAGIC = 0x43545331, /* CTS1 */
    CTS_OFFSETS = 3, CTS_STATES = 4, CTS_ARMS = CTS_OFFSETS * CONSUMERS * HALVES * CTS_STATES,
    CTS_ROWS = VISITS * CTS_ARMS,
};
enum { CTS_COLD_TARGET = 1, CTS_COLD_NEXT = 2 };
enum { CTS_COPY, CTS_LOAD };

struct cts_live {
    uint32_t pre_tags[CTS_TAGS], post_tags[CTS_TAGS], taglo, taghi;
    uint32_t stamps[6], slot, immediate, delayed, cross, edge_lo, edge_hi, anchor_valid, done;
};

struct cts_row {
    uint32_t visit, offset, consumer, half, state, flags, cycles, ri_before, ri_after;
    struct cts_live time;
};

struct cts_packet {
    uint32_t magic, version, count, complete, flags, stride, elapsed;
    uint32_t runner, jump, target, successor, stack, alias, sham;
    uint32_t control, hstart, vstart, devices_before, devices_after;
    struct cts_row rows[CTS_ROWS];
};

static const uint8_t cts_offsets[CTS_OFFSETS] = {16, 24, 28};
#define CTS_WORK (*(struct cts_live *)(void *)ACCU_SCRATCH(count_target_live))
#define CTS_PACKET (*(struct cts_packet *)(void *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_cts_runner[], accu_cts_runner_end[], accu_cts_body[], accu_cts_copy[], accu_cts_lw[];

_Static_assert(CTS_ALIAS == ACCU_SCRATCH_BASE + ACCU_count_target_alias_OFFSET &&
               CTS_SHAM == ACCU_SCRATCH_BASE + ACCU_count_target_sham_OFFSET &&
               CTS_STACK == ACCU_SCRATCH_BASE + ACCU_count_target_guard_OFFSET &&
               CTS_ALIAS + 64 <= CTS_SHAM && CTS_SHAM + 64 <= CTR_LIVE &&
               CTR_TARGET + CTS_BODY_BYTES <= CTR_RUNNER &&
               CTR_LIVE + 128 <= CTS_STACK &&
               (CTR_LIVE & 0x1fffu) + 128 <= (CTS_STACK & 0x1fffu) &&
               (CTR_TARGET & 0x3fffu) + CTS_BODY_BYTES <= (CTS_SHAM & 0x3fffu) &&
               (CTS_SHAM & 0x3fffu) + 64 <= (CTR_RUNNER & 0x3fffu),
               "CTS fill lines and hot stack placement");
_Static_assert(sizeof(struct cts_live) == CTS_TRACE_BYTES &&
               offsetof(struct cts_live, post_tags) == CTS_POST_TAGS &&
               offsetof(struct cts_live, stamps) == CTS_STAMPS &&
               offsetof(struct cts_live, cross) == CTS_CROSS &&
               offsetof(struct cts_live, done) == CTS_DONE &&
               sizeof(struct cts_row) == 156 && offsetof(struct cts_packet, rows) == 76 &&
               sizeof CTS_PACKET <= ACCU_probe_packet_BYTES, "CTS packet and worker offsets");

static uint32_t cts_check(struct cts_row *r)
{
    const struct cts_live *const s = &r->time;
    uint32_t flags = 0;
    const unsigned jump = CTR_RUNNER + CTR_JUMP_PRE_OFF;
    const unsigned after[] = {jump, jump + 32, CTR_TARGET, CTR_TARGET + 32,
                              CTR_TARGET + 64, CTR_LIVE, CTS_STACK};
    unsigned before[CTS_TAGS];
    memcpy(before, after, sizeof before);

    if (r->state & CTS_COLD_TARGET)
        before[2] = CTS_ALIAS;
    if (r->state & CTS_COLD_NEXT)
        before[3] = CTS_ALIAS + 32;
    for (unsigned i = 0; i < CTS_TAGS; ++i) {
        const uint32_t state = i < 5 ? 0x80 : 0xc0;
        if (!tagged(s->pre_tags[i], before[i], state) || !tagged(s->post_tags[i], after[i], state))
            flags |= BAD_TAG;
    }

    if (!s->done || s->slot != s->delayed ||
        (r->consumer == CTS_LOAD ? s->immediate != CTS_STACK_WORD :
         (int32_t)(s->immediate - s->delayed) < -128 || (int32_t)(s->immediate - s->delayed) > 128) ||
        s->cross - s->stamps[2] > s->stamps[3] - s->stamps[2] ||
        s->stamps[3] - s->stamps[2] > 512)
        flags |= BAD_SAMPLE;
    if (s->stamps[1] - s->stamps[0] != 1 + r->half || !accu_count_phase_cycles(s->stamps, &r->cycles))
        flags |= BAD_PHASE;
    const uint32_t age = s->stamps[2] - s->edge_hi;

    if (!s->anchor_valid || !(s->edge_hi - s->edge_lo) || s->edge_hi - s->edge_lo >= 64 ||
        age < CTR_ANCHOR_AGE || age >= CTR_ANCHOR_AGE + 32 || !(r->ri_before & RI_ENABLE) ||
        (r->ri_after & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        (r->ri_before ^ r->ri_after) & ~RI_BANK)
        flags |= BAD_REFRESH;
    return flags;
}

static void cts_capture(struct accu_result *result)
{
    (void)result;
    struct cts_packet *const p = &CTS_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(CTS_ID, p, offsetof(struct cts_packet, rows) + p->complete * sizeof(struct cts_row));
}

/* Follow the delay-slot sample into the successor instructions. A stall before
 * the first target sample shifts all later timestamps together. */
static void cts_score(struct accu_result *result, const struct cts_packet *p)
{
    static const int added_clocks[CTS_STATES][2] = {{0, 0}, {50, 51}, {50, 51}, {93, 95}};
    static const int added_cross[CTS_STATES][2] = {{0, 0}, {25, 26}, {25, 26}, {46, 48}};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct cts_row *const r = &p->rows[i];
        const struct cts_row *const hot = r->visit ? r + r->state : r - r->state;
        const struct cts_live *const s = &r->time, *const h = &hot->time;
        const uint32_t open = s->stamps[2], reference = h->stamps[2];

        if (open - s->edge_hi > reference - h->edge_lo || reference - h->edge_hi > open - s->edge_lo) {
            accu_exact(result, BAD_REFRESH, 0);
            return;
        }

        const bool first = r->state & CTS_COLD_TARGET;
        const bool next = r->state & CTS_COLD_NEXT;
        const bool both = first && next;
        const bool last_word = r->offset == 28;
        const int warm_cycles = 6 + (32 - r->offset) / 4 + (r->consumer == CTS_COPY);
        accu_timing_check(result, r->cycles, warm_cycles + added_clocks[r->state][0],
                          warm_cycles + added_clocks[r->state][1]);
        accu_timing_check(result, (int32_t)(s->stamps[3] - s->cross), 1, 2);
        if (!r->state)
            accu_timing_check(result, (int32_t)(s->slot - open), 1, r->consumer == CTS_COPY ? 2 : 1);

        const int32_t crossing = (int32_t)((s->cross - open) - (h->cross - reference));
        accu_timing_check(result, crossing, added_cross[r->state][0], added_cross[r->state][1]);
        if (last_word) {
            /* These two reads stay one Count apart even when the two
               line fills round to different enclosing Count spans. */
            accu_timing_check(result, (int32_t)(s->cross - s->slot), 1, 1);
        } else {
            const int32_t slot = (int32_t)((s->slot - open) - (h->slot - reference));
            accu_timing_check(result, slot, first ? 25 : 0, first ? 26 : 0);
        }
        if (r->consumer == CTS_COPY) {
            /* At +28 the successor can delay architectural Count while
               the immediate consumer still receives the earlier value. */
            const int32_t immediate = (int32_t)((s->immediate - open) - (h->immediate - reference));
            accu_timing_check(result, immediate, first ? 25 : 0, first ? 26 : 0);
            const int32_t bypass = (int32_t)(s->immediate - s->delayed);
            const int bypass_min = last_word && next ? both ? -22 : -26 : -1;
            accu_timing_check(result, bypass, bypass_min, bypass_min + 1);
        }
    }
}

static void count_target_successor(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct cts_packet *const p = &CTS_PACKET;
    *p = (struct cts_packet){
        .magic = CTS_MAGIC, .version = 1, .count = CTS_ROWS, .stride = sizeof(struct cts_row),
        .elapsed = TICKS_READ(), .runner = CTR_RUNNER, .jump = CTR_RUNNER + CTR_JUMP_PRE_OFF + 36,
        .target = CTR_TARGET, .successor = CTR_TARGET + 32, .stack = CTS_STACK, .alias = CTS_ALIAS, .sham = CTS_SHAM,
    };

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(cts_capture);
    const bool quiet = accu_probe_quiet_ntsc_video();
    p->control = vi[0];
    p->hstart = vi[9];
    p->vstart = vi[10];
    p->devices_before = accu_refresh_devices_busy();

    const unsigned bytes = 4 * (accu_cts_runner_end - accu_cts_runner);
    if (!quiet || p->control || p->hstart || p->vstart != EMPTY_VSTART || bytes > CTR_RUNNER_BYTES ||
        p->devices_before) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }

    static const uint32_t inert[16] = {0};
    accu_install_code((void *)CTR_RUNNER, accu_cts_runner, bytes);
    accu_install_code((void *)CTS_ALIAS, inert, sizeof inert);
    accu_install_code((void *)CTS_SHAM, inert, sizeof inert);
    unsigned old_consumer = UINT32_MAX, old_offset = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < CTS_ARMS; ++i) {
            const unsigned cell = visit ? CTS_ARMS - 1 - i : i;
            const unsigned state = cell % CTS_STATES;
            const unsigned half = cell / CTS_STATES % HALVES;
            const unsigned consumer = cell / (CTS_STATES * HALVES) % CONSUMERS;
            const unsigned offset = cts_offsets[cell / (CTS_STATES * HALVES * CONSUMERS)];
            if (consumer != old_consumer || offset != old_offset) {
                uint32_t image[CTS_BODY_BYTES / 4];
                memcpy(image, accu_cts_body, sizeof image);
                image[offset / 4] = consumer == CTS_COPY ? accu_cts_copy[0] : accu_cts_lw[0];
                accu_install_code((void *)CTR_TARGET, image, sizeof image);
                old_consumer = consumer;
                old_offset = offset;
            }
            struct cts_row *const r = &p->rows[p->complete++];
            *r = (struct cts_row){.visit = visit, .offset = offset, .consumer = consumer, .half = half, .state = state};
            memset(&CTS_WORK, 0, sizeof CTS_WORK);
            *(volatile uint32_t *)CTS_STACK = CTS_STACK_WORD;
            r->ri_before = *ri;
            ((void (*)(struct cts_live *, uint32_t, uint32_t, uint32_t))CTR_RUNNER)(
                &CTS_WORK, CTR_TARGET + offset, state, half);
            r->ri_after = *ri;
            r->time = CTS_WORK;
            r->flags = cts_check(r);
            p->flags |= r->flags;
        }

    p->devices_after = accu_refresh_devices_busy();
    if (p->devices_after)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        cts_score(result, p);
}
