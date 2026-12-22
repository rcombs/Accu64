#include "rdp_sustained_rsp_layout.h"

enum {
    SCA_CPU_FIRST = PRESS_CPU + PRESS_D_LINE, SCA_CPU_ALIAS = SCA_CPU_FIRST + PRESS_D_ALIAS,
    SCA_GUARD = 0x624bd739, SCA_MI_SP = 1, SCA_IDLE_DPC = DPC_IDLE_MASK & ~0x20,
    SCA_BAD_SP = 1 << 16, SCA_BAD_PAYLOAD = 1 << 17,
};

static volatile uint32_t *const sca_dmem = (void *)0xa4000000u;
static volatile uint32_t *const sca_regs = (void *)0xa4040000u;
static volatile uint32_t *const sca_pc = (void *)0xa4080000u;
static volatile uint32_t *const sca_mi_mask = (void *)0xa430000cu;

static inline volatile uint32_t *sca_ram(uint32_t address)
{
    return UncachedAddr(pressure_ram(address));
}

static inline uint32_t sca_source_word(unsigned group, unsigned word)
{
    return 0x367e194du ^ (group * 0x13579bdfu) ^ (word * 0x01000101u);
}

