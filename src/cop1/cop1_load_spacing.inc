#include "cop1_load_spacing_layout.h"
#include "rdp/rdp_test.h"

#define CLS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.99.cop1_load_spacing")))
#define CLS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.99.cop1_load_spacing")))

enum {
    CLS_MAGIC = 0x434c5331, /* CLS1 */
    CLS_VISITS = 2, CLS_OPERANDS = 4, CLS_WARM_REPEATS = 32, CLS_SHORT_REPEATS = 2,
    CLS_INPUT_BYTES = 64, CLS_GUARD_BYTES = 16, CLS_INPUT_OFFSET = COP1_WINDOW_INDEX,
    CLS_DATA_BYTES = CLS_INPUT_BYTES + 2 * CLS_GUARD_BYTES,
    CLS_SPLIT_STRIDE = COP1_WINDOW_LINE, CLS_SAME_STRIDE = sizeof(uint32_t),
    CLS_SENTINEL = 0x12340000, CLS_STORE = 0x40a00000,
    CLS_BAD_SETUP = 1, CLS_BAD_TAG = 2, CLS_BAD_VALUE = 4, CLS_BAD_CODE = 8,
};

enum cls_path { CLS_FP_DISTINCT, CLS_FP_SAME, CLS_GP_DISTINCT, CLS_GP_SAME, CLS_LOAD_STORE, CLS_STORE_LOAD };
struct cls_case { uint8_t path, length, stride, repeats; bool cold; };

#define CLS_WARM(stride, repeats) \
    {CLS_FP_DISTINCT, 2, stride, repeats, false}, {CLS_FP_DISTINCT, 4, stride, repeats, false}, \
    {CLS_FP_SAME, 2, stride, repeats, false}, {CLS_FP_SAME, 4, stride, repeats, false}, \
    {CLS_GP_DISTINCT, 2, stride, repeats, false}, {CLS_GP_DISTINCT, 4, stride, repeats, false}, \
    {CLS_GP_SAME, 2, stride, repeats, false}, {CLS_GP_SAME, 4, stride, repeats, false}, \
    {CLS_LOAD_STORE, 2, stride, repeats, false}, {CLS_STORE_LOAD, 2, stride, repeats, false}

static const struct cls_case cls_cases[] CLS_DATA = {
    CLS_WARM(CLS_SAME_STRIDE, CLS_WARM_REPEATS),
    CLS_WARM(CLS_SPLIT_STRIDE, CLS_WARM_REPEATS),
    CLS_WARM(CLS_SAME_STRIDE, CLS_SHORT_REPEATS),
    CLS_WARM(CLS_SPLIT_STRIDE, CLS_SHORT_REPEATS),
    {CLS_FP_DISTINCT, 4, CLS_SPLIT_STRIDE, 1, false},
    {CLS_FP_DISTINCT, 4, CLS_SPLIT_STRIDE, 1, true},
    {CLS_GP_DISTINCT, 4, CLS_SPLIT_STRIDE, 1, false},
    {CLS_GP_DISTINCT, 4, CLS_SPLIT_STRIDE, 1, true},
};
#undef CLS_WARM
enum { CLS_CASES = sizeof cls_cases / sizeof *cls_cases, CLS_COLD_PHASES = 3, CLS_COLD_FORMS = 2,
       CLS_ROWS = CLS_VISITS * 2 * (CLS_CASES + CLS_COLD_FORMS * (CLS_COLD_PHASES - 1)) };

struct cls_sample {
    uint32_t open, close, ordered;
    uint32_t gp[4], fp[4], before_tags[4], after_tags[4];
    uint32_t open_prev, close_next, cold_age;
};

struct cls_row {
    uint32_t visit, path, length, stride, repeats, cold, spaced, flags;
    struct cls_sample sample;
    uint32_t backing[4];
    uint32_t requested;
};

struct cls_report {
    uint32_t magic, version, complete, flags, stride, cases;
    uint32_t code, open, body, close, data, live, vi_h, vi_v, ai_before, ai_after;
    struct mix_state before, after;
    uint32_t origin;
    struct cls_row rows[CLS_ROWS];
};

_Static_assert(sizeof(struct cls_sample) == CLS_SAMPLE_BYTES &&
               offsetof(struct cls_sample, open_prev) == CLS_OPEN_PREV &&
               offsetof(struct cls_sample, close_next) == CLS_CLOSE_NEXT &&
               offsetof(struct cls_sample, before_tags) == CLS_PRE &&
               offsetof(struct cls_sample, after_tags) == CLS_POST &&
               offsetof(struct cls_sample, cold_age) == CLS_COLD_AGE &&
               offsetof(struct cls_report, rows) == 140 &&
               sizeof(struct cls_row) == 140 && sizeof(struct cls_report) <= ACCU_probe_packet_BYTES,
               "COP1 spacing sample and packet ABI");
