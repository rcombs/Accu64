#ifndef ACCU64_RDP_LOADBLOCK_PRESSURE_LAYOUT_H
#define ACCU64_RDP_LOADBLOCK_PRESSURE_LAYOUT_H

#define LCP_LINE 192
#define LCP_END_AGE 576
#define LCP_SP_AGE 640
#define LCP_STOP_AGE 16500
#define LCP_SAMPLE_STEP 96
#define LCP_EDGE_LIMIT 2600000
#define LCP_LW_PER_BLOCK 8

#define LCP_PLAN_END 0
#define LCP_PLAN_FIRST 4
#define LCP_PLAN_SECOND 8
#define LCP_PLAN_WATCH 12
#define LCP_PLAN_MASK 16
#define LCP_PLAN_MATCH 20
#define LCP_PLAN_DELAY 24
#define LCP_STAGE 28
#define LCP_EDGE 32
#define LCP_OFFER 48
#define LCP_RELEASE 56
#define LCP_CPU 64
#define LCP_NEGATIVE 80
#define LCP_POSITIVE 92
#define LCP_OPEN_TAG 104
#define LCP_CLOSE_TAG 112
#define LCP_CLOCK_BYTES 120
#define LCP_PLAN_PERIOD LCP_CLOCK_BYTES
#define LCP_PACED_PERIOD 224

#define LCP_SP_COUNT 40
#define LCP_SP_RUNWAY 52
#define LCP_SP_ARG_DRAM 0x00
#define LCP_SP_ARG_LOCAL 0x04
#define LCP_SP_ARG_LEN 0x08
#define LCP_SP_ARG_STRIDE 0x0c
#define LCP_SP_DONE 0x10
#define LCP_SP_SUM 0x14
#define LCP_SP_OVERRUN 0x18

#define LCP_SP_READS 0x1c
#define LCP_SP_SLOT_BYTES 24

#if defined(ACCU_LCP_SP_PLACEMENT) || defined(ACCU_LCP_SP_LENGTH)
#define ACCU_LCP_PROGRESS
#define accu_lcp_cpu_deadline LCP_CADENCE_SYMBOL(cpu_deadline)
#endif

#ifdef ACCU_LCP_CADENCE
#if defined(ACCU_LCP_SP_LENGTH)
#define LCP_CADENCE_SYMBOL(name) accu_lcp_length_##name
#elif defined(ACCU_LCP_SP_PLACEMENT)
#define LCP_CADENCE_SYMBOL(name) accu_lcp_placement_##name
#elif defined(ACCU_LCP_CPU_SPACING)
#define LCP_CADENCE_SYMBOL(name) accu_lcp_spacing_##name
#else
#define LCP_CADENCE_SYMBOL(name) accu_lcp_cadence_##name
#endif
#define accu_lcp_cpu LCP_CADENCE_SYMBOL(cpu)
#define accu_lcp_cpu_end LCP_CADENCE_SYMBOL(cpu_end)
#define accu_lcp_end_offer LCP_CADENCE_SYMBOL(end_offer)
#define accu_lcp_cpu_lw LCP_CADENCE_SYMBOL(cpu_lw)
#define accu_lcp_rsp LCP_CADENCE_SYMBOL(rsp)
#define accu_lcp_rsp_offer LCP_CADENCE_SYMBOL(rsp_offer)
#define accu_lcp_rsp_break LCP_CADENCE_SYMBOL(rsp_break)
#define accu_lcp_rsp_end LCP_CADENCE_SYMBOL(rsp_end)
#define accu_lcp_rsp_first LCP_CADENCE_SYMBOL(rsp_first)
#endif

#endif
