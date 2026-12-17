#include "cop1_cross_bank_layout.h"
#include "count_phase.h"

#define CLX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.114.cop1_cross_bank")))
#define CLX_DATA __attribute__((section(".rodata.accu64.after_scopes.final.114.cop1_cross_bank")))

enum { CLX_MAGIC = 0x434c5831 }; /* CLX1 */
enum {
    CLX_LW_LWC1, CLX_LW_LWC1_EQUAL, CLX_LWC1_LW, CLX_LWC1_LW_EQUAL,
    CLX_LW_LW, CLX_LWC1_LWC1, CLX_LW_LWC1_BASE, CLX_LW_LW_BASE, CLX_COMPOSE
};
enum {
    CLX_VISITS = 2, CLX_WARM_CELLS = CLX_COMPOSE * 4, CLX_ONE_CELLS = 8,
    CLX_CELLS = CLX_WARM_CELLS + CLX_ONE_CELLS + 3,
    CLX_SENTINEL = 0x3eaa0000, CLX_FLOAT_A = 0x3fc00000, CLX_FLOAT_B = 0x40200000,
    CLX_PRODUCT = 0x40700000, CLX_INPUT_WORDS = 16, CLX_GUARD_WORDS = 4,
    CLX_BAD_SETUP = 1, CLX_BAD_VALUE = 2, CLX_BAD_TAG = 4, CLX_BAD_CLOCK = 8,
    CLX_BAD_CODE = 16
};

struct clx_pair { uint8_t first_fp, second_fp, second_reg, dependent; };
static const struct clx_pair clx_pairs[] CLX_DATA = {
    {0, 1, 10, 0}, {0, 1, 8, 0}, {1, 0, 10, 0}, {1, 0, 8, 0},
    {0, 0, 10, 0}, {1, 1, 10, 0}, {0, 1, 10, 1}, {0, 0, 10, 1}
};

struct clx_sample {
    uint32_t stamp[6], ordered, gp[2], fp[3], additions, fcsr, pre[4], post[4];
};
struct clx_row {
    uint32_t path, pitch, repeats, cold, schedule, flags, clocks;
    uint32_t slots[CLX_SLOTS], backing[4];
    struct clx_sample sample;
};
struct clx_report {
    uint32_t magic, version, complete, flags, stride, visits, cells;
    uint32_t code, open, body, close, data, live, vi_h, vi_v, ai_before, ai_after, elapsed;
    struct mix_state before, after;
    struct clx_row rows[CLX_VISITS][CLX_CELLS];
};
_Static_assert(sizeof(struct clx_sample) == CLX_SAMPLE_BYTES &&
               offsetof(struct clx_sample, pre) == CLX_PRE &&
               offsetof(struct clx_sample, post) == CLX_POST &&
               offsetof(struct clx_report, rows) == 144 && sizeof(struct clx_row) == 156 &&
               sizeof(struct clx_report) + 64 <= ACCU_probe_packet_BYTES,
               "Cross-bank load timing packet layout");
_Static_assert(CLX_CODE_BYTES <= ACCU_fill_end_code_BYTES && CLX_WORK_BYTES <= ACCU_fill_end_work_BYTES &&
               (ACCU_fill_end_code_OFFSET + CLX_BODY_OFFSET) % 32 == 0 &&
               (ACCU_fill_end_work_OFFSET & 0x1fff) >= COP1_WINDOW_INDEX + CLX_INPUT_WORDS * 4,
               "Aligned code and disjoint operand and observer cache indices");

extern const uint32_t clx_image[], clx_open[], clx_body[], clx_close[], clx_end[];
typedef void (*clx_run)(const uint32_t *, const uint32_t *, unsigned, struct clx_sample *);

static inline uint32_t clx_load(bool fp, unsigned base, unsigned reg, unsigned offset)
{
    return (fp ? 0xc4000000u : 0x8c000000u) | (base << 21) | (reg << 16) | offset;
}

static CLX_CODE void clx_select(struct clx_row *row, unsigned cell)
{
    memset(row, 0, sizeof *row);
    if (cell < CLX_WARM_CELLS) {
        row->path = cell / 4;
        row->pitch = cell & 2 ? 16 : 4;
        row->repeats = CLX_REPEATS;
        row->schedule = cell & 1;
    } else if (cell < CLX_WARM_CELLS + CLX_ONE_CELLS) {
        const unsigned n = cell - CLX_WARM_CELLS;
        row->path = n & 4 ? CLX_LWC1_LW : CLX_LW_LWC1;
        row->pitch = 16;
        row->repeats = 1;
        row->cold = (n >> 1) & 1;
        row->schedule = n & 1;
    } else {
        row->path = CLX_COMPOSE;
        row->pitch = 16;
        row->repeats = CLX_REPEATS;
        row->schedule = 2 + cell - CLX_WARM_CELLS - CLX_ONE_CELLS;
    }
}

