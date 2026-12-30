extern const uint32_t sts_address_slot[], sts_address[], sts_store[], sts_imem_store[];
extern const uint32_t sts_extra_warm_slot[], sts_warm_previous[];

#define STS_PACKET (*(struct sts_packet *)(void *)(&STD_PACKET + 1))
#define STS_IMEM_SAVED ((uint32_t *)(void *)(&STS_PACKET + 1))
static volatile uint32_t *const sts_dmem = (void *)(STS_DMEM - 4);
static volatile uint32_t *const sts_imem = (void *)(STS_IMEM - 4);
static const volatile uint32_t *const sts_status = (void *)0xa4040010u;

_Static_assert(sizeof STD_PACKET + sizeof STS_PACKET + 3 * sizeof(uint32_t) <= ACCU_probe_packet_BYTES &&
               STS_TAIL_ROWS <= STS_DISTANCE_ROWS && STS_TAIL_PREFIX - STS_PREFIX <= 8 &&
               (CRF_ORIGIN & 31) == 0 && (CRF_TARGET & 0x3fff) + 64 <= (CRF_ORIGIN & 0x3fff) - 32 &&
               (CRF_ORIGIN & 0x3fff) + 32 <= (CRF_SHAM & 0x3fff) &&
               (STS_PREFIX + 2) * sizeof(uint32_t) == 32 && STS_DMEM + 8 < CRF_TARGET_DMEM &&
               STS_IMEM + 8 < CRF_ORIGIN_IMEM && (STS_DMEM >> 16) == (STS_IMEM >> 16),
               "The guarded words, target code and cached redirect have disjoint placements");

static size_t sts_capture_bytes(const struct sts_packet *p)
{
    return offsetof(struct sts_packet, rows) + p->count * sizeof p->rows[0];
}

static void sts_finish(struct accu_result *result)
{
    struct sts_packet *const p = &STS_PACKET;
    p->elapsed = C0_COUNT() - p->elapsed;
    bool intact = true;
    for (unsigned i = 0; i < 3 && p->count; ++i)
        intact &= sts_dmem[i] == p->saved[i] && sts_imem[i] == STS_IMEM_SAVED[i];
    if (!intact) {
        p->failures |= CRF_BAD_VALUE;
        if (result->kind != ACCU_FAULT)
            accu_exact(result, p->failures, 0);
    }
}

static void sts_capture(struct accu_result *result)
{
    sts_finish(result);
    accu_probe_capture(STD_ID, &STS_PACKET, sts_capture_bytes(&STS_PACKET));
}

static void sts_install_runner(bool long_prefix)
{
    uint32_t image[0x480 / 4];
    const unsigned words = crf_runner_end - crf_runner;
    memcpy(image, crf_runner, 4 * words);
    /* Fill the first register-only slot inside the aperture with the
       DMEM base. The three opening Count instructions stay in place. */
    image[sts_address_slot - crf_runner] = *sts_address;
    if (long_prefix)
        image[sts_extra_warm_slot - crf_runner] = *sts_warm_previous;
    accu_install_code((void *)CRF_RUNNER, image, 4 * words);
}

static void sts_case(struct sts_row *row, unsigned cell, unsigned parameter)
{
    struct crf_row *const r = &row->raw;
    r->phase = cell % CRF_PHASES;
    if (parameter >= STS_TAIL_FORWARD) {
        const unsigned arm = cell / (2 * CRF_PHASES);
        r->target = CRF_IMEM;
        r->consumer = cell / CRF_PHASES % 2;
        row->post = arm == 0 ? STS_POST_NONE : 1 + (arm - 1) / STS_TAIL_DISTANCES;
        row->distance = arm == 0 ? 1 : STS_PREFIX + (arm - 1) % STS_TAIL_DISTANCES;
    } else if (parameter >= STS_DISTANCE_FORWARD) {
        const unsigned arm = cell / (2 * CRF_PHASES) % STS_DISTANCE_ARMS;
        r->target = cell / (STS_DISTANCE_ARMS * 2 * CRF_PHASES) ? CRF_DMEM : CRF_IMEM;
        r->consumer = cell / CRF_PHASES % 2;
        row->post = arm == 0 ? STS_POST_NONE : 1 + (arm - 1) / STS_PREFIX;
        row->distance = arm == 0 ? 1 : 1 + (arm - 1) % STS_PREFIX;
    } else if (cell >= STS_ROWS) {
        const unsigned arm = (cell - STS_ROWS) / (2 * CRF_PHASES);
        r->target = CRF_IMEM;
        r->consumer = (cell - STS_ROWS) / CRF_PHASES % 2;
        if (arm < 3) {
            row->post = STS_POST_DMEM;
            row->distance = 4 + arm;
        } else {
            static const uint8_t distances[] = {1, STS_TAIL_PREFIX, 9, 10};
            row->post = arm == 4 ? STS_POST_NONE : STS_POST_IMEM;
            row->distance = distances[arm - 3];
        }
    } else {
        const bool xor = cell >= STS_PAIRS;
        r->target = xor || cell / (CRF_CONSUMERS * CRF_PHASES) % 2 ? CRF_IMEM : CRF_HOT;
        r->consumer = xor ? STS_XOR : cell / CRF_PHASES % CRF_CONSUMERS;
        row->post = !xor && cell / (2 * CRF_CONSUMERS * CRF_PHASES) % 2;
        row->distance = !xor;
    }
}

