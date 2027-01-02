#include "cart_read_lanes_layout.h"
#include "probe_capture.h"
#include "scratch_code.h"

#include <stddef.h>
#include <string.h>

enum { PRL_LW, PRL_LB, PRL_LBU, PRL_LH, PRL_LHU, PRL_LWL, PRL_LWR, PRL_FORMS };
enum {
    PRL_ID = 4167, PRL_MAGIC = 0x50524c31, /* PRL1 */
    /* An existing, fixed cartridge image: pi_serial.dfs payload +0x20.
       The n64tool recipe places DragonFS at ROM 0x6c4d0 and its payload
       begins 0x200 bytes into the image. */
    PRL_SOURCE = 0xb006c6f0u,
    PRL_FIRST = 0xa615c4c2u, PRL_SECOND = 0x5abbfb70u,
    PRL_MARK = 0x1006c980u, PRL_MARK_REVERSE = 0x1006c9c0u,
    PRL_REVERSE = 2,
    PRL_BAD_SETUP = 1, PRL_BAD_IO = 2, PRL_BAD_VALUE = 4, PRL_BAD_RESTORE = 8, PRL_BAD_CART = 16,
};
#define PRL_SEED (((uint64_t)PRL_SEED_HIGH << 32) | PRL_SEED_LOW)

static const struct prl_case { uint8_t form, offset; } prl_cases[] = {
    {PRL_LW, 0}, {PRL_LW, 4},
    {PRL_LB, 0}, {PRL_LB, 1}, {PRL_LB, 2}, {PRL_LB, 3},
    {PRL_LBU, 0}, {PRL_LBU, 1}, {PRL_LBU, 2}, {PRL_LBU, 3},
    {PRL_LH, 0}, {PRL_LH, 2}, {PRL_LHU, 0}, {PRL_LHU, 2},
    {PRL_LWL, 0}, {PRL_LWL, 1}, {PRL_LWL, 2}, {PRL_LWL, 3},
    {PRL_LWR, 0}, {PRL_LWR, 1}, {PRL_LWR, 2}, {PRL_LWR, 3},
    {PRL_LW, 0}, {PRL_LW, 4},
};
enum { PRL_ROWS = sizeof prl_cases / sizeof *prl_cases };

struct prl_sample {
    uint64_t value;
    uint32_t status_before, cart_before, status_after, cart_after, launched, drained;
};
struct prl_row {
    uint32_t form, offset, flags, reserved;
    struct prl_sample sample;
};
struct prl_packet {
    uint32_t magic, version, profile, count, flags, entry, source, marker;
    uint32_t original_cart, original_dram, restored, elapsed;
    struct prl_row rows[PRL_ROWS];
};

#define PRL_REPORT (*(struct prl_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t prl_image[], prl_access[], prl_loads[PRL_FORMS];

_Static_assert(offsetof(struct prl_sample, value) == PRL_SAMPLE_VALUE &&
               offsetof(struct prl_sample, status_before) == PRL_SAMPLE_STATUS_BEFORE &&
               offsetof(struct prl_sample, cart_before) == PRL_SAMPLE_CART_BEFORE &&
               offsetof(struct prl_sample, status_after) == PRL_SAMPLE_STATUS_AFTER &&
               offsetof(struct prl_sample, cart_after) == PRL_SAMPLE_CART_AFTER &&
               offsetof(struct prl_sample, launched) == PRL_SAMPLE_LAUNCHED &&
               offsetof(struct prl_sample, drained) == PRL_SAMPLE_DRAINED,
               "PRL1 caller ABI");
_Static_assert(sizeof(struct prl_row) == 48 && offsetof(struct prl_packet, rows) == 48 &&
               sizeof PRL_REPORT <= ACCU_probe_packet_BYTES, "PRL1 packet layout");
_Static_assert((PRL_CODE_OFFSET & 31) == 0 && (PRL_IMAGE_BYTES & 31) == 0 &&
               PRL_CODE_OFFSET + PRL_IMAGE_BYTES <= ACCU_PROBE_PACKET_OFFSET, "Fixed copied caller");

static uint64_t prl_signed_word(uint32_t word)
{
    return (uint64_t)(int64_t)(int32_t)word;
}

static unsigned prl_start_offset(unsigned form, unsigned offset)
{
    /* The console retains A1 for ordinary narrow reads and LWL.
       All LWR offsets select the aligned first word. */
    if (form == PRL_LW)
        return offset;
    return form == PRL_LWR ? 0 : (offset & 2u);
}

