#ifndef ACCU64_RDP_TEST_H
#define ACCU64_RDP_TEST_H

#include "accu64.h"
#include "rdram_fixtures.h"

enum {
    DPC_START,
    DPC_END,
    DPC_CURRENT,
    DPC_STATUS,
};

enum {
    START_VALID = 0x400,
    END_VALID = 0x200,
    DMA_BUSY = 0x100,
    COMMAND_BUSY = 0x040,
    MI_DP = 0x20,
    DPC_BUSY = START_VALID | END_VALID | DMA_BUSY | COMMAND_BUSY,
};
enum { RDP_WRAP_ID = 305, RDP_COPY_STALL_ID = 306, RDP_COPY_RECT_FIRST = 307, RDP_COPY_RECT_LAST = 308, RDP_WRAP_QUEUE_ID = 309, RDP_TEXTURE_LOAD_ID = 1100 };

static volatile uint32_t *const dpc = (void *)0xa4100000;
static volatile uint32_t *const mi_mode = (void *)0xa4300000;
static volatile uint32_t *const mi_interrupt = (void *)0xa4300008;
static volatile uint32_t *const sp_status = (void *)0xa4040010;

bool accu_rdp_claim(struct accu_result *);
void accu_rdp_restore(void);
bool accu_rdp_wait_dp(void);
enum accu_rdp_entry { ACCU_RDP_ENTRY_SETTLED, ACCU_RDP_ENTRY_BUSY, ACCU_RDP_ENTRY_FAILED };
enum accu_rdp_entry accu_rdp_prepare_entry(void);
bool accu_rdp_entry_phase(uint32_t *origin);
bool accu_rdp_wrap_begin(struct accu_result *, unsigned bytes);
bool accu_rdp_wrap_finish(void);
void accu_rdp_wrap_queue(struct accu_result *);
enum { RDP_COPY_WIDTH = 1024, RDP_COPY_HEIGHT = 8 };
#define accu_copy_commands ACCU_SCRATCH_ARRAY(copy_commands, uint32_t)
#define accu_copy_color ACCU_SCRATCH_ARRAY(copy_color, uint32_t)
#define accu_copy_texture ACCU_SCRATCH_ARRAY(copy_texture, uint32_t)
#define accu_copy_marks ACCU_SCRATCH_ARRAY(copy_marks, uint32_t)

