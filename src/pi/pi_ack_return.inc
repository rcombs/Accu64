#include "pi_ack_return_layout.h"
#include "refresh.h"

enum {
    AKR_ID = 2858, AKR_MAGIC = 0x414b5231, /* AKR1 */
    AKR_PACKET_OFFSET = 0x100, AKR_PI_IRQ = 8, AKR_RI_ENABLE = 0x20000,
    AKR_SEED = 0x4b17b961,
    AKR_BAD_REFRESH = 64, AKR_BAD_TAG = 128,
};
enum { AKR_DEP, AKR_INDEP, AKR_GAP, AKR_DRY, AKR_RETURN_ARMS };
enum {
    AKR_ANCHOR, AKR_ANCHOR_SYNC, AKR_ZERO, AKR_ONE, AKR_ONE_SYNC, AKR_TWO, AKR_TWO_SYNC,
    AKR_THREE, AKR_THREE_SYNC, AKR_FOUR, AKR_FOUR_SYNC, AKR_FIVE, AKR_FIVE_SYNC,
    AKR_SIX, AKR_SIX_SYNC, AKR_TWELVE, AKR_TWELVE_SYNC, AKR_DRAIN, AKR_DRAIN_SYNC, AKR_ISSUE,
    AKR_SHAPES,
};
struct akr_shape { uint8_t gap; bool sync, anchor; };
static const struct akr_shape akr_shapes[] = {
    {5, false, true}, {5, true, true}, {0, false, false},
    {1, false, false}, {1, true, false}, {2, false, false}, {2, true, false},
    {3, false, false}, {3, true, false}, {4, false, false}, {4, true, false},
    {5, false, false}, {5, true, false}, {6, false, false}, {6, true, false},
    {12, false, false}, {12, true, false}, {64, false, false}, {64, true, false}, {0, false, false},
};
static const uint8_t akr_compact[] = {
    AKR_ANCHOR, AKR_ANCHOR_SYNC, AKR_ZERO, AKR_DRAIN, AKR_ISSUE,
};
enum { AKR_ARMS = AKR_RETURN_ARMS + 2 * AKR_SHAPES, AKR_ROWS = AKR_ARMS * PHASES * 2 };
enum {
    AKR_SW_FIRST, AKR_SW_SECOND, AKR_SW_THIRD, AKR_STATUS, AKR_DEP_SW, AKR_INDEP_SW, AKR_ORI,
    AKR_ACK_SW, AKR_ACK_STAMP, AKR_FENCE, AKR_SW_ACK_LO, AKR_SW_ACK_HI, AKR_MI_STAMP, AKR_MI_READ,
};

struct akr_work {
    uint32_t origin, phase, input, stamp[6], ack_hi, clear_lo, value, tags[2];
};
struct akr_row {
    uint32_t arm, pending, phase, flags, cycles, pi_before, pi_after, mi_before, mi_after, cleared_mi,
             dram_after, cart_after, ri_before, ri_after;
    struct bracket refresh, completion;
    uint32_t ram[4];
    struct akr_work w;
};
struct akr_packet {
    uint32_t magic, version, stride, parameter, count, expected, flags, origin,
             entry, body, sink, source, dest, elapsed, vi_control, h_start, v_start, ri_restored;
    struct akr_row rows[AKR_ROWS];
};

#define AKR_PACKET (*(struct akr_packet *)(ACCU_SCRATCH(probe_packet) + AKR_PACKET_OFFSET))
#define AKR_LIVE (*(struct akr_work *)PAR_LIVE)
extern const uint32_t akr_image[], akr_end[], akr_body[], akr_closer[], akr_ops[];

_Static_assert(sizeof akr_shapes / sizeof *akr_shapes == AKR_SHAPES &&
               sizeof(struct akr_work) == AKR_WORK_BYTES && offsetof(struct akr_work, stamp) == AKR_STAMPS &&
               offsetof(struct akr_work, tags) == AKR_TAGS &&
               offsetof(struct akr_packet, rows) == 72 && sizeof(struct akr_row) == 144 &&
               sizeof AKR_PACKET + AKR_PACKET_OFFSET <= ACCU_probe_packet_BYTES &&
               AKR_PACKET_OFFSET >= offsetof(struct packet, rows), "AKR1 work and capture layout");