_Static_assert(CLS_CODE_BYTES <= ACCU_fill_end_code_BYTES && CLS_WORK_BYTES <= ACCU_fill_end_work_BYTES &&
               (ACCU_fill_end_code_OFFSET + CLS_BODY_OFFSET) % 32 == 0 &&
               CLS_INPUT_OFFSET % COP1_WINDOW_LINE == 0 &&
               CLS_INPUT_OFFSET + CLS_INPUT_BYTES + CLS_GUARD_BYTES <= ACCU_cop1_cache_window_BYTES &&
               ((ACCU_fill_end_work_OFFSET & 0x1fff) + CLS_WORK_BYTES <= CLS_INPUT_OFFSET ||
                (ACCU_fill_end_work_OFFSET & 0x1fff) >= CLS_INPUT_OFFSET + CLS_INPUT_BYTES),
               "Fixed code and disjoint D-cache indices for operands and samples");

extern const uint32_t cls_runner[], cls_slots[], cls_open[], cls_close[];
typedef void (*cls_run)(void *, unsigned, unsigned, struct cls_sample *);

static inline int cls_store_slot(enum cls_path path)
{
    return path == CLS_LOAD_STORE ? 1 : path == CLS_STORE_LOAD ? 0 : -1;
}

static inline uint32_t cls_seed(unsigned operand)
{
    return 0x3f000000u + 0x00014000u * operand;
}

static inline uint32_t cls_guard(unsigned word)
{
    return 0xc21880d1u ^ (0x01030507u * word);
}

static CLS_CODE void cls_measure(struct cls_row *row, const struct cls_case *arm,
                                uint32_t *code, uint32_t *operand, uint32_t origin)
{
    static const unsigned gpr[] CLS_DATA = {2, 3, 5, 6}; /* v0, v1, a1, a2 */
    uint32_t slots[CLS_SLOTS] = {0};
    const int store = cls_store_slot(arm->path);
    const bool gp = arm->path == CLS_GP_DISTINCT || arm->path == CLS_GP_SAME;
    const bool same = arm->path == CLS_FP_SAME || arm->path == CLS_GP_SAME;
    uint32_t expected[4] = {CLS_SENTINEL, CLS_SENTINEL, CLS_SENTINEL, CLS_SENTINEL};
    for (unsigned i = 0; i < arm->length; ++i) {
        const unsigned reg = same ? 0 : i;
        const bool write = (int)i == store;
        const uint32_t opcode = write ? 0xe4000000u : gp ? 0x8c000000u : 0xc4000000u;
        const unsigned rt = write ? 8 : gp ? gpr[reg] : reg * 2;
        slots[i * (1 + row->spaced)] = opcode | ((8 + i) << 21) | (rt << 16);
        if (!write)
            expected[reg] = cls_seed(i);
    }
    accu_install_code(code + CLS_BODY_OFFSET / 4, slots, sizeof slots);

    const unsigned prefix = CLS_GUARD_BYTES / sizeof *operand, words = CLS_DATA_BYTES / sizeof *operand;
    uint32_t *const cached = operand - prefix;
    volatile uint32_t *const ram = UncachedAddr(cached);
    const unsigned stride = arm->stride / sizeof *operand;
    data_cache_hit_writeback_invalidate(cached, CLS_DATA_BYTES);
    for (unsigned i = 0; i < words; ++i)
        ram[i] = cls_guard(i);
    for (unsigned i = 0; i < CLS_OPERANDS; ++i)
        ram[prefix + i * stride] = cls_seed(i);
    __asm__ volatile("sync" ::: "memory");

    struct cls_sample *const live = (void *)ACCU_SCRATCH(fill_end_work);
    const unsigned age = 256 + 3 * row->visit + 2 * row->spaced + gp;
    live->cold_age = age;
    live->open_prev = row->requested;
    live->close_next = origin;
    ((cls_run)code)(operand, arm->stride, arm->repeats | (arm->cold ? CLS_COLD_BIT : 0), live);
    row->sample = *live;
    if (live->open - live->open_prev > 1 || live->close_next - live->close > 1 ||
        (arm->cold ? live->cold_age < age || live->cold_age > age + 4 : live->cold_age != 0))
        row->flags |= BAD_CLOCK;
    const unsigned phase = (2 * ((live->open - origin) % 3) + 1 - (live->open - live->open_prev)) % 6;
    if (arm->cold && phase != row->requested)
        row->flags |= BAD_CLOCK;

    for (unsigned i = 0; i < CLS_OPERANDS; ++i) {
        if (row->sample.gp[i] != (gp ? expected[i] : CLS_SENTINEL) ||
            row->sample.fp[i] != (gp ? CLS_SENTINEL : expected[i]))
            row->flags |= CLS_BAD_VALUE;
        const uint32_t tag = ((PhysicalAddr(operand) + i * arm->stride) >> 4 & 0xffffff00u) | 0xc0;
        const uint32_t before = row->sample.before_tags[i], after = row->sample.after_tags[i];
        if ((arm->cold && !i ? (before & 0xc0) != 0 : (before & 0xffffffc0u) != tag) ||
            (after & 0xffffffc0u) != tag)
            row->flags |= CLS_BAD_TAG;
    }

    data_cache_hit_writeback_invalidate(cached, CLS_DATA_BYTES);
    for (unsigned i = 0; i < words; ++i) {
        uint32_t wanted = cls_guard(i);
        for (unsigned j = 0; j < CLS_OPERANDS; ++j) {
            if (i == prefix + j * stride) {
                wanted = (int)j == store ? CLS_STORE : cls_seed(j);
                row->backing[j] = ram[i];
            }
        }
        if (ram[i] != wanted)
            row->flags |= CLS_BAD_VALUE;
    }
    const volatile uint32_t *const backing_code = UncachedAddr(code);
    for (unsigned i = 0; i < CLS_CODE_BYTES / sizeof *code; ++i) {
        const unsigned offset = i * sizeof *code;
        const uint32_t wanted = offset >= CLS_BODY_OFFSET && offset < CLS_BODY_OFFSET + sizeof slots ?
                                slots[i - CLS_BODY_OFFSET / sizeof *code] : cls_runner[i];
        if (backing_code[i] != wanted)
            row->flags |= CLS_BAD_CODE;
    }
}

