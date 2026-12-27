#include "sp_narrow_store_fetch_layout.h"

enum { SNF_NOP, SNF_SB, SNF_SW, SNF_STORES };
enum { SNF_REG, SNF_SAME, SNF_NEIGHBOR, SNF_FOLLOWERS };
enum {
    SNF_MAGIC = 0x534e4631, /* SNF1 */
    SNF_MATRIX = 2 * SNF_STORES * SNF_FOLLOWERS,
    SNF_LOOP_CASES = 4, SNF_CASES = SNF_MATRIX + SNF_LOOP_CASES,
    SNF_ROWS = SNF_CASES * PHASES,
};

struct snf_row {
    struct snl_observation sample;
    uint32_t clocks, word_after, flags;
    int32_t contrast;
};
struct snf_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    uint32_t fcsr;
    struct snf_row rows[SNF_ROWS];
};
#define SNF_PACKET (*(struct snf_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t snf_images[], snf_loops[];

_Static_assert(offsetof(struct snf_packet, rows) == 92 && sizeof(struct snf_row) == 52 &&
               sizeof(SNF_PACKET) <= ACCU_probe_packet_BYTES, "SNF1 trace layout");

static unsigned snf_store(unsigned which)
{
    return which % SNF_STORES;
}

static unsigned snf_follower(unsigned which)
{
    return which / SNF_STORES % SNF_FOLLOWERS;
}

/* Taken and annulled rows share each image. The +0x00 byte differs by
   exactly the bit consumed by the branch, and all stores remain disabled. */
static uint32_t snf_initial(unsigned which)
{
    return which >= SNF_MATRIX && !(which & 1) ? input[0] ^ 0x01000000u : input[0];
}

static uint32_t snf_word(unsigned which, uint32_t initial)
{
    if (which < SNF_MATRIX) {
        if (snf_store(which) == SNF_SB)
            return (uint32_t)SNL_STORE_BYTE << 24;
        if (snf_store(which) == SNF_SW)
            return SNF_STORE_WORD;
    }
    return initial;
}

static uint32_t snf_value(unsigned which, uint32_t word)
{
    if (which >= SNF_MATRIX) {
        const bool taken = which & 1;
        const bool add = (which - SNF_MATRIX) / 2;
        return taken ? SNL_ITERATIONS | (add ? 0x41000000u : 0) : 0;
    }
    const unsigned follower = snf_follower(which);
    if (follower == SNF_REG)
        return SNL_STORE_BYTE;
    return (follower == SNF_SAME ? word : input[1]) >> 24;
}

static void snf_visit(uintptr_t target, unsigned which, unsigned phase)
{
    struct snf_packet *const p = &SNF_PACKET;
    struct snf_row *const row = &p->rows[p->count++];
    const uint32_t initial = snf_initial(which);
    const uint32_t expected = snf_word(which, initial);
    data[0] = initial;
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = target, .data = (uintptr_t)data, .seed = SNF_STORE_WORD,
        .origin = p->origin, .phase = phase, .sample = &row->sample,
    };
    ((snl_runner *)(uintptr_t)p->code)(&plan, 0, p->code);
    row->word_after = data[0];
    row->flags = snl_check_phase(&plan, &row->clocks);
    if (row->sample.value != snf_value(which, expected))
        row->flags |= BAD_RESULT;
    if (!check_data(expected))
        row->flags |= BAD_DATA;
    p->flags |= row->flags;
}

static void snf_measure(bool reverse)
{
    struct snf_packet *const p = &SNF_PACKET;
    const uintptr_t target = DMEM + SNL_CODE_OFFSET;
    uint32_t saved_fcsr;
    __asm__ volatile("cfc1 %0,$31" : "=r"(saved_fcsr));
    __asm__ volatile("ctc1 $zero,$31; nop; nop; nop" ::: "memory");
    data[-1] = data[4] = GUARD;
    for (unsigned i = 0; i < 4; ++i)
        data[i] = input[i];
    for (unsigned i = 0; i < SNF_CASES; ++i) {
        const unsigned which = reverse ? SNF_CASES - 1 - i : i;
        const uint32_t *const source = which < SNF_MATRIX ? snf_images + which * (SNL_BODY_BYTES / 4) :
            snf_loops + (which - SNF_MATRIX) / 2 * (SNL_BODY_BYTES / 4);
        prepare_image(target, source);
        if (!check_image(target, source)) {
            p->flags |= BAD_IMAGE;
            break;
        }
        for (unsigned k = 0; k < PHASES; ++k)
            snf_visit(target, which, reverse ? PHASES - 1 - k : k);
        if (!check_image(target, source)) {
            p->flags |= BAD_IMAGE;
            break;
        }
    }
    __asm__ volatile("cfc1 %0,$31" : "=r"(p->fcsr));
    __asm__ volatile("ctc1 %0,$31; nop; nop; nop" :: "r"(saved_fcsr) : "memory");
    if (p->fcsr)
        p->flags |= BAD_RESULT;
}

static int32_t snf_phase_zero(unsigned which)
{
    if (which >= SNF_MATRIX)
        return which & 1 ? 2381 : 2141;
    const bool load = snf_follower(which) != SNF_REG;
    const bool store = snf_store(which) != SNF_NOP;
    const bool adjacent = which < SNF_STORES * SNF_FOLLOWERS;
    /* Calibrated on original hardware. The posted store adds three
       clocks with only register work after it. An adjacent LBU adds
       three further clocks, for either source word. */
    return 215 + 27 * load + 3 * store + 3 * (store && load && adjacent);
}

static void snf_grade(bool reverse)
{
    struct snf_packet *const p = &SNF_PACKET;
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned cell = reverse ? SNF_ROWS - 1 - i : i;
        const unsigned which = cell / PHASES;
        const unsigned control = which < SNF_MATRIX ? which - snf_store(which) : SNF_MATRIX + (which & 1);
        const unsigned ref_cell = control * PHASES + cell % PHASES;
        const unsigned ref = reverse ? SNF_ROWS - 1 - ref_cell : ref_cell;
        struct snf_row *const row = &p->rows[i];
        row->contrast = (int32_t)row->clocks - (int32_t)p->rows[ref].clocks;
        const int32_t expected = snf_phase_zero(which) - (int32_t)(cell % PHASES % 3);
        if ((int32_t)row->clocks != expected || row->contrast != snf_phase_zero(which) - snf_phase_zero(control))
            row->flags |= BAD_TIMING;
        p->flags |= row->flags;
    }
}

static void snf_run(struct accu_result *result, unsigned profile)
{
    struct snf_packet *const p = &SNF_PACKET;
    const bool reverse = profile == SNF_REVERSE;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SNF_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->code = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);
    p->elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    p->before = snl_state();
    if (!quiet(p->before))
        p->flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    if (!p->flags) {
        accu_install_code((void *)(uintptr_t)p->code, sp_cpu_clock, SCT_RUNNER_BYTES);
        snf_measure(reverse);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status ||
        p->before.pc != p->after.pc || ((p->before.ri ^ p->after.ri) & ~RI_BANK))
        p->flags |= BAD_DEVICE;
    if (!p->flags)
        snf_grade(reverse);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct snf_packet, rows) + p->count * sizeof *p->rows);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}