_Static_assert(AKR_RAM == ACCU_SCRATCH_BASE + ACCU_count_target_guard_OFFSET &&
               (AKR_RAM & 0x1fff) == 0x1d00 && (PAR_LIVE & 0x1fff) == 0x1c00 &&
               (AKR_STACK & 0x1fff) == 0x1ec0 && (PAR_DMA & 0x1fff) == 0x0800,
               "AKR1 cached result, worker state, stack and DMA occupy distinct indices");

static struct akr_shape akr_shape(unsigned arm)
{
    return akr_shapes[(arm - AKR_RETURN_ARMS) / 2];
}

static bool akr_ack(unsigned arm)
{
    return arm >= AKR_RETURN_ARMS && (arm & 1);
}

static bool akr_issue_only(unsigned arm)
{
    return arm >= AKR_RETURN_ARMS + 2 * AKR_ISSUE;
}

static void akr_install(unsigned arm)
{
    uint32_t image[PAR_CODE_MAX / 4];
    const size_t bytes = 4 * (akr_end - akr_image);
    memcpy(image, akr_image, bytes);
    uint32_t *body = image + (akr_body - akr_image);
    unsigned close;
    if (arm < AKR_RETURN_ARMS) {
        body[0] = akr_ops[AKR_SW_FIRST];
        body[1] = akr_ops[AKR_SW_SECOND];
        body[2] = akr_ops[AKR_SW_THIRD];
        body[3] = arm == AKR_DRY ? 0 : akr_ops[AKR_STATUS];
        const unsigned store = arm == AKR_GAP ? 5 : 4;
        body[store] = akr_ops[arm == AKR_INDEP || arm == AKR_DRY ? AKR_INDEP_SW : AKR_DEP_SW];
        body[store + 1] = akr_ops[AKR_ORI];
        close = store + 2;
    } else {
        const struct akr_shape shape = akr_shape(arm);
        body[0] = akr_ack(arm) ? akr_ops[AKR_ACK_SW] : 0;
        if (shape.anchor) {
            /* PDP1 retains ACK close, SYNC, both cached stores, and the
               Count opening immediately before the MI_INTR read. */
            body[1] = akr_ops[AKR_ACK_STAMP];
            body[2] = shape.sync ? akr_ops[AKR_FENCE] : 0;
            body[3] = akr_ops[AKR_SW_ACK_LO];
            body[4] = akr_ops[AKR_SW_ACK_HI];
            body[5] = akr_ops[AKR_MI_STAMP];
        } else if (shape.sync) {
            body[1] = akr_ops[AKR_FENCE];
        }
        /* The issue-only sibling closes at the original ACK_HI slot.
           It measures the half there without putting stamps in the
           anchor's ACK-to-MI sequence. */
        if (akr_issue_only(arm)) {
            close = 1;
        } else {
            body[shape.gap + 1] = akr_ops[AKR_MI_READ];
            close = shape.gap + 2;
        }
    }
    memcpy(body + close, akr_closer, AKR_CLOSE_WORDS * sizeof(*body));
    accu_install_code((void *)PAR_CODE, image, bytes);
}

static bool akr_seed(struct akr_row *r)
{
    volatile uint32_t *const data = (void *)(PAR_DMA | 0xa0000000);
    volatile uint32_t *const ram = UncachedAddr((void *)AKR_RAM);
    if (!wait_idle() || (pi[REG_STATUS] & 15) || (*mi & MI_PI))
        return false;
    data_cache_hit_writeback_invalidate((void *)((PAR_DMA | 0x80000000) - 16), PAR_BYTES + 32);
    data_cache_hit_writeback_invalidate((void *)AKR_RAM, 16);
    for (int i = -4; i < PAR_BYTES / 4 + 4; ++i)
        data[i] = GUARD;
    for (unsigned i = 0; i < 4; ++i)
        ram[i] = AKR_SEED;
    pi[0] = PAR_DMA;
    pi[1] = AKR_PACKET.source;
    dma_barrier();
    if (!r->pending)
        return true;
    pi[3] = PAR_BYTES - 1;
    return pas_irq(&r->completion) && wait_idle();
}

