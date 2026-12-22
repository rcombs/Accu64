#define producer accu_sp_cpu_queue_normal_producer
#define producer_end accu_sp_cpu_queue_normal_producer_end
#define offer_mem accu_sp_cpu_queue_normal_offer_mem
#define offer_dram accu_sp_cpu_queue_normal_offer_dram
#define offer_len accu_sp_cpu_queue_normal_offer_len
#define after_break accu_sp_cpu_queue_normal_after_break
#define rewrite_mem accu_sp_cpu_queue_normal_rewrite_mem
#define rewrite_dram accu_sp_cpu_queue_normal_rewrite_dram
#define third_len accu_sp_cpu_queue_normal_third_len
#define PROBE_ID ACCU_SP_CPU_QUEUE
#define PROBE_WORKSPACE sp_cpu_queue_normal
#include "sp_cpu_queue.inc"

ACCU_TEST_TABLE(accu_sp_cpu_queue_normal_tests) = {
    {ACCU_SP_CPU_QUEUE, "sp.cpu-queue", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
