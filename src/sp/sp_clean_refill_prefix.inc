#define RFP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.138.sp_clean_refill_prefix")))
#define RFP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.138.sp_clean_refill_prefix_c")))

enum { RFP_MAGIC = 0x52465031, RFP_SUSTAINED = SCA_LOADS + 1, RFP_REPEATS = 2 };
static const uint8_t rfp_prefixes[] RFP_DATA = {0, 1, 2, 3, 4, 8, RFP_SUSTAINED};
static const uint8_t rfp_widths[] RFP_DATA = {200, 32};
enum {
    RFP_PROFILES = sizeof rfp_prefixes / sizeof *rfp_prefixes * 2,
    RFP_ARMS = sizeof rfp_widths / sizeof *rfp_widths * RFP_PROFILES * RFP_REPEATS,
};

extern const uint32_t accu_sca_warm_limit[], accu_sca_warm_first[], accu_sca_pre_gate_slot[], accu_sca_release_gate_slot[];
extern const uint32_t accu_sca_prepare_loop[], accu_sca_load_group[], accu_sca_repeat_loop[], accu_sca_save_cpu[];
extern const uint32_t accu_sca_cpu_padding[], accu_crf_prepare[], accu_crf_repeat[], accu_crf_repeat_end[];
extern const uint32_t accu_crf_clear_counter[], accu_crf_hook[], accu_crf_hook_end[];
extern const uint32_t accu_crf_publish[], accu_crf_publish_return[];

_Static_assert(VISITS * RFP_ARMS <= RWP_VISITS && SCA_LOADS == 8 &&
    offsetof(struct sca_clock, reserved[0]) == CRF_OPEN && offsetof(struct sca_clock, reserved[1]) == CRF_CLOSE,
    "RFP1 fits the RWS1 packet and records two Count words in the existing clock record");

static inline unsigned rfp_code_slot(const uint32_t *word)
{
    return word - accu_sustained_cpu;
}

static inline uint32_t rfp_branch(unsigned from, unsigned to)
{
    return 0x10000000u | ((to - from - 1) & 0xffffu);
}

enum { RFH_DIRECT = -1, RFH_NOPS = 8, RFH_RUNWAY_BYTES = 64 };
_Static_assert((RFH_NOPS + 2) * 4 <= RFH_RUNWAY_BYTES, "RFH1 runway includes a branch and delay slot");

static RFP_CODE void rfp_install(unsigned misses, bool observed, int cpu_nops)
{
    uint32_t image[SCA_CODE_BYTES / 4];
    memcpy(image, accu_sustained_cpu, sizeof image);
    if (misses && misses != RFP_SUSTAINED)
        image[rfp_code_slot(accu_sca_warm_first)] += SCA_CPU_HOT - SCA_CPU_FIRST;
    if (observed) {
        const unsigned padding = rfp_code_slot(accu_sca_cpu_padding);
        const unsigned load = rfp_code_slot(accu_sca_load_group);
        const unsigned prepare = rfp_code_slot(accu_sca_prepare_loop);
        const unsigned retry = rfp_code_slot(accu_sca_repeat_loop);
        const unsigned save = rfp_code_slot(accu_sca_save_cpu);
        const unsigned publish = padding + (accu_crf_publish - accu_crf_hook);
        const unsigned publish_return = padding + (accu_crf_publish_return - accu_crf_hook);
        /* Use spare gate delay slots to prepare the first-loop route and counter. */
        image[rfp_code_slot(accu_sca_pre_gate_slot)] = *accu_crf_clear_counter;
        image[rfp_code_slot(accu_sca_release_gate_slot)] =
            0x26ee0000u | (((load - padding) * 4) & 0xffff); /* addiu t6,s7,load-hook */
        image[rfp_code_slot(accu_sca_warm_limit)] += 32;
        memcpy(image + prepare, accu_crf_prepare, (accu_crf_repeat - accu_crf_prepare) * 4);
        memcpy(image + retry, accu_crf_repeat, (accu_crf_repeat_end - accu_crf_repeat) * 4);
        memcpy(image + padding, accu_crf_hook, (accu_crf_hook_end - accu_crf_hook) * 4);
        image[padding] = rfp_branch(padding, load);
        image[save] = rfp_branch(save, publish);
        image[publish_return] = rfp_branch(publish_return, save + 2);
        if (cpu_nops != RFH_DIRECT) {
            const unsigned runway = padding + 32 / 4;
            const unsigned return_slot = runway + RFH_NOPS;
            /* The two timeout setup instructions execute in branch delay slots.
               The warmed zero words vary the entry without moving either Count read. */
            image[prepare] = rfp_branch(prepare, return_slot - (unsigned)cpu_nops);
            image[prepare + 1] = accu_crf_prepare[0];
            image[return_slot] = rfp_branch(return_slot, prepare + 2);
            image[return_slot + 1] = accu_crf_prepare[1];
            image[rfp_code_slot(accu_sca_warm_limit)] += RFH_RUNWAY_BYTES;
        }
    }
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, sizeof image);
}

