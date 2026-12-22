#include "rsp_semantic.h"
#include "probe_devices.h"

volatile uint32_t *const semantic_dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const sp = (void *)0xa4040000u,
                                *const pc = (void *)0xa4080000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static uint32_t saved[0x700 / 4], restored_state[0x700 / 4];
static bool saved_regs;
static bool claimed;
ACCU_SCRATCH_CHECK(semantic_rsp_code, 0x400, 16);

void rsp_semantic_write(unsigned address, const void *data, unsigned bytes)
{
    assert(!(address & 3) && !(bytes & 3) && !((uintptr_t)data & 3));
    const uint32_t *p = data;
    for (unsigned i = 0; i < bytes / 4; ++i)
        semantic_dmem[((address / 4) + i) & 1023] = p[i];
}
void rsp_semantic_read(unsigned address, void *data, unsigned bytes)
{
    assert(!(address & 3) && !(bytes & 3) && !((uintptr_t)data & 3));
    uint32_t *p = data;
    for (unsigned i = 0; i < bytes / 4; ++i)
        p[i] = semantic_dmem[((address / 4) + i) & 1023];
}
bool rsp_semantic_run(unsigned words)
{
    assert(words + 2 <= 0x400 / 4);
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR_BREAK |
            SP_WSTATUS_CLEAR_SSTEP;
    for (unsigned i = 0; i < words; ++i)
        imem[i] = rsp_code[i];
    imem[words] = 13;
    imem[words + 1] = 0;
    *pc = 0;
    __asm__ volatile("sync" ::: "memory");
    uint32_t start = TICKS_READ();
    sp[4] = SP_WSTATUS_CLEAR_HALT;
    do {
        uint32_t status = sp[4];
        if ((status & 3) == 3)
            return !(status & 0x1c) && !(*mi & 1) && *pc == (words + 1) * 4;
    } while (TICKS_READ() - start < TICKS_FROM_MS(20));
    sp[4] = SP_WSTATUS_SET_HALT;
    return false;
}
static void push(unsigned *n, uint32_t word) { rsp_code[(*n)++] = word; }
static void load(unsigned *n, unsigned v, unsigned address)
{
    push(n, SEM_I(13, 0, 1, address));
    push(n, RSP_MEM(0, 4, v, 1, 0, 0));
}
/* Construct an arbitrary 48-bit accumulator without signed-shift UB in the
   host oracle. The same restore sequence is used after saving all registers. */
