#ifndef ACCU64_CPU_RSP_TIMING_H
#define ACCU64_CPU_RSP_TIMING_H

#define CPU_RSP_ITERATIONS 1024
#define CPU_RSP_BEAM_BUDGET 12000

#ifndef __ASSEMBLER__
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

enum { RSP_FC0_ID = 392, RSP_SCALAR_BRANCH_ID = 1025 };
struct text_chunk;
typedef void (*rsp_timing_text_line)(struct text_chunk *, const char *, ...);
void accu_rsp_timing_emit(unsigned id, struct text_chunk *, rsp_timing_text_line);
#endif

#endif
