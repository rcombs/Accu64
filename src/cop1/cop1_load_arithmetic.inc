#include "cop1_load_arithmetic_layout.h"

#define CLA_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.102.cop1_load_arithmetic")))
#define CLA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.102.cop1_load_arithmetic")))

enum {
    CLA_MAGIC = 0x434c4131, /* CLA1 */
    CLA_VISITS = 2, CLA_INPUT_WORDS = 16, CLA_GUARD_WORDS = 4,
    CLA_BAD_SETUP = 1, CLA_BAD_TAG = 2, CLA_BAD_RESULT = 4, CLA_BAD_BACKING = 8,
    CLA_SHAM = 0, CLA_MUL, CLA_ADD,
    CLA_INDEPENDENT = 0, CLA_FIRST, CLA_LAST,
    CLA_LARGE = 0, CLA_FINITE,
};

struct cla_case { uint8_t loads, source; };

static const struct cla_case cla_cases[] CLA_DATA = {
    {1, CLA_INDEPENDENT}, {1, CLA_LAST},
    {4, CLA_INDEPENDENT}, {4, CLA_FIRST}, {4, CLA_LAST},
};
static const uint32_t cla_operands[] CLA_DATA = {0x3fc00000, 0x3fa00000, 0xbfa00000, 0x3fe00000};
static const uint32_t cla_right[] CLA_DATA = {0x47800000, 0x40200000};
static const uint32_t cla_results[2][2][2] CLA_DATA = {
    {{0x47c00000, 0x47e00000}, {0x40700000, 0x408c0000}},
    {{0x478000c0, 0x478000e0}, {0x40800000, 0x40880000}},
};

enum { CLA_CASES = 2 + 2 * 2 * (sizeof cla_cases / sizeof *cla_cases),
       CLA_ROWS = CLA_VISITS * CLA_CASES * 2 };

struct cla_sample {
    uint32_t open[3], close[3], arithmetic, loaded[4], loops, fcsr;
    uint32_t d_before[4], d_after[4], i_before[CLA_TIMED_LINES], i_after[CLA_TIMED_LINES];
};

struct cla_row {
    uint32_t visit, loads, op, source, right, spaced, flags;
    struct cla_sample sample;
};

struct cla_report {
    uint32_t magic, version, complete, flags, stride, repeats;
    uint32_t code, open, body, arithmetic, close, data, live, vi_h, vi_v, ai_before, ai_after;
    struct mix_state before, after;
    struct cla_row rows[CLA_ROWS];
};

_Static_assert(sizeof(struct cla_sample) == CLA_SAMPLE_BYTES &&
               offsetof(struct cla_sample, d_before) == CLA_D_BEFORE &&
               offsetof(struct cla_sample, i_after) == CLA_I_AFTER &&
               offsetof(struct cla_report, rows) == 140 &&
               sizeof(struct cla_row) == 144 && sizeof(struct cla_report) <= ACCU_probe_packet_BYTES,
               "COP1 load/arithmetic packet ABI");
_Static_assert(CLA_CODE_BYTES <= ACCU_fill_end_code_BYTES && CLA_SAMPLE_BYTES <= ACCU_fill_end_work_BYTES &&
               (ACCU_fill_end_code_OFFSET + CLA_BODY_OFFSET) % 32 == 0 &&
               COP1_WINDOW_INDEX >= CLA_GUARD_WORDS * sizeof(uint32_t) &&
               COP1_WINDOW_INDEX + (CLA_INPUT_WORDS + CLA_GUARD_WORDS) * sizeof(uint32_t) <=
                   ACCU_cop1_cache_window_BYTES &&
               ((ACCU_fill_end_work_OFFSET & 0x1fff) >= COP1_WINDOW_INDEX + CLA_INPUT_WORDS * sizeof(uint32_t)),
               "Aligned instruction lines and disjoint operand and observer data indices");

extern const uint32_t cla_image[], cla_open[], cla_body[], cla_arithmetic[], cla_close[];
typedef void (*cla_run)(const uint32_t *, uint32_t, struct cla_sample *);

static inline uint32_t cla_seed(unsigned word)
{
    if (word >= CLA_GUARD_WORDS && word < CLA_GUARD_WORDS + CLA_INPUT_WORDS && !(word & 3))
        return cla_operands[(word - CLA_GUARD_WORDS) / 4];
    return 0xa1c8756bu ^ (word * 0x10203u);
}

