#include "rsp_store_alias.h"

#include "cpu/cpu_rsp_timing.h"
#include "contention/device_overlap.h"
#include "rdp/rdp_startup.h"

#include <rdk.h>

#if RSP_STORE_ALIAS_INCLUDED
enum { TAG_ADDRESS = 0x700, TAG = 0x5c39, SOURCE = 0xa1b2c3d4u, MI_SP = 1, HALT_LIMIT = 10000 };
static const uint32_t sentinel[] = {0x13579bdf, 0x20468ace, 0xefcdab89, 0x76543210};
/* Widths common to all five alignments in the archived N64 store matrix. */
static const uint8_t store_width[] = {1, 2, 4, 4, 1, 2, 4, 4};
static const struct {
    uint8_t major;
    uint16_t address;
} arms[] = {
    {0, 0x250}, {0x28, 0x250}, {0x29, 0x250}, {0x2b, 0x250},
    {0x2a, 0x250}, {0x2c, 0x250}, {0x2d, 0x250}, {0x2e, 0x250}, {0x2f, 0x250},
    {0x2b, 0x253}, {0x2f, 0x253}, {0x2b, 0xfff}, {0x2f, 0xfff},
};
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;

enum { ARMS = sizeof arms / sizeof *arms };
struct store_sample {
    uint32_t instruction, status, pc, mi, ack, tag, words[4];
};
static struct store_sample samples[ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_rsp_store_alias")));
static unsigned done;

static unsigned word_address(unsigned address, unsigned word)
{
    return ((address + word * 4 - 4) & 0xffc) / 4;
}

/* Distinguish the address selected by the store from its byte footprint. Aliased
 * addresses can still differ in the lanes they update. */
static bool footprint_matches(const struct store_sample *sample, unsigned address, unsigned width)
{
    const unsigned start = 4 + (address & 3);
    for (unsigned byte = 0; byte < sizeof sentinel; ++byte) {
        const unsigned shift = 8 * (3 - (byte & 3));
        const uint8_t expected = byte >= start && byte < start + width
            ? SOURCE >> (8 * (start + width - 1 - byte))
            : sentinel[byte / 4] >> shift;
        if ((uint8_t)(sample->words[byte / 4] >> shift) != expected)
            return false;
    }
    return true;
}

__attribute__((cold)) void accu_rsp_store_alias(struct accu_result *result)
{
    uint32_t program[] = {
        0x3c01a1b2, 0x3421c3d4, /* LUI/ORI r1, A1B2C3D4. */
        0,                       /* ORI r2, zero, address - 16. */
        0x34030000 | TAG,        /* ORI r3, zero, tag. */
        0,                       /* Candidate with rs=r2, rt=r1, offset 16. */
        0xac030000 | TAG_ADDRESS,
        0x00014e4d,              /* BREAK 0x539. */
        0x0000000d,              /* Fallback BREAK. */
        0,                       /* Room for the register-restore program. */
    };
    const unsigned words = sizeof program / sizeof *program;
    done = 0;
    if (!accu_overlap_sp_claim(result))
        return;
    if (!accu_rsp_dma_work_prepare(program, words)) {
        accu_exact(result, 1u << 16, 0);
        return;
    }

    uint32_t failed = 0;
    for (unsigned i = 0; i < ARMS; ++i) {
        struct store_sample *const s = &samples[done];
        const unsigned address = arms[i].address;
        const unsigned major = arms[i].major;
        s->instruction = major ? major << 26 | 0x00410010 : 0;
        imem[RSP_STARTUP_IMEM / 4 + 2] = 0x34020000 | (address - 16);
        imem[RSP_STARTUP_IMEM / 4 + 4] = s->instruction;
        for (unsigned w = 0; w < 4; ++w)
            dmem[word_address(address, w)] = sentinel[w];
        dmem[TAG_ADDRESS / 4] = ~TAG;
        *pc = RSP_STARTUP_IMEM;
        dma_barrier();
        *sp_status = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                     SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
        dma_barrier();

        const uint32_t start = TICKS_READ();
        do {
            s->status = *sp_status;
        } while (!(s->status & SP_STATUS_HALTED) && TICKS_READ() - start < HALT_LIMIT);
        s->pc = *pc;
        s->mi = *mi_interrupt;
        *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        dma_barrier();
        s->ack = *mi_interrupt;

        s->tag = dmem[TAG_ADDRESS / 4];
        for (unsigned w = 0; w < 4; ++w)
            s->words[w] = dmem[word_address(address, w)];
        ++done;
        const unsigned width = major ? store_width[major - 0x28] : 0;
        if ((s->status & 0x4fu) != 0x43u || s->pc != RSP_STARTUP_IMEM + 7 * 4 ||
            !(s->mi & MI_SP) || (s->ack & MI_SP) || s->tag != TAG ||
            !footprint_matches(s, address, width))
            failed |= 1u << i;
    }

    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_store_alias(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < done; ++i) {
        const struct store_sample *const s = &samples[i];
        emit(chunk, "ACCU64/1 RSPSTORE %u %u %08x %03x %03x %03x %02x %02x %08x %08x %08x %08x %08x\n",
             RSP_STORE_ALIAS_ID, i, s->instruction, arms[i].address, s->status, s->pc, s->mi, s->ack, s->tag,
             s->words[0], s->words[1], s->words[2], s->words[3]);
    }
}

#endif

/* Keep this dispatch with the late-linked test to preserve earlier code addresses. */
__attribute__((cold)) void accu_rsp_detail_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
#if RSP_STORE_ALIAS_INCLUDED
    if (id == RSP_STORE_ALIAS_ID) {
        emit_store_alias(chunk, emit);
        return;
    }
#endif
    accu_rsp_timing_emit(id, chunk, emit);
}
