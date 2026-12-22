#ifndef ACCU64_CPU_RSP_TIMING_H
#define ACCU64_CPU_RSP_TIMING_H

#define CPU_RSP_ITERATIONS 1024
#define CPU_RSP_BEAM_BUDGET 12000

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stdint.h>

enum { CPU_RSP_COMPUTE = 298, CPU_RSP_MIXED };
enum { CPU_RSP_IDLE, CPU_RSP_RESIDENT, CPU_RSP_READ, CPU_RSP_WRITE, CPU_RSP_ARMS };
enum { CPU_RSP_REPEATS = 4 };

struct cpu_rsp_cursor {
    uint32_t status, mem, dram, pc;
};

struct cpu_rsp_sample {
    uint32_t count;
    struct cpu_rsp_cursor before, after, final;
};

struct cpu_rsp_trace {
    struct cpu_rsp_sample samples[CPU_RSP_REPEATS][CPU_RSP_ARMS];
    int32_t median_delta2[CPU_RSP_ARMS];
};

const struct cpu_rsp_trace *accu_cpu_rsp_trace(unsigned id);
enum { CPU_RSP_VISIBLE_LOADS = 854, CPU_RSP_BLANK_LOADS,
       CPU_RSP_VISIBLE_DMA, CPU_RSP_BLANK_DMA };
enum { CPU_RSP_BEAM_REPEATS = 4 };

struct cpu_rsp_beam_bounds { int32_t lower, upper; };

/* Case 396: quiet VI, constant-body observer, 1 MiB-aligned source +16.
 * Pad measured polling/Count-only envelopes by 128 payload bytes per arm.
 * The contrast covers independent endpoints, rather than only paired runs. */
enum { CPU_RSP_CURSOR_POLL_MIN = 25888, CPU_RSP_CURSOR_POLL_MAX = 26528,
       CPU_RSP_CURSOR_WAIT_MIN = 26144, CPU_RSP_CURSOR_WAIT_MAX = 26528,
       CPU_RSP_CURSOR_DELTA_MIN = CPU_RSP_CURSOR_WAIT_MIN - CPU_RSP_CURSOR_POLL_MAX,
       CPU_RSP_CURSOR_DELTA_MAX = CPU_RSP_CURSOR_WAIT_MAX - CPU_RSP_CURSOR_POLL_MIN };

static inline struct cpu_rsp_beam_bounds accu_imem_cursor_bounds(bool count_only)
{
    return count_only ? (struct cpu_rsp_beam_bounds){CPU_RSP_CURSOR_WAIT_MIN, CPU_RSP_CURSOR_WAIT_MAX} :
                        (struct cpu_rsp_beam_bounds){CPU_RSP_CURSOR_POLL_MIN, CPU_RSP_CURSOR_POLL_MAX};
}

static inline struct cpu_rsp_beam_bounds accu_cpu_rsp_beam_bounds(unsigned id, bool pal)
{
    static const struct { int32_t center, margin; } references[] = {
        {359, 4}, {391, 4}, {39112, 1800}, {50016, 1800},
    };
    unsigned arm = id - CPU_RSP_VISIBLE_LOADS;
    /* PAL captures measured 348--350 visible loads with the same register
     * geometry. Its physical VI clock differs; retain the four-load margin. */
    int32_t center = pal && arm == 0 ? 349 : references[arm].center;
    int32_t margin = references[arm].margin;
    /* NTSC layouts/launch phases scored 353--359 loads. Pad that observed
     * envelope by four loads instead of padding only its original center.
     * Preserve the separately measured PAL reference. */
    int32_t lower = !pal && arm == 0 ? 349 : center - margin;
    return (struct cpu_rsp_beam_bounds){2 * lower, 2 * (center + margin)};
}

struct cpu_rsp_beam_edge {
    uint32_t count, vi, status, mem, dram;
};

struct cpu_rsp_beam_sample {
    struct cpu_rsp_beam_edge before, after;
    uint32_t elapsed, loads, checksum, final_mem, final_dram;
    int32_t bytes;
    uint32_t failed;
};

struct cpu_rsp_beam_trace {
    unsigned line, count;
    uint32_t source;
    struct cpu_rsp_beam_sample samples[CPU_RSP_BEAM_REPEATS];
};

const struct cpu_rsp_beam_trace *accu_cpu_rsp_beam_trace(unsigned id);

enum { RSP_FC0_ID = 392, RSP_SCALAR_BRANCH_ID = 1025, RSP_DMA_PREFIX_ID = 1027, RSP_DMA_ROW_ID = 1028, RSP_RELEASE_PHASE_ID = 1029, RSP_RELEASE_LENGTH_ID = 1030, RSP_DMA_SEAM_ID = 1031, RSP_DMA_512_ID = 1038, RSP_DMA_512_VIS_ID = 1039, RSP_DMEM_READ_ID = 1040, RSP_DMEM_ROLLOVER_ID = 1043 };
enum { RSP_DMEM_GRANT_SCOPE = 1 };
struct accu_result;

struct accu_dmem_grant_tap {
    struct { uint32_t lo, hi; } release;
    struct { uint32_t open, value, close; } before, demand;
    uint32_t cause;
    struct { uint32_t open, value, close; } after;
};
typedef void accu_dmem_grant_sampler(uintptr_t, unsigned, struct accu_dmem_grant_tap *, void *);
extern const uint32_t accu_dmem_grant_sample[], accu_dmem_grant_sample_end[];

void accu_dmem_grant_sweep(struct accu_result *);
enum { RSP_DMA_512_COUNT_FIRST = 1517, RSP_DMA_512_COUNT_ROWS = 7 };
void accu_rsp_dma512_batch(bool enabled);
struct text_chunk;
typedef void (*rsp_timing_text_line)(struct text_chunk *, const char *, ...);
void accu_rsp_timing_emit(unsigned id, struct text_chunk *, rsp_timing_text_line);
#endif

#endif