static CLX_CODE void clx_measure(struct clx_row *row, uint32_t *code, uint32_t *operand)
{
    const bool composition = row->path == CLX_COMPOSE;
    const unsigned pitch = row->pitch / sizeof *operand;
    const uint32_t first = (uintptr_t)(operand + (composition ? 8 : pitch));
    const uint32_t second = composition ? (uintptr_t)(operand + 12) : CLX_FLOAT_B;
    uint32_t expected_gp[] = {CLX_SENTINEL, CLX_SENTINEL};
    uint32_t expected_fp[] = {CLX_SENTINEL, CLX_SENTINEL, CLX_SENTINEL};
    if (composition) {
        row->slots[0] = clx_load(false, 4, 8, 0);
        row->slots[1] = clx_load(false, 4, 10, 16);
        row->slots[2 + (row->schedule == 2)] = clx_load(true, 8, 8, 0);
        row->slots[3 + (row->schedule != 4)] = clx_load(true, 10, 10, 0);
        row->slots[row->schedule] = 0x24420001u; /* ADDIU v0,v0,1 */
        row->slots[5] = 0x460a4302u; /* MUL.S f12,f8,f10 */
        expected_gp[0] = first;
        expected_gp[1] = second;
        expected_fp[0] = CLX_FLOAT_A;
        expected_fp[1] = CLX_FLOAT_B;
        expected_fp[2] = CLX_PRODUCT;
    } else {
        const struct clx_pair *const pair = &clx_pairs[row->path];
        row->slots[0] = clx_load(pair->first_fp, 4, 8, 0);
        row->slots[1 + row->schedule] =
            clx_load(pair->second_fp, pair->dependent ? 8 : 5, pair->second_reg, 0);
        (pair->first_fp ? expected_fp : expected_gp)[0] = first;
        (pair->second_fp ? expected_fp : expected_gp)[(pair->second_reg - 8) / 2] = second;
    }
    accu_install_code(code + CLX_BODY_OFFSET / 4, row->slots, sizeof row->slots);

    uint32_t backing[CLX_INPUT_WORDS + 2 * CLX_GUARD_WORDS];
    const unsigned nwords = sizeof backing / sizeof *backing;
    for (unsigned i = 0; i < nwords; ++i)
        backing[i] = 0xc21880d1u ^ (0x01030507u * i);
    backing[CLX_GUARD_WORDS] = first;
    backing[CLX_GUARD_WORDS + pitch] = second;
    backing[CLX_GUARD_WORDS + 8] = CLX_FLOAT_A;
    backing[CLX_GUARD_WORDS + 12] = CLX_FLOAT_B;
    uint32_t *const cached = operand - CLX_GUARD_WORDS;
    volatile uint32_t *const ram = UncachedAddr(cached);
    data_cache_hit_writeback_invalidate(cached, sizeof backing);
    for (unsigned i = 0; i < nwords; ++i)
        ram[i] = backing[i];
    __asm__ volatile("sync" ::: "memory");

    struct clx_sample *const live = (void *)ACCU_SCRATCH(fill_end_work);
    ((clx_run)code)(operand, operand + pitch, row->repeats | (row->cold ? CLX_COLD : 0), live);
    row->sample = *live;
    if (!accu_count_phase_cycles(live->stamp, &row->clocks))
        row->flags |= CLX_BAD_CLOCK;
    if (memcmp(live->gp, expected_gp, sizeof expected_gp) ||
        memcmp(live->fp, expected_fp, sizeof expected_fp) ||
        live->additions != (composition ? row->repeats : 0) || live->fcsr)
        row->flags |= CLX_BAD_VALUE;

    const unsigned offset[] = {0, pitch, 8, 12};
    data_cache_hit_writeback_invalidate(cached, sizeof backing);
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t tag = ((PhysicalAddr(operand + offset[i]) >> 4) & 0xffffff00u) | 0xc0;
        const uint32_t pre = live->pre[i], post = live->post[i];
        if ((row->cold && i == 1 ? (pre & 0xc0) != 0 : (pre & 0xffffffc0u) != tag) ||
            (post & 0xffffffc0u) != tag)
            row->flags |= CLX_BAD_TAG;
        row->backing[i] = ram[CLX_GUARD_WORDS + offset[i]];
    }
    for (unsigned i = 0; i < nwords; ++i)
        if (ram[i] != backing[i])
            row->flags |= CLX_BAD_VALUE;
    const volatile uint32_t *const backing_code = UncachedAddr(code);
    for (unsigned i = 0; i < CLX_CODE_BYTES / sizeof *code; ++i) {
        const unsigned first_slot = CLX_BODY_OFFSET / sizeof *code;
        const uint32_t wanted = i >= first_slot && i < first_slot + CLX_SLOTS ?
                                row->slots[i - first_slot] : clx_image[i];
        if (backing_code[i] != wanted)
            row->flags |= CLX_BAD_CODE;
    }
}