static inline uint32_t rfp_load_address(uint32_t first, unsigned slot)
{
    return first + (slot & 1 ? PRESS_D_ALIAS : 0) + (slot / 2) * 4;
}

static RFP_CODE void rfp_stage(unsigned mode, unsigned misses, bool observed, uint32_t first)
{
    if (misses == RFP_SUSTAINED) {
        sca_stage_cpu(mode, PRESS_COMMAND, SCA_CURSOR);
    } else {
        const uint32_t alias = first + PRESS_D_ALIAS;
        sca_cpu_line(first, alias);
        sca_cpu_line(alias, first);
        sca_cpu_line(SCA_CPU_HOT, SCA_CPU_HOT);
        sca_cpu_line(SCA_CPU_SINK, 0);
        sca_live = (struct sca_clock){
            .end = PRESS_COMMAND,
            .first = 0x80000000u | (misses ? first : SCA_CPU_HOT),
            .second = 0x80000000u | alias, .store = 0x80000000u | SCA_CPU_SINK,
        };
        for (unsigned slot = 0; slot < misses; ++slot) {
            const unsigned next = slot + 1;
            *sca_ram(rfp_load_address(first, slot)) =
                0x80000000u | (next == misses ? SCA_CPU_HOT : rfp_load_address(first, next));
        }
    }
    if (observed)
        sca_live.observer = (uintptr_t)ACCU_SCRATCH(cache_pressure_code) + 4 * rfp_code_slot(accu_sca_cpu_padding);
}

static inline uint32_t rfp_tag(uint32_t address)
{
    return ((address >> 4) & 0xffffff00u) | 0xc0u;
}

static RFP_CODE unsigned rfp_finish(const struct sca_clock *s, unsigned misses, uint32_t first, uint32_t *backing)
{
    const uint32_t hot = rfp_tag(SCA_CPU_HOT);
    const uint32_t second = first + PRESS_D_ALIAS;
    const uint32_t alias = rfp_tag(second);
    const uint32_t last = rfp_tag(misses & 1 ? first : second);
    unsigned errors = 0;
    if (s->first != (0x80000000u | (misses ? first : SCA_CPU_HOT)) ||
        s->second != (0x80000000u | second) || s->store != (0x80000000u | SCA_CPU_SINK) ||
        (s->pre_tags[0] & 0xffffffc0u) != (misses ? alias : hot) || (s->pre_tags[1] & 0xffffffc0u) != alias ||
        (s->post_tags[0] & 0xffffffc0u) != hot || (s->post_tags[1] & 0xffffffc0u) != last ||
        !s->iterations || s->next != (0x80000000u | SCA_CPU_HOT))
        errors |= PRESS_BAD_TAG;

    const uint32_t addresses[] = {first, second};
    for (unsigned line = 0; line < 2; ++line) {
        const unsigned address = addresses[line];
        const uint32_t original[] = {0x80000000u | addresses[1 - line], 0, SCA_GUARD, SCA_GUARD ^ address};
        const volatile uint32_t *const ram = sca_ram(address);
        for (unsigned word = 0; word < 4; ++word) {
            const unsigned slot = 2 * word + line;
            const unsigned next = slot + 1;
            const uint32_t expected = slot < misses ?
                (0x80000000u | (next == misses ? SCA_CPU_HOT : rfp_load_address(first, next))) : original[word];
            if (ram[word] != expected)
                errors |= PRESS_BAD_BACKING;
        }
    }

    data_cache_hit_writeback(pressure_ram(SCA_CPU_SINK), 16);
    fence();
    const volatile uint32_t *const resident = sca_ram(SCA_CPU_HOT);
    const volatile uint32_t *const sink = sca_ram(SCA_CPU_SINK);
    if (resident[0] != (0x80000000u | SCA_CPU_HOT) || resident[1] || resident[2] != SCA_GUARD ||
        resident[3] != (SCA_GUARD ^ SCA_CPU_HOT) ||
        sink[0] != 0x80000000u || sink[1] != s->iterations || sink[2] != SCA_GUARD ||
        sink[3] != (SCA_GUARD ^ SCA_CPU_SINK))
        errors |= PRESS_BAD_BACKING;
    *backing = sink[1];
    return errors;
}

#undef RFP_CODE
#undef RFP_DATA