void accu_rdp_copy_stall(struct accu_result *);
enum { RDP_COPY_RECT_FOOTPRINT_32 = 4, RDP_COPY_RECT_FOOTPRINT_16 = 8 };
void accu_rdp_copy_rect_aligned(struct accu_result *);
void accu_rdp_copy_rect_offset(struct accu_result *);
enum { RSP_GRAPHICS_BREAK_ID = 1101, RDP_COPY_0D_FIRST = 1102, RDP_COPY_0D_LAST = 1105, RSP_IMEM_HALT_ID = 1106, RSP_IMEM_HALT_BLOCKED_ID = 1107 };
enum { RDP_FROZEN_QUEUE_ID = 1109, RDP_TMEM_TAG_FIRST = 1110, RDP_TMEM_TAG_LAST = 1111 };
enum { RDP_COPY32_EMPTY_ID = 1113, RDP_COPY32_COVERED_ID = 1114 };
enum { RDP_COPY_LATCH_FIRST = 1115, RDP_COPY_LATCH_LAST = 1118 };
enum { RDP_TLUT_FORWARD_ID = 1119, RDP_TLUT_REVERSED_ID = 1120 };
enum { RDP_DEFERRED_SYNC_ID = 1124, RDP_DEFERRED_THAW_SCOPE = 1, RDP_DEFERRED_PIPE_SCOPE = 2 };
enum { RDP_LOADBLOCK_FIRST = 1121, RDP_LOADBLOCK_LAST = 1123 };
enum { RDP_LOADBLOCK_SPAN_FIRST = 1148, RDP_LOADBLOCK_SPAN_LAST = 1150 };
enum { RDP_BOOT_TMEM_ID = 1125, RDP_TMEM_LINE_ID = 1126, RDP_PARTIAL_FREEZE_ID = 1127, RDP_TEXTURE_DXT_ID = 1128, RDP_TEXTURE_WIDTH_ID = 1129 };
enum { RDP_OPAQUE_TRIANGLE_ID = 1131, RDP_OPAQUE_MODE_ID = 1132, RDP_OPAQUE_PLACEMENT_ID = 1133,
       RDP_OPAQUE_DEVICE_PLACEMENT_ID = 1134, RDP_END_EXTENSIONS_ID = 1135,
       RDP_TEXTURE_USE_ID = 1136, RDP_FIRST_EXTENSION_ID = 1137, RDP_TRIANGLE_VISIBILITY_ID = 1138,
       RDP_DISJOINT_TRIANGLE_ID = 1139, RDP_BLEND_FIFO_ID = 1140, RDP_OPAQUE_OPCODE_ID = 1141,
       RDP_DP_IP2_ID = 1142, RDP_NOP_LOOKAHEAD_ID = 1143, RDP_DRAINED_FREEZE_ID = 1144, RDP_SHADE_BLEND_ID = 1147,
       RDP_SHADE_NARROW_ID = 1152, RDP_END_ISSUE_ID = 1153, RDP_SHORT_SP_ID = 1154, RDP_RING_RESTART_ID = 1155, RDP_SHORT_ROWS_ID = 1156,
       RDP_FETCH_DMA_ID = 1157,
       RDP_OPAQUE_CROSS_PLACEMENT_ID = 1160, RDP_SHADE_CARRYOVER_ID = 1161, RDP_LATE_SP_ID = 1162, RDP_TERMINAL_OWNER_ID = 1163 };
enum { ACCU_BLEND_SCANOUT_SCOPE = 1, ACCU_BLEND_ZERO_WIDTH_SCOPE };
struct text_chunk;
typedef void (*rdp_text_line)(struct text_chunk *, const char *, ...);
extern const struct accu_test_meta accu_meta_1124;
void accu_rdp_deferred_sync(struct accu_result *);
void accu_rdp_deferred_sync_emit(unsigned id, struct text_chunk *, rdp_text_line emit);
void accu_rdp_partial_freeze(struct accu_result *);
void accu_rdp_partial_freeze_emit(unsigned id, struct text_chunk *, rdp_text_line emit);
bool accu_rdp_partial_rsp_prepare(struct accu_result *);
bool accu_rdp_partial_rsp_run(uint32_t start, uint32_t end, unsigned delay, uint32_t status,
                             uint32_t *launch, uint32_t witness[3]);
