#include "rdp_end_ram_layout.h"

enum {
    ERA_ID = 2482, ERA_MAGIC = 0x45524131, /* ERA1 */
    ERA_PASS = 6 * PHASES, ERA_ROWS = 2 * (PHASES + ERA_PASS),
    ERA_RI_BANK = 1u << 16, ERA_RI_ENABLE = 1u << 17, ERA_WRAP_ROOM = 1u << 22,
    ERA_BAD_DEVICE = 1, ERA_BAD_PHASE = 2, ERA_BAD_VALUE = 4, ERA_BAD_ANCHOR = 8,
    ERA_SHAM_WORD = 0x1234, ERA_RAM_WORD = 0x31ca79e5, ERA_PRIMER_WORD = 0x624ea18b,
    ERA_RAM_OFFSET = 0x10, ERA_PRIMER_OFFSET = 0x50,
};
enum { ERA_STATUS, ERA_END, ERA_RAM, ERA_SHAM };

static const uint8_t era_single[] = {28, 27, 27};
static const uint8_t era_ram[] = {38, 37, 38};

struct era_sample {
    uint32_t stamp[6], edge[2], ri[2], prime_stamp, prime_value, value, used, early;
};
struct era_row {
    uint32_t target, dependent, phase, order, flags, clocks, open_half, close_half, residue, relative;
    uint32_t status_before, status_after;
    struct era_sample raw;
};
struct era_context {
    uint32_t ram, primer, end, status;
};
struct era_packet {
    uint32_t magic, stride, count, complete, flags, origin, anchor, end_anchor;
    uint32_t ri_before, ri_after;
    struct era_context context;
    uint32_t code, open, load, close;
    uint32_t vi_control, vi_h, vi_v, elapsed;
    struct era_row rows[ERA_ROWS];
};

extern const uint32_t accu_era_image[], accu_era_end[];
typedef void era_sampler(uintptr_t, uintptr_t, struct era_sample *, unsigned);

_Static_assert(ERA_CODE == ACCU_SCRATCH_BASE + ACCU_dcr_code_OFFSET &&
    ERA_CODE_BYTES <= ACCU_dcr_code_BYTES && sizeof(struct era_sample) <= ACCU_dcr_work_BYTES &&
    sizeof(struct era_packet) <= ACCU_probe_packet_BYTES, "ERA1 sampler and trace scratch");
_Static_assert((ACCU_dcr_source_OFFSET + ERA_RAM_OFFSET) / 2048 ==
    (ACCU_dcr_source_OFFSET + ERA_PRIMER_OFFSET) / 2048, "ERA1 same-page RAM primer");
_Static_assert(sizeof(struct era_row) == 108 && offsetof(struct era_packet, rows) == 88 &&
    offsetof(struct era_sample, edge) == ERA_EDGE &&
    offsetof(struct era_sample, prime_stamp) == ERA_PRIME_STAMP &&
    offsetof(struct era_sample, early) == ERA_EARLY, "ERA1 raw layout");