void rsp_semantic_acc(unsigned *n, const int64_t acc[8])
{
    _Alignas(4) uint16_t inputs[5][8];
    for (unsigned i = 0; i < 8; ++i) {
        uint16_t hi = (uint64_t)acc[i] >> 32, mid = (uint64_t)acc[i] >> 16;
        inputs[0][i] = -hi - (mid >> 15);
        inputs[1][i] = mid;
        inputs[2][i] = acc[i];
        inputs[3][i] = 0x8000;
        inputs[4][i] = 1;
    }
    rsp_semantic_write(0x600, inputs, sizeof inputs);
    load(n, 0, 0x600);
    load(n, 4, 0x610);
    load(n, 5, 0x620);
    load(n, 6, 0x630);
    load(n, 7, 0x640);
    push(n, RSP_VEC(7, 8, 0, 6, 0));
    push(n, RSP_VEC(15, 8, 0, 6, 0));
    push(n, RSP_VEC(15, 8, 4, 7, 0));
    push(n, RSP_VEC(14, 8, 5, 7, 0));
    push(n, 0);
    push(n, 0);
    push(n, 0);
}
void rsp_semantic_end(void)
{
    if (!claimed)
        return;
    if (saved_regs) {
        rsp_semantic_write(0x800, saved, sizeof saved);
        int64_t acc[8];
        const uint16_t *v = (const void *)saved;
        for (unsigned i = 0; i < 8; ++i) {
            uint64_t bits = (uint64_t)v[(0x200 / 2) + i] << 32 |
                            (uint64_t)v[(0x210 / 2) + i] << 16 | v[(0x220 / 2) + i];
            acc[i] = (int64_t)(bits << 16) >> 16;
        }
        unsigned n = 0;
        rsp_semantic_acc(&n, acc);
        for (unsigned f = 0; f < 3; ++f) {
            push(&n, SEM_I(0x23, 0, 2, 0xe00 + f * 4));
            push(&n, 0x48c20000u | (f << 11));
        }
        push(&n, SEM_I(13, 0, 1, 0x800));
        for (unsigned i = 0; i < 32; ++i)
            push(&n, RSP_MEM(0, 4, i, 1, 0, i));
        /* Read back the restored vector/accumulator/flag state before
           replacing the temporary scalar registers and VSAR destination. */
        push(&n, SEM_I(13, 0, 1, 0));
        for (unsigned i = 0; i < 32; ++i)
            push(&n, RSP_MEM(1, 4, i, 1, 0, i));
        for (unsigned a = 0; a < 3; ++a) {
            push(&n, RSP_VEC(0x1d, 0, 0, 0, 8 + a));
            push(&n, RSP_MEM(1, 4, 0, 1, 0, 32 + a));
            push(&n, 0x48420000u | (a << 11));
            push(&n, SEM_I(0x2b, 0, 2, 0x600 + a * 4));
        }
        load(&n, 0, 0x800);
        for (unsigned i = 1; i < 32; ++i)
            push(&n, SEM_I(0x23, 0, i, 0xe40 + i * 4));
        for (unsigned i = 1; i < 32; ++i)
            push(&n, SEM_I(0x2b, 0, i, 0x640 + i * 4));
        bool restored = rsp_semantic_run(n);
        semantic_cleanup_check(0xff10, restored, 1);
        if (restored) {
            rsp_semantic_read(0, restored_state, sizeof restored_state);
            for (unsigned i = 0; i < 0x230 / 4; ++i)
                semantic_cleanup_check(0xf000 + i, restored_state[i], saved[i]);
            for (unsigned i = 0; i < 3; ++i)
                semantic_cleanup_check(0xf600 + i, restored_state[0x600 / 4 + i],
                                       saved[0x600 / 4 + i]);
            for (unsigned i = 1; i < 32; ++i)
                semantic_cleanup_check(0xf640 + i, restored_state[0x640 / 4 + i],
                                       saved[0x640 / 4 + i]);
        }
        saved_regs = false;
    }
    accu_probe_restore_sp_video();
    claimed = false;
}
bool rsp_semantic_begin(struct accu_result *r)
{
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_claim_sp_video(r))
        return false;
    claimed = true;
    saved_regs = false;
    accu_on_cleanup(rsp_semantic_end);
    unsigned n = 0;
    for (unsigned i = 1; i < 32; ++i)
        push(&n, SEM_I(0x2b, 0, i, 0xe40 + i * 4));
    push(&n, SEM_I(13, 0, 1, 0x800));
    for (unsigned i = 0; i < 32; ++i)
        push(&n, RSP_MEM(1, 4, i, 1, 0, i));
    for (unsigned a = 0; a < 3; ++a) {
        push(&n, RSP_VEC(0x1d, 0, 0, 0, 8 + a));
        push(&n, RSP_MEM(1, 4, 0, 1, 0, 32 + a));
        push(&n, 0x48420000u | (a << 11));
        push(&n, SEM_I(0x2b, 0, 2, 0xe00 + a * 4));
    }
    if (!rsp_semantic_run(n)) {
        accu_exact(r, 1, 0);
        return false;
    }
    rsp_semantic_read(0x800, saved, sizeof saved);
    saved_regs = true;
    return true;
}
unsigned rsp_semantic_element(unsigned e, unsigned lane)
{
    if (e < 2)
        return lane;
    if (e < 4)
        return (lane & 6) | (e & 1);
    if (e < 8)
        return (lane & 4) | (e & 3);
    return e & 7;
}