static unsigned cls_clocks(const struct cls_sample *s)
{
    return 2 * (s->close - s->open) + (s->close_next - s->close) - (1 - (s->open - s->open_prev));
}

static CLS_CODE void cls_score(struct accu_result *result, const struct cls_report *report)
{
    for (unsigned i = 0; i < report->complete; ++i) {
        const struct cls_row *const r = &report->rows[i];
        const unsigned observed = cls_clocks(&r->sample);
        if (r->cold) {
            const unsigned expected = 49 + !r->spaced + (r->requested % 3 == 1);
            accu_timing_check(result, observed, expected, expected);
        } else {
            /* The opening stamp and two NOPs precede eight body slots
               and the three loop-control words. */
            const bool interlock = !r->spaced &&
                                   (r->path == CLS_FP_SAME || r->path == CLS_GP_SAME || r->path == CLS_STORE_LOAD);
            const unsigned base = 3 + (CLS_SLOTS + 3) * r->repeats;
            const unsigned stalls = interlock ? r->repeats * (r->length - 1) : 0;
            accu_timing_check(result, observed, base + stalls, base + stalls);
        }
    }
}

static CLS_CODE void cached_load_spacing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    struct cls_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const operand = (void *)(ACCU_SCRATCH(cop1_cache_window) + CLS_INPUT_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(fill_end_code);
    const volatile uint32_t *const ai_length = (void *)0xa4500004u;
    memset(report, 0, sizeof *report);
    report->magic = CLS_MAGIC;
    report->version = 4;
    report->stride = sizeof(struct cls_row);
    report->cases = CLS_CASES;
    report->code = (uintptr_t)code;
    report->body = (uintptr_t)code + CLS_BODY_OFFSET;
    report->open = (uintptr_t)(code + (cls_open - cls_runner));
    report->close = (uintptr_t)(code + (cls_close - cls_runner));
    report->data = (uintptr_t)operand;
    report->live = (uintptr_t)ACCU_SCRATCH(fill_end_work);

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (!prepare_video(false) || !accu_rdp_entry_phase(&report->origin) ||
        !snapshot(&report->before, false) || *ai_length ||
        !(report->before.ri & 0xffu) || (uintptr_t)(cls_slots - cls_runner) * sizeof *code != CLS_BODY_OFFSET) {
        report->flags = CLS_BAD_SETUP;
        goto done;
    }
    report->vi_h = vi[9];
    report->vi_v = vi[10];
    report->ai_before = *ai_length;
    if (report->vi_h || report->vi_v != 0x03ff0000u) {
        report->flags = CLS_BAD_SETUP;
        goto done;
    }

    accu_install_code(code, cls_runner, CLS_CODE_BYTES);
    for (unsigned visit = 0; visit < CLS_VISITS; ++visit) {
        for (unsigned i = 0; i < 2 * CLS_CASES; ++i) {
            const unsigned cell = visit & 1 ? 2 * CLS_CASES - 1 - i : i;
            const struct cls_case *const arm = &cls_cases[cell / 2];
            for (unsigned phase = 0; phase < (arm->cold ? CLS_COLD_PHASES : 1); ++phase) {
                struct cls_row *const row = &report->rows[report->complete++];
                *row = (struct cls_row){.visit = visit, .path = arm->path, .length = arm->length,
                    .stride = arm->stride, .repeats = arm->repeats, .cold = arm->cold, .spaced = cell & 1,
                    .requested = arm->cold ? phase + CLS_COLD_PHASES * visit : UINT32_MAX};
                cls_measure(row, arm, code, operand, report->origin);
                report->flags |= row->flags;
            }
        }
    }
    report->ai_after = *ai_length;
    if (!snapshot(&report->after, false) || report->ai_after ||
        ((report->before.ri ^ report->after.ri) & ~0x10000u))
        report->flags |= CLS_BAD_SETUP;

done:
    const size_t bytes = offsetof(struct cls_report, rows) + report->complete * sizeof(struct cls_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(COP1_EDGE_ID, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags && report->complete == CLS_ROWS)
        cls_score(result, report);
}

#undef CLS_DATA
#undef CLS_CODE
