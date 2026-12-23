#ifndef ACCU64_RDP_STARTUP_H
#define ACCU64_RDP_STARTUP_H

#define RSP_STARTUP_IMEM 0x520
#define RSP_STARTUP_INPUT 0x300
#define RSP_STARTUP_SUM 0x318
#define RSP_STARTUP_DATA 0x400
#define RSP_STARTUP_BYTES 512
#define RSP_VISIBILITY_OUTPUT 0x320
#define RSP_STARTUP_INIT 512
#define RSP_STARTUP_WORK 224
#define RSP_STARTUP_OFFERS 3
#define RSP_DMA512_BUSY_IMAGE_BYTES 0x180

#ifndef __ASSEMBLER__
#include "rdp_test.h"

enum { RDP_STARTUP_ID = 1146, RDP_STARTUP_EMPTY_SCOPE = 4 };
extern const uint32_t accu_rsp_startup_code[], accu_rsp_startup_dma[], accu_rsp_startup_end[];
bool accu_rsp_startup_prepare(void);
bool accu_rsp_dma_work_prepare(const uint32_t *, unsigned words);
extern const uint32_t accu_short_sp_begin[], accu_short_sp_first[], accu_short_sp_second[], accu_short_sp_end[];
extern const uint32_t accu_dma512_busy_image[RSP_DMA512_BUSY_IMAGE_BYTES / 4];
extern const uint32_t accu_rsp_visibility_begin[], accu_rsp_visibility_offer[], accu_rsp_visibility_end[];
extern const uint32_t accu_short_row_begin[], accu_short_row_offer[], accu_short_row_end[];
extern const uint32_t accu_dmem_read_begin[], accu_dmem_read_offer[], accu_dmem_read_end[];
extern const uint32_t accu_dmem_roll_begin[], accu_dmem_roll_first[], accu_dmem_roll_second[], accu_dmem_roll_end[];
extern const struct accu_test accu_rdp_startup_tests[];
extern const struct accu_test accu_dmem_rollover_tests[];
void accu_dmem_rollover_emit(struct text_chunk *, rdp_text_line);
void accu_rdp_startup_emit(unsigned id, struct text_chunk *, rdp_text_line);
#endif

#endif