static inline void clx_score_exact(struct accu_result *result, int32_t clocks, int32_t expected)
{
    /* The original #797 row reports Count units. Round a half-Count miss
     * away from zero when forwarding it, while keeping exact clocks in RAW. */
    const int32_t delta = clocks - expected;
    if (delta)
        accu_timing_check(result, expected / 2 + (delta + (delta > 0 ? 1 : -1)) / 2,
                          expected / 2, expected / 2);
}

static CLX_CODE void clx_score(struct accu_result *result, const struct clx_report *report)
{
    /* NEC VR4300 User's Manual U10504EJ7V0UM00, §§3.2.1, 4.6.5,
     * 7.5.6 and Tables 7-13/7-14. Independent resident loads cost one
     * cycle, while a following use of a loaded operand adds an interlock.
     * Ordinary MUL.S uses five cycles. Its immediate loaded input adds
     * one interlock in the composition schedules. */
    for (unsigned v = 0; v < CLX_VISITS; ++v) {
        const struct clx_row *const rows = report->rows[v];
        for (unsigned i = 0; i < CLX_CELLS; ++i) {
            const struct clx_row *const row = &rows[i];
            if (row->cold) {
                const int32_t delta = (int32_t)row->clocks - rows[i - 2].clocks;
                if (delta <= 0)
                    clx_score_exact(result, delta, 1);
                continue;
            }
            unsigned extra;
            if (row->path == CLX_COMPOSE) {
                extra = 4 + (row->schedule != 4);
            } else {
                extra = clx_pairs[row->path].dependent && !row->schedule;
            }
            clx_score_exact(result, row->clocks, 2 + row->repeats * (CLX_SLOTS + 3 + extra));
        }
    }
}

static CLX_CODE void clx_capture(struct accu_result *result)
{
    (void)result;
    struct clx_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    report->elapsed = TICKS_READ() - report->elapsed;
    accu_probe_capture(COP1_EDGE_ID, report, sizeof *report);
}

static CLX_CODE void cross_bank_loads(struct accu_result *result)
{
    struct clx_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(fill_end_code);
    uint32_t *const operand = (void *)(ACCU_SCRATCH(cop1_cache_window) + COP1_WINDOW_INDEX);
    const volatile uint32_t *const ai_length = (void *)0xa4500004u;
    const uint32_t start = TICKS_READ();
    memset(report, 0, sizeof *report);
    report->magic = CLX_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct clx_row);
    report->visits = CLX_VISITS;
    report->cells = CLX_CELLS;
    report->code = (uintptr_t)code;
    report->open = (uintptr_t)(code + (clx_open - clx_image));
    report->body = (uintptr_t)(code + (clx_body - clx_image));
    report->close = (uintptr_t)(code + (clx_close - clx_image));
    report->data = (uintptr_t)operand;
    report->live = (uintptr_t)ACCU_SCRATCH(fill_end_work);
    report->elapsed = start;
    accu_after_cleanup(clx_capture);
    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (!prepare_video(false) || !snapshot(&report->before, false) || *ai_length ||
        !(report->before.ri & 0xffu) || vi[9] || vi[10] != 0x03ff0000u ||
        (clx_end - clx_image) * sizeof *code != CLX_CODE_BYTES) {
        accu_exact(result, report->flags = CLX_BAD_SETUP, 0);
        return;
    }
    report->vi_h = vi[9];
    report->vi_v = vi[10];
    report->ai_before = *ai_length;
    accu_install_code(code, clx_image, CLX_CODE_BYTES);
    for (unsigned v = 0; v < CLX_VISITS; ++v) {
        for (unsigned i = 0; i < CLX_CELLS; ++i) {
            const unsigned cell = v ? CLX_CELLS - 1 - i : i;
            struct clx_row *const row = &report->rows[v][cell];
            clx_select(row, cell);
            clx_measure(row, code, operand);
            report->flags |= row->flags;
            ++report->complete;
        }
    }
    report->ai_after = *ai_length;
    if (!snapshot(&report->after, false) || report->ai_after ||
        ((report->before.ri ^ report->after.ri) & ~0x10000u))
        report->flags |= CLX_BAD_SETUP;
    if (report->flags)
        accu_exact(result, report->flags, 0);
    else
        clx_score(result, report);
}

#undef CLX_CODE
#undef CLX_DATA
