/* Shared only by the diagnostic loader's three startup stages. */
#define BOOT_BUDGET ((volatile struct accu_ipl3_budget *)ACCU_IPL3_BUDGET_ADDRESS)
#define BOOT_CACHE_DRAIN ((volatile struct accu_ipl3_cache_drain *)ACCU_IPL3_CACHE_DRAIN_ADDRESS)

static inline __attribute__((always_inline)) uint32_t boot_budget_count(void)
{
    uint32_t count;
    asm volatile ("mfc0 %0,$9" : "=r"(count) : : "memory");
    return count;
}

static inline __attribute__((always_inline)) void boot_budget_dma(
    volatile struct accu_ipl3_budget_dma *trace, uint32_t dram, uint32_t device,
    uint32_t bytes, uint32_t before, uint32_t after)
{
    trace->dram = dram;
    trace->device = device;
    trace->bytes = bytes;
    trace->before = before;
    trace->after = after;
}
