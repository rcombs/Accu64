#ifndef ACCU64_SI_SP_PUBLICATION_H
#define ACCU64_SI_SP_PUBLICATION_H

#define SI_SP_PACKET 0xa00
#define SI_SP_SAMPLE_ADVANCE 0x400
#define SI_SP_TAG_OFFSET 0x30
#define SI_SP_GATE (SI_SP_PACKET + SI_SP_TAG_OFFSET)
#define SI_SP_CONFIG 0x100
#define SI_SP_WITNESS (SI_SP_CONFIG + 16)
#define SI_SP_WIDTH 4096
#define SI_SP_SKIP 8
#define SI_SP_ROWS 120
#define SI_SP_ROW 64
#define SI_SP_STRIDE (SI_SP_WIDTH + SI_SP_SKIP)
#define SI_SP_SPAN ((SI_SP_ROWS - 1) * SI_SP_STRIDE + SI_SP_WIDTH)
#define SI_SP_DISJOINT (((SI_SP_SPAN + 63) & ~63) + 64)
#define SI_SP_RESIDENT 0x1947
#define SI_SP_OLD 0x3141
#define SI_SP_NEW 0x6282
#define SI_SP_ORI(tag) (0x34020000 | (tag))

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stdint.h>

extern const uint32_t accu_si_sp_code[], accu_si_sp_early[], accu_si_sp_late[], accu_si_sp_code_end[];
extern const uint32_t accu_si_sp_drain_code[], accu_si_sp_drain_slot[], accu_si_sp_drain_end[];
uint32_t *accu_si_sp_prepare(bool imem);
void accu_si_sp_stage(uint32_t source, uint32_t threshold, bool imem);
bool accu_si_sp_stage_packet(unsigned mask);
uint32_t accu_si_sp_check_packet(volatile const uint32_t *packet, unsigned mask);
#endif

#endif