static bool akr_hot(uint32_t tag)
{
    const uint32_t address = ((AKR_RAM & 0x1fffffff) >> 4) & 0x0fffff00;
    return (tag & 0x0fffff00) == address && (tag & 0xc0);
}

static void akr_validate(struct akr_row *r, const uint32_t *cart)
{
    const struct akr_work *const w = &r->w;
    const bool local = r->arm < AKR_RETURN_ARMS;
    const bool ack = akr_ack(r->arm);
    const bool anchor = !local && akr_shape(r->arm).anchor;
    const unsigned status_before = r->pending ? AKR_PI_IRQ : 0;
    const bool pending_after = r->pending && !ack;
    const uint32_t mi_after = ack ? r->mi_before & ~MI_PI : r->mi_before;
    const unsigned advance = r->pending ? PAR_BYTES : 0;
    if (!accu_count_phase_cycles(w->stamp, &r->cycles) ||
        2 * ((w->stamp[2] - w->origin) % 3u) + w->stamp[1] - w->stamp[0] - 1 != r->phase ||
        (anchor && (w->ack_hi - w->stamp[2] > 32 || w->clear_lo - w->ack_hi > 64 ||
                    w->stamp[3] - w->clear_lo > 64)))
        r->flags |= BAD_STAMP;
    if (!akr_hot(w->tags[0]) || !akr_hot(w->tags[1]))
        r->flags |= AKR_BAD_TAG;
    if ((r->ri_before | r->ri_after) & AKR_RI_ENABLE || !!vi[0] || vi[9] || accu_refresh_devices_busy())
        r->flags |= AKR_BAD_REFRESH;
    if (r->pi_before != status_before || r->pi_after != (pending_after ? AKR_PI_IRQ : 0) ||
        !!(r->mi_before & MI_PI) != r->pending || r->mi_after != mi_after ||
        r->cleared_mi != (r->mi_before & ~MI_PI))
        r->flags |= BAD_IRQ;
    if (w->value != (local || akr_issue_only(r->arm) ? status_before : mi_after))
        r->flags |= BAD_VALUE;
    if (r->dram_after != PAR_DMA + advance || r->cart_after != AKR_PACKET.source + advance)
        r->flags |= BAD_VALUE;

    const uint32_t expected[] = {
        local ? w->stamp[0] : anchor ? w->stamp[2] : AKR_SEED,
        local ? w->stamp[1] : anchor ? w->ack_hi : AKR_SEED,
        local ? w->stamp[2] : AKR_SEED,
        local ? status_before : AKR_SEED,
    };
    const volatile uint32_t *const cached = (void *)AKR_RAM;
    const volatile uint32_t *const backing = UncachedAddr((void *)AKR_RAM);
    for (unsigned i = 0; i < 4; ++i)
        r->ram[i] = cached[i];
    data_cache_hit_writeback((void *)AKR_RAM, 16);
    dma_barrier();
    for (unsigned i = 0; i < 4; ++i)
        if (r->ram[i] != expected[i] || backing[i] != expected[i])
            r->flags |= BAD_DATA;
    volatile const uint32_t *const data = (void *)(PAR_DMA | 0xa0000000);
    for (int i = -4; i < PAR_BYTES / 4 + 4; ++i)
        if (data[i] != (r->pending && i >= 0 && i < PAR_BYTES / 4 ? cart[i] : GUARD))
            r->flags |= BAD_DATA;
}