void accu_rdp_texture_load(struct accu_result *);
void accu_rdp_texture_dxt(struct accu_result *);
void accu_rdp_texture_width(struct accu_result *);
void accu_rdp_opaque_triangle(struct accu_result *);
void accu_rdp_opaque_mode(struct accu_result *);
void accu_rdp_opaque_placement(struct accu_result *);
void accu_rdp_opaque_cross_placement(struct accu_result *);
void accu_rdp_opaque_device_placement(struct accu_result *);
void accu_rdp_end_extensions(struct accu_result *);
void accu_rdp_blend_fifo(struct accu_result *);
void accu_rdp_opaque_opcode(struct accu_result *);
void accu_rdp_dp_ip2(struct accu_result *);
void accu_rdp_nop_lookahead(struct accu_result *);
void accu_rdp_texture_use(struct accu_result *);
enum { RDP_FIRST_EXTENSION_WARM_SCOPE = 4, RDP_FIRST_EXTENSION_COLD_SCOPE = 5 };
void accu_rdp_first_extension(struct accu_result *);
void accu_rdp_drained_freeze(struct accu_result *);
void accu_rdp_shade_blend(struct accu_result *);
void accu_rdp_shade_narrow(struct accu_result *);
extern const struct accu_test accu_rdp_end_issue_tests[];
void accu_rdp_triangle_visibility(struct accu_result *);
void accu_rdp_triangle_visibility_emit(unsigned id, struct text_chunk *, rdp_text_line);
void accu_rdp_disjoint_triangle(struct accu_result *);
void accu_rdp_disjoint_triangle_emit(unsigned id, struct text_chunk *, rdp_text_line);
enum rdp_fetch_mode { RDP_FETCH_DEFAULT, RDP_FETCH_LATE_SP, RDP_FETCH_LATE_SP_Z };
extern enum rdp_fetch_mode accu_rdp_fetch_mode;
void accu_rdp_end_extensions_emit(unsigned id, struct text_chunk *, rdp_text_line emit);
void accu_rdp_fetch_trace_emit(unsigned id, struct text_chunk *, rdp_text_line emit);
void accu_rdp_opaque_emit(unsigned id, struct text_chunk *, rdp_text_line emit);
void accu_rdp_loadblock_controls(struct accu_result *);
void accu_rdp_loadblock_stall(struct accu_result *);
void accu_rdp_loadblock_wrapped(struct accu_result *);
void accu_rdp_loadblock_span_2049(struct accu_result *);
void accu_rdp_loadblock_span_2689(struct accu_result *);
void accu_rdp_loadblock_span_3329(struct accu_result *);
void accu_rdp_loadblock_emit(unsigned id, struct text_chunk *, rdp_text_line emit);
void accu_rdp_tlut_forward(struct accu_result *);
void accu_rdp_tlut_reversed(struct accu_result *);
void accu_rdp_tlut_emit(unsigned id, struct text_chunk *, rdp_text_line emit);
bool accu_copy_0d_block(uint32_t *prior_mi, uint32_t *prior_end);
void accu_imem_halt_drained(struct accu_result *);
void accu_imem_halt_select(struct accu_result *);

void accu_imem_halt_blocked(struct accu_result *);
void accu_imem_halt_emit(unsigned id, struct text_chunk *, rdp_text_line);
void accu_copy_0d_controls(struct accu_result *);
void accu_copy_0d_straight_z(struct accu_result *);
void accu_copy_0d_steep_z(struct accu_result *);
void accu_copy_tmem_tags_a(struct accu_result *);
void accu_copy_tmem_tags_b(struct accu_result *);
void accu_copy_tmem_line(struct accu_result *);
void accu_copy_load_only(struct accu_result *);
void accu_copy_stw_a(struct accu_result *);
void accu_copy_stw_b(struct accu_result *);
void accu_copy_z_words(struct accu_result *);
void accu_rdp_copy32_empty(struct accu_result *);
void accu_rdp_copy32_covered(struct accu_result *);
void accu_rdp_copy32_emit(unsigned id, struct text_chunk *, rdp_text_line);
void accu_rdp_capture_boot_tmem(void);
void accu_rdp_boot_tmem_result(struct accu_result *);
void accu_rdp_frozen_queue(struct accu_result *);
void accu_rdp_frozen_queue_emit(unsigned id, struct text_chunk *, rdp_text_line);
void accu_copy_0d_emit(unsigned id, struct text_chunk *, rdp_text_line);
void accu_rsp_graphics_break(struct accu_result *);
void accu_rsp_graphics_break_emit(unsigned id, struct text_chunk *, rdp_text_line);
void accu_rdp_texture_load_emit(unsigned id, struct text_chunk *, rdp_text_line);
void accu_rdp_wrap_queue_emit(unsigned id, struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));
void accu_rdp_wrap_emit(unsigned id, struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));
void accu_rdp_copy_rect_emit(unsigned id, struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));
void accu_rdp_copy_emit(unsigned id, struct text_chunk *, void (*emit)(struct text_chunk *, const char *, ...));

static inline void dma_barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

#endif