static void era_measure(struct era_row *r, const struct era_context *context, uint32_t *origin,
                        bool first, unsigned target, unsigned dep, unsigned phase, unsigned order)
{
    static const uintptr_t registers[] = {0xa410000c, 0xa4100004};
    *r = (struct era_row){.target = target, .dependent = dep, .phase = phase, .order = order};
    const uintptr_t address = target == ERA_RAM ? context->ram : target == ERA_SHAM ? 0 : registers[target];
    const uint32_t ops[] = {target == ERA_SHAM ? 0x00a01025 : 0x8c820000,
                           dep ? 0x00403825 : 0x00a03825}; /* OR a3,v0/a1,zero */
    accu_install_code(ACCU_SCRATCH(dcr_code) + ERA_BODY, ops, sizeof ops);
    struct era_sample *const sample = UncachedAddr(ACCU_SCRATCH(dcr_work));
    *sample = (struct era_sample){0};
    r->status_before = dpc[DPC_STATUS];
    while (TICKS_READ() >= UINT32_MAX - 32768u) {}
    ((era_sampler *)(uintptr_t)ERA_CODE)(address, context->primer, sample, phase);
    r->raw = *sample;
    r->status_after = dpc[DPC_STATUS];
    const struct era_sample *const s = &r->raw;
    const uint32_t expected = target == ERA_STATUS ? context->status : target == ERA_END ? context->end :
                              target == ERA_RAM ? ERA_RAM_WORD : ERA_SHAM_WORD;
    if (r->status_before != context->status || r->status_after != context->status ||
        dpc[DPC_CURRENT] != context->end ||
        (*mi_interrupt & MI_DP))
        r->flags |= ERA_BAD_DEVICE;
    const uint32_t post_ri = *ri;
    if (!s->edge[1] || s->edge[1] - s->edge[0] > 96 ||
        (s->ri[0] ^ s->ri[1]) != ERA_RI_BANK || (s->ri[1] ^ post_ri) ||
        s->prime_stamp - s->edge[1] < ERA_SETTLE || s->prime_stamp - s->edge[1] > ERA_SETTLE + 128 ||
        s->stamp[2] - s->prime_stamp > 64 || !accu_count_phase_cycles(s->stamp, &r->clocks) ||
        2u * (s->stamp[2] % 3u) + s->stamp[1] - s->stamp[0] - 1u != phase)
        r->flags |= ERA_BAD_PHASE;
    if (s->prime_value != ERA_PRIMER_WORD || s->value != expected || s->used != expected ||
        s->early != (dep ? expected : ERA_SHAM_WORD))
        r->flags |= ERA_BAD_VALUE;
    if (first)
        *origin = s->stamp[2];
    r->open_half = s->stamp[1] - s->stamp[0] - 1;
    r->close_half = s->stamp[4] - s->stamp[3] - 1;
    r->residue = accu_count_phase_unwrap(phase, s->stamp[2], *origin) % 3;
}

static void era_capture_row(struct era_packet *p, unsigned target, unsigned dep, unsigned phase, unsigned order)
{
    struct era_row *const r = &p->rows[p->complete];
    era_measure(r, &p->context, &p->origin, !p->complete, target, dep, phase, order);
    ++p->complete;
    p->flags |= r->flags;
}

static unsigned era_reference(const struct era_row *rows)
{
    unsigned count[3] = {0};
    for (unsigned i = 0; i < PHASES; ++i)
        if (rows[i].clocks == 28)
            ++count[rows[i].residue];
    for (unsigned i = 0; i < 3; ++i)
        if (count[i] == 2 && count[(i + 1) % 3] == 0 && count[(i + 2) % 3] == 0)
            return i;
    return 3;
}

static unsigned era_expected(const struct era_row *r)
{
    if (r->target == ERA_SHAM)
        return 6;
    return (r->target == ERA_RAM ? era_ram[r->relative] : era_single[r->relative]) + r->dependent;
}

static void era_grade(struct accu_result *result, struct era_packet *p)
{
    p->anchor = era_reference(p->rows);
    p->end_anchor = era_reference(p->rows + ERA_ROWS - PHASES);
    if (p->anchor == 3 || p->anchor != p->end_anchor)
        p->flags |= ERA_BAD_ANCHOR;
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < ERA_ROWS; ++i) {
        struct era_row *const r = &p->rows[i];
        r->relative = (r->residue + 3 - p->anchor) % 3;
        const unsigned expected = era_expected(r);
        accu_timing_check(result, r->clocks, expected, expected);
    }
    for (unsigned phase = 0; phase < PHASES; ++phase)
        for (unsigned order = 0; order < 2; ++order) {
            const unsigned index = order ? 2 * ERA_PASS - 1 - phase : phase;
            const int step = order ? -PHASES : PHASES;
            const struct era_row *const end = p->rows + PHASES + index;
            const struct era_row *const ram_free = end + 2 * step;
            const int distance = end->relative == 2 ? 11 : 10;
            accu_timing_check(result, (int)end[step].clocks - (int)end->clocks, 1, 1);
            accu_timing_check(result, (int)ram_free[step].clocks - (int)ram_free->clocks, 1, 1);
            accu_timing_check(result, (int)ram_free->clocks - (int)end->clocks, distance, distance);
        }
}

