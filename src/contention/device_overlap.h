#ifndef ACCU64_DEVICE_OVERLAP_H
#define ACCU64_DEVICE_OVERLAP_H

#include "accu64.h"

enum {
    SI_SP_DP_ID = 1020, SI_SP_AI_ID = 1024, SI_AI_DP_ID = 1026, PRIOR_DP_SP_ID = 1032, SI_DP_VI_ID = 1033, SI_SP_PUBLICATION_ID = 1041, SI_SP_HALTED_ID = 1042,
    SP_IMEM_DPC_ID = 385, SP_IMEM_MAX_ID = 387, SP_IMEM_COMPACT_ID = 1046, SP_IMEM_VIS_ID = 388, SP_IMEM_BREAK_ID = 389, SP_DMA_PAIR_ID = 390, SP_DMA_SERIAL_ID = 391, SP_IMEM_QUEUE_ID = 393, SP_IMEM_OFFER_ID = 394, SP_DMA_PAIR_TIMING_ID = 395, SP_IMEM_CURSOR_ID = 396, SP_IMEM_SLOT_ID = 397, SP_IMEM_RETIRE_ID = 398, SP_IMEM_BRANCH_ID = 399, OVERLAP_REPEATS = 3,
    SP_IMEM_RETIRE_BLANK_ID = 1048, SP_IMEM_RETIRE_SCANOUT_ID = 1049, SP_DMA_PAIR_ADMISSION_ID = 1050,
};
enum {
    OVERLAP_FIRST_WIDTH = 4096, OVERLAP_FIRST_ROWS = 125, OVERLAP_FIRST_SKIP = 8,
    OVERLAP_SECOND_WIDTH = 32, OVERLAP_SECOND_ROWS = 64, OVERLAP_SECOND_SKIP = 32,
    OVERLAP_SECOND_DEST = 0x300,
    OVERLAP_TAG_DEST = 0x1f00, OVERLAP_TAG_BYTES = 64,
};

enum { SP_IMEM_TURN_SCOPE = 4 };
void accu_rsp_imem_cursor_select(struct accu_result *);

struct overlap_sp_geometry {
    uint32_t first, first_end, second, second_end, launch_pc, terminal_pc;
};

bool accu_overlap_si_claim(struct accu_result *, unsigned *connected);
/* Caller owns idle SI with MI.SI masked. The saved command byte must be zero. */
bool accu_si_restore_idle_packet(volatile const uint32_t *snapshot);
bool accu_overlap_si_stage(void);
uint32_t accu_overlap_si_finish(unsigned connected, uint32_t *reply);
uint32_t accu_overlap_si_reply(unsigned connected, uint32_t *reply);
void accu_overlap_si_restore(void);

bool accu_overlap_sp_claim(struct accu_result *);
bool accu_sp_resume_prepare(void);
void accu_sp_resume_park(void);
enum { PRIOR_SP_ITERATIONS = 8192 };
uint32_t accu_prior_dp_rsp_prepare(void);
void accu_prior_dp_rsp_reset(void);
uint32_t accu_prior_dp_rsp_work(void);
bool accu_vi_rollover_rsp_prepare(uint32_t iterations);
void accu_vi_rollover_rsp_run(bool active);
enum { VI_ROLLOVER_AI_BYTES = 4096 };
bool accu_vi_rollover_ai_claim(struct accu_result *);
void accu_vi_rollover_ai_start(void);

__attribute__((cold)) bool accu_overlap_sp_prepare(struct overlap_sp_geometry *, bool normal);
void accu_overlap_sp_reset(bool normal);
void accu_overlap_sp_launch(bool normal);
void accu_overlap_sp_delay(unsigned loops);
__attribute__((cold)) bool accu_overlap_sp_payload(uint32_t *tags);
void accu_overlap_sp_restore(void);

enum { RSP_GFX_ENTRY = 0x520, RSP_GFX_RESUME = 0x55c, RSP_GFX_HALT = 0x58c,
       RSP_GFX_PACED_RESUME = 0x578, RSP_GFX_PACED_HALT = 0x590,
       RSP_AUDIO_ENTRY = 0x620, RSP_AUDIO_HALT = 0x634, RSP_GFX_SEGMENTS = 3, RSP_GFX_LOOPS = 2048, RSP_GFX_OBSERVATION = 0x700 };
bool accu_rsp_yield_prepare(uint32_t start, uint32_t end);
bool accu_rsp_yield_paced_prepare(void);
void accu_rsp_yield_paced_offers(const uint32_t *starts, const uint32_t *ends);
void accu_rsp_yield_loops(unsigned loops);
void accu_rsp_yield_start(unsigned pc, bool request);
uint32_t accu_rsp_yield_segments(void);
enum { RSP_PRODUCER_HALT = 0x578, RSP_CENSUS_HALT = 0x594 };
bool accu_rsp_producer_prepare(uint32_t start, uint32_t end, uint32_t prefix);
void accu_rsp_producer_configure(unsigned loops, bool wait);
void accu_rsp_census_wait(bool wait);
enum { IMEM_DPC_RESIDENT, IMEM_DPC_DRAIN, IMEM_DPC_EARLY, IMEM_DPC_ARMS };
enum { IMEM_DPC_NEW = 0x3341, IMEM_DPC_OLD = 0x3342, IMEM_DPC_NEW_PC = 0x67c,
       IMEM_DPC_OLD_PC = 0x708, IMEM_DPC_BYTES = 2048, IMEM_DPC_LOCAL = 0x1800 };
bool accu_rsp_dpc_prepare(uint32_t start, uint32_t prefix, uint32_t end);
uint32_t accu_rsp_dpc_stage(unsigned arm);
bool accu_rsp_dpc_payload(unsigned arm);