static bool akr_sample(struct accu_result *result, struct akr_row *r, const uint32_t *cart)
{
    if (!akr_seed(r)) {
        r->flags |= BAD_SETUP;
        return false;
    }
    r->pi_before = pi[REG_STATUS];
    r->mi_before = *mi;
    AKR_LIVE = (struct akr_work){
        .origin = AKR_PACKET.origin, .phase = r->phase, .input = r->pi_before,
    };

    /* Establish the IRQ with refresh enabled. Pause only around the
       resident worker and resume immediately after its final witness. */
    struct accu_refresh_edge edge;
    if (!accu_refresh_window(result, false, &edge)) {
        r->flags |= AKR_BAD_REFRESH;
        return false;
    }
    r->ri_before = *ri;
    ((void (*)(struct akr_work *))PAR_CODE)(&AKR_LIVE);
    r->ri_after = *ri;
    if (!accu_refresh_resume(result)) {
        r->flags |= AKR_BAD_REFRESH;
        return false;
    }

    r->refresh = (struct bracket){edge.lower, edge.upper};
    r->w = AKR_LIVE;
    if (r->arm < AKR_RETURN_ARMS || !akr_shape(r->arm).anchor)
        r->w.ack_hi = r->w.clear_lo = 0;
    r->pi_after = pi[REG_STATUS];
    r->mi_after = *mi;
    r->dram_after = pi[0];
    r->cart_after = pi[1];
    pi[REG_STATUS] = PI_ACK;
    dma_barrier();
    r->cleared_mi = *mi;
    akr_validate(r, cart);
    return !r->flags;
}

static uint32_t akr_expected_cycles(const struct akr_row *r)
{
    const unsigned phase = r->phase % 3;
    if (r->arm < AKR_RETURN_ARMS) {
        if (r->arm == AKR_DRY)
            return 9;
        return 31 + (phase == 0) + (r->arm != AKR_INDEP);
    }
    if (akr_issue_only(r->arm))
        return 2;
    const struct akr_shape shape = akr_shape(r->arm);
    /* The anchor's no-write scaffolding follows the gap-six read. For
       pure gaps the isolated MI load has one shorter RCP residue. */
    const unsigned gap = shape.gap + shape.anchor;
    const unsigned idle = 14 + gap - ((phase + gap) % 3 == 0);
    const unsigned posted = 22 + (phase == 1);
    return akr_ack(r->arm) && posted > idle ? posted : idle;
}

static void akr_score(struct accu_result *result, const struct akr_packet *p)
{
    const struct akr_row *cells[AKR_ARMS][2][PHASES] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct akr_row *const r = &p->rows[i];
        const uint32_t clocks = akr_expected_cycles(r);
        accu_timing_check(result, r->cycles, clocks, clocks);
        cells[r->arm][r->pending][r->phase] = r;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct akr_row *const r = &p->rows[i];
        if (!r->pending) {
            const struct akr_row *const pending = cells[r->arm][1][r->phase];
            accu_timing_check(result, (int32_t)pending->cycles - (int32_t)r->cycles, 0, 0);
        }
        if (r->arm == AKR_DEP || r->arm == AKR_GAP) {
            const struct akr_row *const control = cells[AKR_INDEP][r->pending][r->phase];
            accu_timing_check(result, (int32_t)r->cycles - (int32_t)control->cycles, 1, 1);
        } else if (akr_ack(r->arm)) {
            const struct akr_row *const control = cells[r->arm - 1][r->pending][r->phase];
            const int32_t contrast = (int32_t)akr_expected_cycles(r) - (int32_t)akr_expected_cycles(control);
            accu_timing_check(result, (int32_t)r->cycles - (int32_t)control->cycles, contrast, contrast);
        }
        if (r->arm >= AKR_RETURN_ARMS && akr_shape(r->arm).anchor) {
            /* The separate issue cut measures two clocks, so ACK_HI
               has the same Count half as the outer opening stamp. */
            const unsigned issue = AKR_RETURN_ARMS + 2 * AKR_ISSUE + akr_ack(r->arm);
            const uint32_t clocks = cells[issue][r->pending][r->phase]->cycles;
            const unsigned half = r->phase & 1;
            const int32_t ack_span = 2 * (r->w.ack_hi - r->w.stamp[2]) + ((half + clocks) & 1) - half;
            accu_timing_check(result, ack_span, 2, 2);
        }
    }
}

