extern const uint32_t sts_address_slot[], sts_address[], sts_store[];

#define STS_PACKET (*(struct sts_packet *)(void *)(&STD_PACKET + 1))
static volatile uint32_t *const sts_dmem = (void *)STS_DMEM;
static const volatile uint32_t *const sts_status = (void *)0xa4040010u;

_Static_assert(sizeof STD_PACKET + sizeof STS_PACKET <= ACCU_probe_packet_BYTES &&
               (STS_PREFIX + 2) * sizeof(uint32_t) == 32 && STS_DMEM < CRF_TARGET_DMEM,
               "The posted store and prefix fit separate DMEM and cached lines");

static size_t sts_capture_bytes(const struct sts_packet *p)
{
    return offsetof(struct sts_packet, rows) + p->count * sizeof p->rows[0];
}

static void sts_finish(struct accu_result *result)
{
    struct sts_packet *const p = &STS_PACKET;
    p->elapsed = C0_COUNT() - p->elapsed;
    if (p->count && (sts_dmem[-1] != p->saved[0] || sts_dmem[0] != p->saved[1] || sts_dmem[1] != p->saved[2])) {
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

static void sts_install_runner(void)
{
    uint32_t image[0x480 / 4];
    const unsigned words = crf_runner_end - crf_runner;
    memcpy(image, crf_runner, 4 * words);
    /* Fill the first register-only slot inside the aperture with the
       DMEM base. The three opening Count instructions stay in place. */
    image[sts_address_slot - crf_runner] = *sts_address;
    accu_install_code((void *)CRF_RUNNER, image, 4 * words);
}

static void sts_run(unsigned parameter)
{
    struct sts_packet *const p = &STS_PACKET;
    *p = (struct sts_packet){.magic = STS_MAGIC, .version = 2, .id = STD_ID,
                            .parameter = parameter, .elapsed = C0_COUNT()};
    if (!accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy() ||
        vi[0] || vi[9] || vi[10] != 0x03ff0000u) {
        p->failures = CRF_BAD_SETUP;
        return;
    }
    p->saved[0] = sts_dmem[-1];
    p->saved[1] = sts_dmem[0];
    p->saved[2] = sts_dmem[1];
    crf_install_images();
    sts_install_runner();
    uint32_t origin[STS_PREFIX + 2] = {0};
    origin[STS_PREFIX] = crf_origin_body[0];
    origin[STS_PREFIX + 1] = crf_origin_body[1];

    for (unsigned i = 0; i < STS_ROWS; ++i) {
        const unsigned cell = parameter == STS_REVERSE ? STS_ROWS - 1 - i : i;
        struct sts_row *const row = &p->rows[p->count++];
        struct crf_row *const r = &row->raw;
        const bool xor = cell >= STS_PAIRS;
        r->phase = cell % CRF_PHASES;
        r->target = xor || cell / (CRF_CONSUMERS * CRF_PHASES) % 2 ? CRF_IMEM : CRF_HOT;
        r->consumer = xor ? STS_XOR : cell / CRF_PHASES % CRF_CONSUMERS;
        row->post = !xor && cell / (2 * CRF_CONSUMERS * CRF_PHASES) % 2;
        row->distance = !xor;
        origin[STS_PREFIX - 1] = row->post ? *sts_store : 0;
        accu_install_code((void *)CRF_ORIGIN, origin, sizeof origin);
        std_install_targets(r->consumer);
        sts_dmem[-1] = sts_dmem[1] = STS_GUARD;
        sts_dmem[0] = STS_OLD;
        __asm__ volatile("sync" ::: "memory");
        row->status[0] = *sts_status;
        const uintptr_t target = r->target == CRF_IMEM ? CRF_TARGET_IMEM : CRF_TARGET;
        /* The XOR control enters directly at JR and retains the original
           unposted target dependency. The other visits use six slots. */
        const uintptr_t source = CRF_ORIGIN + (xor ? 4 * STS_PREFIX : 0);
        crf_run_visit(r, p->origin, r->phase, CRF_SHAM, target + CRF_LANDING, source);
        row->status[1] = *sts_status;
        row->word = sts_dmem[0];
        row->guards[0] = sts_dmem[-1];
        row->guards[1] = sts_dmem[1];
        r->failures = sts_score_visit(row, p->origin);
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
    sts_run(parameter);
    accu_exact(result, STS_PACKET.failures, 0);
}
