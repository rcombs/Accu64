/* Used by the staged IPL3 and the late Accu64 test. Boot uses 32-bit
   SP memory transfers throughout, including when it publishes the ledger. */
typedef void (*eit_call)(volatile struct boot_imem_stamps *, unsigned);
extern const uint32_t eit_runner[], eit_alu[], eit_local[], eit_multiply[];

#ifdef ACCU64_BOOT_IMEM
/* Stage 1's DMEM reservation belongs to the loader and its stack. */
#define EIT_HELPER __attribute__((section(".accu_boot_refresh")))
#else
#define EIT_HELPER
#endif

static volatile uint32_t *const eit_data = (void *)EIT_DATA;
static volatile uint32_t *const eit_imem = (void *)EIT_TARGET;

static inline __attribute__((always_inline)) uint32_t eit_read(uintptr_t address)
{
    return *(volatile const uint32_t *)address;
}

static inline __attribute__((always_inline)) uint32_t eit_count(void)
{
    uint32_t count;
    __asm__ volatile("mfc0 %0,$9" : "=r"(count) : : "memory");
    return count;
}

static EIT_HELPER void eit_state(volatile struct boot_imem_state *state)
{
    /* Snapshot SP before writing the IMEM ledger. IO_FULL can reflect
       the CPU's preceding posted SP writes even with DMA idle. */
    const uint32_t sp = eit_read(0xa4040010u);
    const uint32_t full = eit_read(0xa4040014u);
    const uint32_t busy = eit_read(0xa4040018u);
    const uint32_t pc = eit_read(0xa4080000u);
    state->count = eit_count();
    state->ri_select = eit_read(0xa470000cu);
    state->ri_refresh = eit_read(0xa4700010u);
    state->vi = eit_read(0xa4400000u);
    state->horizontal = eit_read(0xa440001cu);
    state->leap = eit_read(0xa4400020u);
    state->v_start = eit_read(0xa4400028u);
    state->sp = sp;
    state->sp_full = full;
    state->sp_busy = busy;
    state->pi = eit_read(0xa4600010u);
    state->pc = pc;
}

static EIT_HELPER bool eit_idle(const volatile struct boot_imem_state *state)
{
    return (state->sp & 1u) && !state->sp_full && !state->sp_busy &&
           !(state->pi & 3u) && !(state->vi & 3u);
}

static EIT_HELPER const uint32_t *eit_image(unsigned form)
{
    if (form == EIT_ALU)
        return eit_alu;
    return form == EIT_LOCAL ? eit_local : eit_multiply;
}

static inline unsigned eit_trips(unsigned order)
{
    /* Keep the pre-training plan in registers. A ROM halfword load
       would mix cartridge service into the choice of trial length. */
    const unsigned length = order / EIT_FORMS;
    return length ? 64 * (length + 1) : 8;
}

static EIT_HELPER void eit_prepare(volatile struct boot_imem_visit *row, unsigned order)
{
    row->form = order % EIT_FORMS;
    row->requested = eit_trips(order);
    const uint32_t *const image = eit_image(row->form);
    for (unsigned i = 0; i < EIT_IMAGE_BYTES / 4; ++i)
        eit_imem[i] = image[i];
    eit_data[0] = EIT_GUARD;
    eit_data[1] = EIT_A;
    eit_data[2] = EIT_B;
    eit_data[3] = EIT_SENTINEL;
    eit_data[4] = EIT_SENTINEL;
    eit_data[5] = ~EIT_GUARD;
    row->stamp.done = 0;
    __asm__ volatile("sync" ::: "memory");
}

static EIT_HELPER void eit_check(volatile struct boot_imem_visit *row)
{
    const volatile struct boot_imem_stamps *const s = &row->stamp;
    const uint32_t open = s->open[2];
    const bool product = row->form == EIT_MULTIPLY;
    if (s->done != 1 || s->trips != row->requested || s->mismatch ||
        s->product_hi != (product ? EIT_HI : 0) || s->product_lo != (product ? EIT_LO : 0) ||
        s->product_use != (product ? (EIT_HI | EIT_LO) : 0) ||
        s->entry - open == 0 || s->entry - open >= s->terminal - open ||
        s->terminal - open >= s->drain - open || s->drain - open >= s->close[0] - open)
        row->flags |= EIT_BAD_PATH;

    uint32_t cycles;
    const uint32_t stamps[] = {s->open[0], s->open[1], open, s->close[0], s->close[1], s->close[2]};
    if (accu_count_phase_cycles(stamps, &cycles)) {
        row->half[0] = stamps[1] - stamps[0] - 1;
        row->half[1] = stamps[4] - stamps[3] - 1;
        row->clocks = cycles;
    } else {
        row->half[0] = UINT32_MAX;
        row->half[1] = UINT32_MAX;
        row->clocks = 0;
    }

    for (unsigned i = 0; i < EIT_DATA_WORDS; ++i)
        row->data[i] = eit_data[i];
    const bool memory = row->form != EIT_ALU;
    if (row->data[0] != EIT_GUARD || row->data[1] != EIT_A || row->data[2] != EIT_B ||
        row->data[3] != (memory ? EIT_A : EIT_SENTINEL) ||
        row->data[4] != (memory ? EIT_B : EIT_SENTINEL) || row->data[5] != ~EIT_GUARD)
        row->flags |= EIT_BAD_MEMORY;
    const uint32_t *const image = eit_image(row->form);
    for (unsigned i = 0; i < EIT_IMAGE_BYTES / 4; ++i)
        if (eit_imem[i] != image[i])
            row->flags |= EIT_BAD_MEMORY;
}

static EIT_HELPER bool eit_same_context(const volatile struct boot_imem_epoch *epoch)
{
    const volatile struct boot_imem_state *const a = &epoch->before, *const b = &epoch->after;
    return eit_idle(a) && eit_idle(b) && !((a->sp ^ b->sp) & ~EIT_SP_IO_FULL) && a->pc == b->pc &&
           a->pi == b->pi && a->ri_select == b->ri_select &&
           !((a->ri_refresh ^ b->ri_refresh) & ~(1u << 16)) && a->horizontal == b->horizontal &&
           a->leap == b->leap && a->v_start == b->v_start && a->vi == b->vi;
}

static EIT_HELPER void eit_clear(volatile struct boot_imem_epoch *epoch)
{
    volatile uint32_t *const words = (volatile uint32_t *)epoch;
    for (unsigned i = 0; i < sizeof *epoch / sizeof words[0]; ++i)
        words[i] = 0;
}

static EIT_HELPER void eit_copy(volatile struct boot_imem_epoch *out, const volatile struct boot_imem_epoch *in)
{
    volatile uint32_t *const dst = (volatile uint32_t *)out;
    const volatile uint32_t *const src = (volatile const uint32_t *)in;
    dst[0] = 0;
    for (unsigned i = 1; i < sizeof *out / sizeof dst[0]; ++i)
        dst[i] = src[i];
    __asm__ volatile("sync" ::: "memory");
    dst[0] = src[0];
}
#undef EIT_HELPER