enum { OVERLAP_AI_BYTES = 512, OVERLAP_AI_NEXT = 8192 };
__attribute__((cold)) bool accu_overlap_ai_claim(struct accu_result *);
void accu_overlap_ai_start(bool active);
bool accu_overlap_ai_drain(void);
void accu_overlap_ai_restore(void);

struct text_chunk;
typedef void (*overlap_text_line)(struct text_chunk *, const char *, ...);
__attribute__((cold)) void accu_overlap_emit(unsigned id, struct text_chunk *, overlap_text_line);
void accu_rsp_max_imem(struct accu_result *);
void accu_rsp_compact_imem(struct accu_result *);
void accu_rsp_max_imem_emit(unsigned id, struct text_chunk *, overlap_text_line);
struct imem_break_geometry { uint32_t source, end, break_pc; };
bool accu_imem_break_prepare(struct accu_result *, struct imem_break_geometry *);
void accu_imem_break_reset(const struct imem_break_geometry *, bool dma);
bool accu_imem_break_payload(void);
enum { IMEM_HALT_CPU, IMEM_HALT_RSP, IMEM_HALT_BREAK, IMEM_HALT_NORMAL, IMEM_HALT_ARMS };
enum { IMEM_HALT_OLD = 0x61a3, IMEM_HALT_NEW = 0x72c5 };
struct imem_halt_geometry { uint32_t source, end, successor, successor_end, wait_pc, stop_pc; };
enum { IMEM_WRITE_APERTURE_SCOPE = 4 };
void accu_imem_write_aperture_run(struct accu_result *);
uint32_t accu_imem_halt_aperture_stage(const struct imem_halt_geometry *, bool idle);
bool accu_imem_halt_idle_payload(const struct imem_halt_geometry *, uint32_t *words);
bool accu_imem_halt_prepare(struct imem_halt_geometry *);
uint32_t accu_imem_halt_stage(const struct imem_halt_geometry *, unsigned arm);
bool accu_imem_halt_payload(const struct imem_halt_geometry *, uint32_t *words);
void accu_imem_halt_replay(const struct imem_halt_geometry *);
uint32_t accu_imem_halt_witness(uint32_t *adjacent);
void accu_wrapping_imem_restore(void);
enum { DMA_PAIR_OLD = 8, DMA_PAIR_NEW = 24 };
struct dma_pair_geometry { uint32_t source, dmem_end, imem_end, pc; };
void accu_dma_pair_reset(void);
bool accu_dma_pair_prepare(struct dma_pair_geometry *);
bool accu_dma_pair_admission_prepare(struct dma_pair_geometry *);
void accu_dma_pair_restore(void);
void accu_dma_pair_stage(const struct dma_pair_geometry *, uint32_t dpc_base, unsigned spacing, bool drained);
bool accu_dma_pair_payload(uint32_t *words);
void accu_dma_pair_admission_stage(const struct dma_pair_geometry *, bool autonomous);
uint32_t accu_dma_serial_stage(const struct dma_pair_geometry *, bool serial);
bool accu_dma_serial_payload(uint32_t *word, uint32_t expected);
void accu_rsp_imem_visibility(struct accu_result *);
void accu_rsp_imem_visibility_emit(struct text_chunk *, overlap_text_line);
void accu_rsp_imem_queue(struct accu_result *);
void accu_rsp_imem_queue_emit(struct text_chunk *, overlap_text_line);
enum { SP_IMEM_MIXED_ID = 1108, SP_IMEM_MIRROR_ID = 1112, SP_IMEM_MIXED_TIMING_ID = 2542,
       MIXED_ROWS = 97, MIXED_STRIDE = 0x438,
       MIXED_DMEM_LOCAL = 0x0070, MIXED_IMEM_LOCAL = 0x1ff8, MIXED_MIRROR_LOCAL = 0x13f0, MIXED_MIRROR_PC = 0x180 };
struct mixed_imem_geometry { uint32_t first, first_end, next, next_end; };
bool accu_mixed_imem_prepare(struct mixed_imem_geometry *);
void accu_mixed_imem_stage(const struct mixed_imem_geometry *, bool late, unsigned local, bool reuse_primary);
uint32_t accu_mixed_imem_payload(unsigned local, uint32_t *witness, uint32_t *payload);
void accu_rsp_imem_mixed(struct accu_result *);
void accu_rsp_imem_mixed_timing(struct accu_result *);
void accu_rsp_imem_mirror(struct accu_result *);
void accu_rsp_imem_mixed_emit(unsigned, struct text_chunk *, overlap_text_line);
void accu_rsp_imem_offer(struct accu_result *);
void accu_rsp_imem_offer_emit(struct text_chunk *, overlap_text_line);
void accu_rsp_imem_cursor(struct accu_result *);
void accu_rsp_imem_cursor_emit(struct text_chunk *, overlap_text_line);
void accu_rsp_imem_slot(struct accu_result *);
void accu_rsp_imem_slot_emit(struct text_chunk *, overlap_text_line);
void accu_rsp_imem_retire(struct accu_result *);
void accu_rsp_imem_retire_blank(struct accu_result *);
void accu_rsp_imem_retire_scanout(struct accu_result *);
void accu_rsp_imem_retire_emit(unsigned id, struct text_chunk *, overlap_text_line);
void accu_rsp_imem_branch(struct accu_result *);
void accu_rsp_imem_branch_emit(struct text_chunk *, overlap_text_line);
extern const struct accu_test accu_overlap_tests[];
extern const struct accu_test accu_si_sp_halted_tests[];

#endif
