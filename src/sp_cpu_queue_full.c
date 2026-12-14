#define producer accu_sp_cpu_queue_full_producer
#define producer_end accu_sp_cpu_queue_full_producer_end
#define offer_mem accu_sp_cpu_queue_full_offer_mem
#define offer_dram accu_sp_cpu_queue_full_offer_dram
#define offer_len accu_sp_cpu_queue_full_offer_len
#define after_break accu_sp_cpu_queue_full_after_break
#define rewrite_mem accu_sp_cpu_queue_full_rewrite_mem
#define rewrite_dram accu_sp_cpu_queue_full_rewrite_dram
#define third_len accu_sp_cpu_queue_full_third_len
#define ACCU64_INCOMING_FULL
#define PROBE_ID ACCU_SP_INCOMING_FULL
#define PROBE_WORKSPACE sp_cpu_queue_full
#include "sp_cpu_queue.inc"

ACCU_TEST_TABLE(accu_sp_cpu_queue_full_tests) = {
    {ACCU_SP_INCOMING_FULL, "sp.incoming-full", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
