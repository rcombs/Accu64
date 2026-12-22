#ifndef ACCU64_RDRAM_GRANT_ORDER_H
#define ACCU64_RDRAM_GRANT_ORDER_H

/* Input and output layout for the installed VR4300 worker. */
#define PGO_PLAN_ACTION 0
#define PGO_PLAN_TARGET 4
#define PGO_PLAN_VALUE 8
#define PGO_PLAN_AGE 12
#define PGO_PLAN_TAP 16
#define PGO_PLAN_TAP_AGE 20
#define PGO_PLAN_BLOCK 24
#define PGO_PLAN_PRIME 28
#define PGO_PLAN_VICTIM 32
#define PGO_PLAN_DIRTY 36
#define PGO_CLOCK_EPOCH 0
#define PGO_CLOCK_BLOCK_LO 4
#define PGO_CLOCK_BLOCK_HI 8
#define PGO_CLOCK_RELEASE_LO 12
#define PGO_CLOCK_RELEASE_HI 16
#define PGO_CLOCK_ISSUE_LO 20
#define PGO_CLOCK_ISSUE_HI 24
#define PGO_CLOCK_PEER_VALUE 28
#define PGO_CLOCK_TAP_LO 32
#define PGO_CLOCK_TAP_HI 36
#define PGO_CLOCK_TAP_VALUE 40
#define PGO_CLOCK_PRIME_VALUE 44
#define PGO_CLOCK_CAUSE_BEFORE 48
#define PGO_CLOCK_CAUSE_AFTER 52
#define PGO_CLOCK_BYTES 56
#define PGO_SHAM 0
#define PGO_LOAD 1
#define PGO_END 2
#define PGO_CPU_IMAGE_BYTES 0x400

/* RSP DMEM layout and fixed instruction-image operands. */
#define PGO_SP_SOURCE 0
#define PGO_SP_LEN 4
#define PGO_SP_TAP_DELAY 8
#define PGO_SP_DEST 12
#define PGO_SP_RESULT 0x100
#define PGO_SP_QUEUE 0x104
#define PGO_SP_PEER 0x108
#define PGO_SP_PEER_END 0x10c
#define CWW_SP_TAP_STATUS 0x110
#define CWW_DPC_TAP_STATUS 0x114
#define CWW_RETIRE_END 0x118
#define CWW_RETIRE_CURRENT 0x11c
#define CWW_RETIRE_STATUS 0x120
#define PGO_SP_BLOCK_DATA 0x400
#define PGO_SP_DATA 0x900
#define PGO_BLOCK_BYTES 1024
#define PGO_SP_BYTES 64
#define PGO_OWNER_LONG_BYTES 2048
#define PGO_SP_OWNER_DEST 0xd00
#define PGO_RSP_WAIT 96
#define PGO_FIRST_PARK 900
#define PGO_FIRST_LOCAL_SLOTS 288
#define PGO_LAUNCH_LOCAL_SLOTS 352
#define PGO_CONSUME 0x5a5a

#define DPC_COUNT_SLIDE_MAX 96

/* Post-grant row worker plan and clock, in native big-endian words. */
#define RHG_PLAN_MODE 0
#define RHG_PLAN_END 4
#define RHG_PLAN_TARGET 8
#define RHG_PLAN_PRIME 12
#define RHG_PLAN_AGE 16
#define RHG_PLAN_RETOUCH 20
#define RHG_PLAN_CHECKPOINT 24
#define INC_PLAN_OWNER 28
#define INC_PLAN_OWNER_END 32
#define INC_PLAN_NEXT 36
#define DIP_PLAN_TAP_ADDR 40
#define DIP_PLAN_TAP_AGE 44
#define DIP_PLAN_TAP_WORD 48
#define DIP_CLOCK_TAP 76
#define DIP_CROSS_START 88
#define DIP_CROSS_RELEASE_HI 96
#define ES_DRAIN_CLOCK 100
#define ES_DPC_OWNER 0x001d1080
#define ER_PLAN_ENTRY 52
#define ER_PLAN_WAIT 56
#define ER_MAX_NOPS 128
#define LX_PLAN_ADDR 40
#define LX_PLAN_WAIT 44
#define LX_CLOCK_ENTRY 76
#define LX_CLOCK_READ_LO 80
#define LX_CLOCK_READ_HI 84
#define LX_CLOCK_READ_VALUE 88
#define LX_CLOCK_RELEASE_HI 92
#define LX_CLOCK_START_LO 96
#define LX_CLOCK_START_HI 100
#define LX_CONSUME 0x5149
#define RHG_SP_ONLY 0
#define RHG_DP_ONLY 1
#define RHG_SP_DP 2
#define RHG_DP_SP 3
#define RHG_CPU_A 4
#define RHG_CPU_B 5
#define RHG_PENDING_DP 6
#define RHG_PENDING_SP 7
#define RHG_CHECKPOINT 224
#define RHG_DEADLINE 4096
#define RHG_CLOCK_BYTES 64

#ifndef __ASSEMBLER__
struct accu_result;
void accu_rdram_grant_order(struct accu_result *, unsigned);
void accu_rdram_post_grant_row(struct accu_result *, unsigned scope);
void accu_rdram_incumbent(struct accu_result *);
void accu_rdram_next_parcels(struct accu_result *);
void accu_rdram_dpc_publication(struct accu_result *);
void accu_rdram_dpc_crossover(struct accu_result *);
void accu_rdram_dpc_first_service(struct accu_result *);
void accu_rdram_dpc_ready(struct accu_result *);
void accu_rdram_dpc_handoff(struct accu_result *);
void accu_rdram_dpc_aperture(struct accu_result *);
void accu_rdram_sp_eligibility(struct accu_result *, unsigned cursor_aperture);
void accu_rdram_sp_empty_end(struct accu_result *);
void accu_rdram_dpc_launch_crosscheck(struct accu_result *);
void accu_rdram_sp_release_window(struct accu_result *);
void accu_rdram_dpc_start_address(struct accu_result *);
void accu_rdram_command_write(struct accu_result *, bool placement_scope);
void accu_rdram_dpc_count(struct accu_result *, unsigned rotation);
void accu_rdram_sp_pre_signal(struct accu_result *);
void accu_rdram_sp_retirement(struct accu_result *);
void accu_rdram_sp_interlock(struct accu_result *);
void accu_rsp_cpu_yield(struct accu_result *);
void accu_rdram_sp_irq_publication(struct accu_result *);
void accu_rdram_sp_cause_phase(struct accu_result *, bool pending_vi);
#endif
#endif