static void akr_finish(struct accu_result *result)
{
    struct akr_packet *const p = &AKR_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->ri_restored = *ri;
    if (p->source && (!(p->ri_restored & AKR_RI_ENABLE) || (pi[REG_STATUS] & 15) || (*mi & MI_PI) ||
                      pi[0] != saved.dram || pi[1] != saved.cart || status() != saved.sr))
        p->flags |= BAD_RESTORE;
    if (p->source)
        for (unsigned i = 0; i < 4; ++i)
            if (pi[DOM1_LAT + i] != saved.domain[i])
                p->flags |= BAD_RESTORE;
    if (result->kind == ACCU_DIFFERENT && !p->flags) {
        p->flags |= AKR_BAD_REFRESH;
    } else if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->count, p->expected);
        if (p->flags)
            accu_exact(result, p->flags, 0);
        else if (p->count == p->expected)
            akr_score(result, p);
    }
    accu_probe_capture(AKR_ID, p, offsetof(struct akr_packet, rows) + p->count * sizeof(struct akr_row));
}

static unsigned akr_compact_arm(unsigned index)
{
    if (index < AKR_RETURN_ARMS)
        return index;
    const unsigned j = index - AKR_RETURN_ARMS;
    return AKR_RETURN_ARMS + 2 * akr_compact[j / 2] + (j & 1);
}

static void pi_ack_return(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct akr_packet *const p = &AKR_PACKET;
    memset(p, 0, offsetof(struct akr_packet, rows));
    p->elapsed = TICKS_READ();
    p->magic = AKR_MAGIC;
    p->version = 2;
    p->stride = sizeof(struct akr_row);
    p->parameter = accu_test_argument();
    p->entry = PAR_CODE;
    p->body = PAR_CODE + AKR_BODY_PC;
    p->sink = AKR_RAM;
    p->dest = PAR_DMA;
    const unsigned arms = p->parameter ? AKR_ARMS : AKR_RETURN_ARMS + 2 * sizeof akr_compact;
    p->expected = arms * PHASES * 2;
    accu_after_cleanup(akr_finish);

    uint32_t cart[PAR_BYTES / 4];
    if (akr_end - akr_image > PAR_CODE_MAX / 4 || !accu_guard_rcp_origin(&p->origin) ||
        !prepare_pi() || !pi_seed(cart) || !accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->source = REPORT.source;
    p->vi_control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    if (p->vi_control || p->h_start || p->v_start != 0x03ff0000 || !accu_refresh_begin(result)) {
        p->flags |= AKR_BAD_REFRESH;
        return;
    }

    const bool reverse = p->parameter == 2;
    for (unsigned i = 0; i < arms; ++i) {
        const unsigned group = reverse ? arms - 1 - i : i;
        const unsigned arm = p->parameter ? group : akr_compact_arm(group);
        akr_install(arm);
        for (unsigned j = 0; j < PHASES * 2; ++j) {
            const unsigned slot = reverse ? PHASES * 2 - 1 - j : j;
            struct akr_row *const r = &p->rows[p->count++];
            *r = (struct akr_row){.arm = arm, .pending = (slot ^ group) & 1, .phase = slot / 2};
            const bool ok = akr_sample(result, r, cart);
            p->flags |= r->flags;
            if (!ok)
                return;
        }
    }
}

static const struct accu_parameter_range akr_ranges[] = {{1, 2, 1, "Full PI service timing, forward or reverse"}};
static const struct accu_parameters akr_parameters = {.ranges = akr_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2858 = {.parameters = &akr_parameters};