static CLA_CODE void cla_measure(struct cla_row *row, uint32_t *code, uint32_t *operand)
{
    uint32_t image[CLA_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, cla_image, sizeof image);
    uint32_t *const slots = image + CLA_BODY_OFFSET / sizeof *image;
    for (unsigned i = 0; i < row->loads; ++i)
        slots[CLA_LOAD_SLOTS - row->spaced - row->loads + i] = 0xc4800000u | (i * 2 << 16) | (i * 16);
    if (row->op != CLA_SHAM) {
        const unsigned source = row->source == CLA_INDEPENDENT ? 10 :
                                row->source == CLA_FIRST ? 0 : 2 * (row->loads - 1);
        slots[CLA_LOAD_SLOTS] = 0x46080300u | (source << 11) | (row->op == CLA_MUL ? 2 : 0);
    }
    accu_install_code(code, image, sizeof image);

    uint32_t *const cached = operand - CLA_GUARD_WORDS;
    const unsigned words = CLA_INPUT_WORDS + 2 * CLA_GUARD_WORDS;
    volatile uint32_t *const ram = UncachedAddr(cached);
    data_cache_hit_writeback_invalidate(cached, words * sizeof *ram);
    for (unsigned i = 0; i < words; ++i)
        ram[i] = cla_seed(i);
    __asm__ volatile("sync" ::: "memory");

    struct cla_sample *const live = (void *)ACCU_SCRATCH(fill_end_work);
    ((cla_run)code)(operand, cla_right[row->right], live);
    row->sample = *live;

    const struct cla_sample *const s = &row->sample;
    const uint32_t unused = 0x40000000;
    const unsigned last = row->loads == 4 && row->source == CLA_LAST;
    const uint32_t expected = row->op ? cla_results[row->op - 1][row->right][last] : unused;
    if (s->arithmetic != expected || s->loops != CLA_REPEATS || s->fcsr)
        row->flags |= CLA_BAD_RESULT;

    for (unsigned i = 0; i < sizeof s->loaded / sizeof *s->loaded; ++i) {
        const uint32_t tag = ((PhysicalAddr(operand + 4 * i) >> 4) & 0x0fffff00u) | 0xc0;
        if ((s->d_before[i] & 0x0fffffc0u) != tag || (s->d_after[i] & 0x0fffffc0u) != tag)
            row->flags |= CLA_BAD_TAG;
        if (s->loaded[i] != (i < row->loads ? cla_operands[i] : unused))
            row->flags |= CLA_BAD_RESULT;
    }
    for (unsigned i = 0; i < CLA_TIMED_LINES; ++i) {
        const uint32_t address = PhysicalAddr(code) + CLA_OPEN_OFFSET + i * 32;
        const uint32_t tag = ((address >> 4) & 0x0fffff00u) | 0x80;
        if ((s->i_before[i] & 0x0fffffc0u) != tag || (s->i_after[i] & 0x0fffffc0u) != tag)
            row->flags |= CLA_BAD_TAG;
    }
    for (unsigned i = 0; i < words; ++i)
        if (ram[i] != cla_seed(i))
            row->flags |= CLA_BAD_BACKING;
}

static CLA_CODE void cla_score(struct accu_result *result, const struct cla_report *report)
{
    /* The direct cold calibration gave identical Count spans in both orders. */
    static const int32_t spaced_count[3][2] CLA_DATA = {{321, 321}, {353, 449}, {385, 385}};
    for (unsigned i = 0; i < report->complete; i += 2) {
        const struct cla_row *const first = &report->rows[i];
        const struct cla_sample *const adjacent = &report->rows[i + first->spaced].sample;
        const struct cla_sample *const spaced = &report->rows[i + 1 - first->spaced].sample;
        const int32_t a = (int32_t)(adjacent->close[0] - adjacent->open[2]);
        const int32_t b = (int32_t)(spaced->close[0] - spaced->open[2]);
        const int32_t delta = first->source == CLA_LAST ? CLA_REPEATS / 2 : 0;
        const int32_t reference = spaced_count[first->op][first->right];
        accu_timing_check(result, a - b, delta, delta);
        accu_timing_check(result, b, reference, reference);
    }
}

static CLA_CODE void cached_load_arithmetic(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct cla_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const operand = (void *)(ACCU_SCRATCH(cop1_cache_window) + COP1_WINDOW_INDEX);
    uint32_t *const code = (void *)ACCU_SCRATCH(fill_end_code);
    const volatile uint32_t *const ai_length = (void *)0xa4500004u;
    const uint32_t table = sizeof cla_cases / sizeof *cla_cases;
    memset(report, 0, sizeof *report);
    report->magic = CLA_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct cla_row);
    report->repeats = CLA_REPEATS;
    report->code = (uintptr_t)code;
    report->open = (uintptr_t)(code + (cla_open - cla_image));
    report->body = (uintptr_t)(code + (cla_body - cla_image));
    report->arithmetic = (uintptr_t)(code + (cla_arithmetic - cla_image));
    report->close = (uintptr_t)(code + (cla_close - cla_image));
    report->data = (uintptr_t)operand;
    report->live = (uintptr_t)ACCU_SCRATCH(fill_end_work);

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (!prepare_video(false) || !snapshot(&report->before, false) || *ai_length ||
        !(report->before.ri & 0xffu)) {
        report->flags = CLA_BAD_SETUP;
        goto done;
    }
    report->vi_h = vi[9];
    report->vi_v = vi[10];
    report->ai_before = *ai_length;
    if (report->vi_h || report->vi_v != 0x03ff0000u) {
        report->flags = CLA_BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < CLA_VISITS; ++visit) {
        for (unsigned i = 0; i < 2 * CLA_CASES; ++i) {
            const unsigned cell = visit & 1 ? 2 * CLA_CASES - 1 - i : i;
            const unsigned index = cell / 2;
            struct cla_row *const row = &report->rows[report->complete++];
            row->visit = visit;
            row->spaced = cell & 1;
            if (index < 2) {
                row->loads = index ? 4 : 1;
                row->op = CLA_SHAM;
            } else {
                const unsigned group = (index - 2) / table;
                const struct cla_case *const arm = &cla_cases[(index - 2) % table];
                row->loads = arm->loads;
                row->source = arm->source;
                row->op = CLA_MUL + group / 2;
                row->right = group % 2;
            }
            cla_measure(row, code, operand);
            report->flags |= row->flags;
        }
    }
    report->ai_after = *ai_length;
    if (!snapshot(&report->after, false) || report->ai_after ||
        ((report->before.ri ^ report->after.ri) & ~0x10000u))
        report->flags |= CLA_BAD_SETUP;

done:
    const size_t bytes = offsetof(struct cla_report, rows) + report->complete * sizeof(struct cla_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(COP1_EDGE_ID, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags && report->complete == CLA_ROWS)
        cla_score(result, report);
}

#undef CLA_CODE
#undef CLA_DATA
