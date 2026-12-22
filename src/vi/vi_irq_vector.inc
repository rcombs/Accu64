/* The owning probe supplies its VI, MI mask and general-vector pointers. */

struct vi_irq_saved {
    uint32_t status, mask, vector[2], epc, taglo, taghi;
    bool armed;
};
#ifdef VI_IRQ_SAVE_STORAGE
#define saved (*(struct vi_irq_saved *)VI_IRQ_SAVE_STORAGE)
#else
static struct vi_irq_saved saved;
#endif

static uint32_t status_read(void)
{
    uint32_t result;
    __asm__ volatile("mfc0 %0,$12" : "=r"(result) :: "memory");
    return result;
}

static void status_write(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static void set_mask(uint32_t sources)
{
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (sources & (1u << i) ? 2u : 1u) << (2 * i);
    *mask = command;
    dma_barrier();
}

static void set_vector(uint32_t head, uint32_t slot)
{
    vector[0] = head;
    vector[1] = slot;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
    dma_barrier();
}

static void restore_cpu(void)
{
    if (!saved.armed)
        return;
    status_write(saved.status & ~0xff01u);
    set_mask(0);
    vi[3] = 1023;
    vi[4] = 0;
    set_vector(saved.vector[0], saved.vector[1]);
    __asm__ volatile("mtc0 %0,$14; mtc0 %1,$28; mtc0 %2,$29; nop; nop; nop"
                     :: "r"(saved.epc), "r"(saved.taglo), "r"(saved.taghi) : "memory");
    set_mask(saved.mask);
    saved.armed = false;
    status_write(saved.status);
}