static void sts_run(unsigned parameter, bool compact)
{
    struct sts_packet *const p = &STS_PACKET;
    const bool full = parameter >= STS_DISTANCE_FORWARD;
    const bool tail = parameter >= STS_TAIL_FORWARD;
    const unsigned count = tail ? STS_TAIL_ROWS : full ? STS_DISTANCE_ROWS : STS_ROWS + (compact ? STS_COMPACT_ROWS : 0);
    *p = (struct sts_packet){.magic = STS_MAGIC, .version = tail ? 4 : full || compact ? 3 : 2, .id = STD_ID,
                            .parameter = parameter, .elapsed = C0_COUNT()};
    if (!accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy() ||
        vi[0] || vi[9] || vi[10] != 0x03ff0000u) {
        p->failures = CRF_BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < 3; ++i) {
        p->saved[i] = sts_dmem[i];
        STS_IMEM_SAVED[i] = sts_imem[i];
    }
    crf_install_images();
    unsigned previous_prefix = 0;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned cell = parameter & 1 ? count - 1 - i : i;
        struct sts_row *const row = &p->rows[p->count++];
        struct crf_row *const r = &row->raw;
        sts_case(row, cell, parameter);
        const unsigned prefix = sts_prefix(p->version, row->distance);
        const uintptr_t start = CRF_ORIGIN - 4 * (prefix - STS_PREFIX);
        if (prefix != previous_prefix) {
            sts_install_runner(prefix == STS_TAIL_PREFIX);
            previous_prefix = prefix;
        }
        uint32_t origin[STS_TAIL_PREFIX + 2] = {0};
        origin[prefix] = crf_origin_body[0];
        origin[prefix + 1] = crf_origin_body[1];
        if (row->post)
            origin[prefix - row->distance] = row->post == STS_POST_IMEM ? *sts_imem_store : *sts_store;
        accu_install_code((void *)start, origin, 4 * (prefix + 2));
        uint32_t image[16] = {0};
        std_target_image(image, r->consumer);
        const uintptr_t target = r->target == CRF_IMEM ? CRF_TARGET_IMEM :
                                 r->target == CRF_DMEM ? CRF_TARGET_DMEM : CRF_TARGET;
        accu_install_code((void *)CRF_TARGET, image, sizeof image);
        write_sp_code(target == CRF_TARGET_DMEM ? CRF_TARGET_DMEM : CRF_TARGET_IMEM, image, 16);
        volatile uint32_t *const data = row->post == STS_POST_IMEM ? sts_imem : sts_dmem;
        data[0] = data[2] = STS_GUARD;
        data[1] = STS_OLD;
        __asm__ volatile("sync" ::: "memory");
        row->status[0] = *sts_status;
        /* VR4300 UM §§4.9 and 6.3.3. Keep the posted store inside the
           warmed prefix and take Count in the same JR delay slot. */
        const uintptr_t source = start + (row->distance ? 0 : 4 * prefix);
        crf_run_visit(r, p->origin, r->phase, CRF_SHAM, target + CRF_LANDING, source);
        row->status[1] = *sts_status;
        row->word = data[1];
        row->guards[0] = data[0];
        row->guards[1] = data[2];
        r->failures = sts_score_visit(row, p->origin, prefix);
        const volatile uint32_t *const code = (void *)(target | 0x20000000u);
        for (unsigned word = 0; word < 16; ++word)
            if (code[word] != image[word])
                r->failures |= CRF_BAD_VALUE;
        p->failures |= r->failures;
    }
    if (accu_refresh_devices_busy())
        p->failures |= CRF_BAD_SETUP;
    if (!p->failures)
        p->failures |= sts_bank_match(p);
}

static void sp_target_shift(struct accu_result *result, unsigned parameter)
{
    uint32_t origin;
    if (!crf_prepare(result, &origin)) {
        accu_exact(result, CRF_BAD_SETUP, 0);
        return;
    }
    accu_after_cleanup(sts_capture);
    sts_run(parameter, false);
    accu_exact(result, STS_PACKET.failures, 0);
}