static bool era_setup(struct era_context *context)
{
    volatile uint32_t *const ram = UncachedAddr(ACCU_SCRATCH(dcr_source) + ERA_RAM_OFFSET);
    volatile uint32_t *const prime = UncachedAddr(ACCU_SCRATCH(dcr_source) + ERA_PRIMER_OFFSET);
    context->ram = (uintptr_t)ram;
    context->primer = (uintptr_t)prime;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_commands), ACCU_dcr_commands_BYTES);
    *ram = ERA_RAM_WORD;
    *prime = ERA_PRIMER_WORD;
    volatile uint32_t *const commands = UncachedAddr(ACCU_SCRATCH(dcr_commands));
    commands[0] = 0xe9000000;
    commands[1] = 0;
    const uint32_t begin = PhysicalAddr(commands);
    context->end = begin + 8;
    dma_barrier();
    dpc[DPC_START] = begin;
    dpc[DPC_END] = context->end;
    dma_barrier();
    if (!drp_wait(context->end, true))
        return false;
    *mi_mode = 0x800;
    dma_barrier();
    if (!drp_wait(context->end, false) || (dpc[DPC_STATUS] & IDLE_GCLK_PIPE))
        return false;
    context->status = dpc[DPC_STATUS];
    accu_install_code(ACCU_SCRATCH(dcr_code), accu_era_image,
                      (accu_era_end - accu_era_image) * sizeof *accu_era_image);
    return true;
}

static bool era_idle_state(const struct era_context *context)
{
    return drp_idle() && dpc[DPC_END] == context->end &&
        *(const volatile uint32_t *)context->ram == ERA_RAM_WORD &&
        *(const volatile uint32_t *)context->primer == ERA_PRIMER_WORD;
}

static void era_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t cpu_status = C0_STATUS();
    C0_WRITE_STATUS(cpu_status & ~1u);
    const uint32_t start = TICKS_READ();
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_work), sizeof(struct era_sample));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof(struct era_packet));
    /* Keep trace publication from leaving dirty cached lines before the
       next alignment and prime, as in the idle DRP2 arm. */
    struct era_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    memset(p, 0, offsetof(struct era_packet, rows));
    p->magic = ERA_MAGIC;
    p->stride = sizeof(struct era_row);
    p->count = ERA_ROWS;
    p->anchor = p->end_anchor = 3;
    p->code = ERA_CODE;
    p->open = ERA_CODE + ERA_OPEN;
    p->load = ERA_CODE + ERA_BODY;
    p->close = ERA_CODE + ERA_CLOSE;
    p->ri_before = *ri;
    if (!drp_idle() || !(p->ri_before & ERA_RI_ENABLE) || !accu_probe_quiet_ntsc_video())
        goto bad_device;
    p->vi_control = vi[0];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    if (p->vi_control || p->vi_h || p->vi_v != 0x03ff0000u || !drp_idle() || !era_setup(&p->context))
        goto bad_device;

    /* Leave room for both reference sweeps and the reciprocal matrix.
       Count rollover would rotate the raw modulo-three phase labels. */
    while (TICKS_READ() >= UINT32_MAX - ERA_WRAP_ROOM) {}
    for (unsigned phase = 0; phase < PHASES; ++phase)
        era_capture_row(p, ERA_STATUS, 0, phase, 0);
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned i = 0; i < ERA_PASS; ++i) {
            const unsigned key = order ? ERA_PASS - 1 - i : i;
            era_capture_row(p, ERA_END + key / (2 * PHASES), key / PHASES % 2, key % PHASES, order);
        }
    for (unsigned phase = 0; phase < PHASES; ++phase)
        era_capture_row(p, ERA_STATUS, 0, PHASES - 1 - phase, 1);
    if (!era_idle_state(&p->context) || vi[0] || vi[9] || vi[10] != p->vi_v)
        p->flags |= ERA_BAD_DEVICE;
    goto finish;

bad_device:
    p->flags |= ERA_BAD_DEVICE;
finish:
    p->ri_after = *ri;
    if ((p->ri_before ^ p->ri_after) & ~ERA_RI_BANK)
        p->flags |= ERA_BAD_DEVICE;
    if (p->complete == p->count && !p->flags)
        era_grade(result, p);
    else
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(cpu_status);
    accu_probe_capture(ERA_ID, p, offsetof(struct era_packet, rows) + p->complete * sizeof p->rows[0]);
}