static uint64_t prl_expected(unsigned form, unsigned offset)
{
    /* CPU lane and merge rules follow the VR4300 UM, Chapter 16.
       When PI starts at +2, the CPU still selects bytes from the
       returned word using the original offset. */
    const uint32_t shifted = (PRL_FIRST << 16) | (PRL_SECOND >> 16);
    const uint32_t response = prl_start_offset(form, offset) == 2 ? shifted : PRL_FIRST;
    switch (form) {
    case PRL_LB:
    case PRL_LBU: {
        const uint32_t byte = (response >> (24 - 8 * offset)) & 0xff;
        return form == PRL_LB ? prl_signed_word((byte ^ 0x80) - 0x80) : byte;
    }
    case PRL_LH:
    case PRL_LHU: {
        const uint32_t half = (response >> (16 - 8 * offset)) & 0xffff;
        return form == PRL_LH ? prl_signed_word((half ^ 0x8000) - 0x8000) : half;
    }
    case PRL_LWL: {
        const unsigned shift = 8 * offset;
        const uint32_t keep = (1u << shift) - 1;
        return prl_signed_word((response << shift) | (PRL_SEED_LOW & keep));
    }
    case PRL_LWR: {
        if (offset == 3)
            return prl_signed_word(PRL_FIRST);
        const unsigned shift = 8 * (3 - offset);
        const uint32_t incoming = PRL_FIRST >> shift;
        const uint64_t keep = ~((UINT64_C(1) << (32 - shift)) - 1);
        return (PRL_SEED & keep) | incoming;
    }
    default:
        return prl_signed_word(offset ? PRL_SECOND : PRL_FIRST);
    }
}

static void prl_grade(struct prl_packet *p)
{
    if (p->count != PRL_ROWS)
        p->flags |= PRL_BAD_SETUP;
    if (!p->restored)
        p->flags |= PRL_BAD_RESTORE;
    for (unsigned i = 0; i < p->count; ++i) {
        struct prl_row *const r = &p->rows[i];
        const struct prl_sample *const sample = &r->sample;
        if (sample->launched != 1 || sample->drained != 1 ||
            ((sample->status_before | sample->status_after) & (PI_DMA_BUSY | IO_BUSY | PI_ERROR)))
            r->flags |= PRL_BAD_IO;
        const uint32_t expected_cart = (p->source & 0x1fffffffu) + prl_start_offset(r->form, r->offset) + 4;
        if (sample->cart_before != p->marker || sample->cart_after != expected_cart)
            r->flags |= PRL_BAD_CART;
        if (sample->value != prl_expected(r->form, r->offset))
            r->flags |= PRL_BAD_VALUE;
        p->flags |= r->flags;
    }
}

static void prl_restore(void)
{
    restore_pi();
    struct prl_packet *const p = &PRL_REPORT;
    p->restored = !(*PI_STATUS & (PI_DMA_BUSY | IO_BUSY | PI_ERROR)) &&
                  *PI_CART_ADDR == p->original_cart && *PI_DRAM_ADDR == p->original_dram;
}

static void prl_capture(struct accu_result *result)
{
    struct prl_packet *const p = &PRL_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        prl_grade(p);
        accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(PRL_ID, p, offsetof(struct prl_packet, rows) + p->count * sizeof p->rows[0]);
}

static void prl_visit(struct prl_packet *p, struct prl_row *r)
{
    uint32_t image[PRL_IMAGE_BYTES / 4];
    memcpy(image, prl_image, sizeof image);
    image[prl_access - prl_image] = prl_loads[r->form] | r->offset;

    /* Copy and warm RDRAM only. Between PI witnesses the callable body
       has one cartridge instruction and polls only the PI register. */
    const uintptr_t code = p->entry;
    accu_install_code((void *)code, image, sizeof image);
    for (uintptr_t line = code; line < code + PRL_IMAGE_BYTES; line += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(line) : "memory");
    __asm__ volatile("sync" ::: "memory");
    ((void (*)(uintptr_t, struct prl_sample *))code)(p->source, &r->sample);
}

static void prl_test(struct accu_result *result)
{
    if (!claim_pi(result))
        return;
    struct prl_packet *const p = &PRL_REPORT;
    const unsigned profile = accu_test_argument();
    *p = (struct prl_packet){
        .magic = PRL_MAGIC, .version = 1, .profile = profile,
        .entry = (uintptr_t)accu_scratch + PRL_CODE_OFFSET, .source = PRL_SOURCE,
        .marker = profile == PRL_REVERSE ? PRL_MARK_REVERSE : PRL_MARK,
        .original_cart = saved_cart, .original_dram = saved_dram, .elapsed = TICKS_READ(),
    };
    accu_on_cleanup(prl_restore);
    accu_after_cleanup(prl_capture);

    for (unsigned i = 0; i < PRL_ROWS; ++i) {
        const unsigned k = profile == PRL_REVERSE ? PRL_ROWS - 1 - i : i;
        struct prl_row *const r = &p->rows[p->count++];
        r->form = prl_cases[k].form;
        r->offset = prl_cases[k].offset;
        /* Seed the idle cursor before each isolated load, so a stale
           value cannot pass at a repeated start. This writes a PI
           register and offers no DMA or write to cartridge memory. */
        *PI_CART_ADDR = p->marker;
        __asm__ volatile("sync" ::: "memory");
        prl_visit(p, r);
        if (!r->sample.launched || !r->sample.drained || (r->sample.status_after & PI_ERROR))
            return;
        if (r->form == PRL_LW && r->sample.value != prl_expected(r->form, r->offset))
            return;
    }
}

static const struct accu_parameter_range prl_ranges[] = {{1, PRL_REVERSE, 1, "ROM lane forms in reciprocal order"}};
static const struct accu_parameters prl_parameters = {.ranges = prl_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4167 = {.parameters = &prl_parameters};
