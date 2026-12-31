/* Change an ordinary later ORI's immediate from the same uncached
   instruction stream. The JALR, JR and both delay slots are fixed. */
enum {
    SIL_FORWARD = 0x180, SIL_REVERSE,
    SIL_MAGIC = 0x53494c31,
    SIL_PATCH = 0, SIL_DISJOINT, SIL_PREINSTALLED, SIL_MODES,
    SIL_UPPER = 0, SIL_IMMEDIATE, SIL_SENTINEL, SIL_STORE, SIL_TAG,
    SIL_DISTANCES = 5, SIL_ALIGNMENTS = 2, SIL_TAGS = 2,
    SIL_FIRST_STORE = 4, SIL_WORDS = SCR_BODY_BYTES / sizeof(uint32_t),
    SIL_MIRROR = SCR_BODY + 0x180, SIL_MIRROR_WORDS = 16,
    SIL_ROWS = SIL_DISTANCES * SIL_ALIGNMENTS * SIL_TAGS * SIL_MODES * SCR_PHASES,
    SIL_BAD_TAG = 0x20000,
};

struct sil_row {
    struct sce_row witness;
    uint32_t mode, direction, slot, distance;
    uint32_t instruction[SIL_WORDS], mirror[SIL_MIRROR_WORDS];
};

struct sil_packet {
    uint32_t magic, version, profile, count, expected, stride, flags, saved;
    uint32_t original[3], restored[3], sp[2], dpc[2];
    uint32_t body[SIL_WORDS], mirror[SIL_MIRROR_WORDS], primer, ledger[3];
    struct sil_row rows[SIL_ROWS];
};

#define SIL_PACKET (*(struct sil_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof SIL_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               ((SIL_MIRROR ^ SCR_BODY) & ~0x7ffu) == 0 &&
               SIL_MIRROR >= SCR_PRIME + 16 &&
               SIL_MIRROR + 4 * SIL_MIRROR_WORDS <= ACCU_SCRATCH_BASE + ACCU_sce_live_OFFSET &&
               SIL_FIRST_STORE + SIL_ALIGNMENTS - 1 + SIL_DISTANCES < SCR_MAX_GAP + 7 &&
               sizeof(struct sil_row) == 388 && offsetof(struct sil_packet, rows) == 280,
               "SIL1 wire layout and disjoint same-row store targets");

extern const uint32_t sil_ops[];
static const uint16_t sil_tags[SIL_TAGS] = {0x39b5, 0xc64a};
static volatile uint32_t *const sil_body = (void *)(SCR_BODY | 0x20000000u);
static volatile uint32_t *const sil_mirror = (void *)(SIL_MIRROR | 0x20000000u);
static volatile uint32_t *const sil_primer = (void *)(SCR_PRIME | 0x20000000u);

static uint32_t sil_mirror_word(unsigned slot)
{
    return 0x46bf7a00u ^ (0x9d3bu * slot);
}

static void sil_coordinates(struct sil_row *r, unsigned ordinal)
{
    struct scr_row *const w = &r->witness.scr;
    w->phase = ordinal % SCR_PHASES;
    ordinal /= SCR_PHASES;
    r->mode = ordinal % SIL_MODES;
    ordinal /= SIL_MODES;
    r->direction = ordinal % SIL_TAGS;
    ordinal /= SIL_TAGS;
    r->distance = 1 + ordinal % SIL_DISTANCES;
    r->slot = SIL_FIRST_STORE + ordinal / SIL_DISTANCES;
    w->target = SCR_RAM;
}

static void sil_image(const struct sil_row *r, uint32_t image[SIL_WORDS])
{
    const unsigned tag = r->slot + r->distance;
    const unsigned installed = r->direction ^ (r->mode == SIL_PREINSTALLED);
    const unsigned destination = 4 * tag + (r->mode == SIL_PATCH ? 0 : SIL_MIRROR - SCR_BODY);
    memcpy(image, scr_body, SCR_BODY_BYTES);
    image[0] = sil_ops[SIL_UPPER];
    image[1] = sil_ops[SIL_IMMEDIATE] | sil_tags[r->direction ^ 1u];
    image[2] = sil_ops[SIL_SENTINEL];
    image[r->slot] = sil_ops[SIL_STORE] | destination;
    image[tag] = sil_ops[SIL_TAG] | sil_tags[installed];
}

static void sil_measure(struct sil_row *r)
{
    struct scr_row *const w = &r->witness.scr;
    uint32_t image[SIL_WORDS];
    sil_image(r, image);
    scr_stage(image, SCR_RAM);
    for (unsigned i = 0; i < SIL_MIRROR_WORDS; ++i)
        sil_mirror[i] = sil_mirror_word(i);
    __asm__ volatile("sync" ::: "memory");
    sce_observe(&r->witness, scr_targets[SCR_RAM]);
    if (!w->s.done)
        return;
    if (w->s.early != SCR_SENTINEL || w->s.marker != SCR_TAG || w->s.gpr != w->s.late)
        w->flags |= SCR_BAD_WORD;
    for (unsigned i = 0; i < SIL_WORDS; ++i)
        r->instruction[i] = sil_body[i];
    for (unsigned i = 0; i < SIL_MIRROR_WORDS; ++i)
        r->mirror[i] = sil_mirror[i];
}

static void sil_restore(void)
{
    struct sil_packet *const p = &SIL_PACKET;
    if (p->saved) {
        accu_install_code((void *)SCR_BODY, p->body, sizeof p->body);
        for (unsigned i = 0; i < SIL_MIRROR_WORDS; ++i)
            sil_mirror[i] = p->mirror[i];
        *sil_primer = p->primer;
        for (unsigned i = 0; i < 3; ++i)
            scr_ledger[(int)i - 1] = p->ledger[i];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned i = 0; i < SIL_WORDS; ++i)
            if (sil_body[i] != p->body[i])
                p->flags |= SCR_BAD_RESTORE;
        for (unsigned i = 0; i < SIL_MIRROR_WORDS; ++i)
            if (sil_mirror[i] != p->mirror[i])
                p->flags |= SCR_BAD_RESTORE;
        for (unsigned i = 0; i < 3; ++i)
            if (scr_ledger[(int)i - 1] != p->ledger[i])
                p->flags |= SCR_BAD_RESTORE;
        if (*sil_primer != p->primer)
            p->flags |= SCR_BAD_RESTORE;
    }
    accu_probe_restore_rdp_sp_video();
    sce_restore_count(p->original, p->restored);
}

static uint32_t sil_expected_tag(unsigned mode, unsigned direction, unsigned distance)
{
    /* The first two sequential words retain their old immediate in
       the patch arm, including when the next word starts a new pair. */
    const bool replacement = mode == SIL_PREINSTALLED || (mode == SIL_PATCH && distance > 2);
    return sil_tags[direction ^ replacement];
}

static uint32_t sil_tag_flags(const struct sil_row *r)
{
    return r->witness.scr.s.gpr == sil_expected_tag(r->mode, r->direction, r->distance) ? 0 : SIL_BAD_TAG;
}

static uint32_t sil_readback_flags(const struct sil_row *r)
{
    const unsigned tag = r->slot + r->distance;
    const uint32_t replacement = sil_ops[SIL_TAG] | sil_tags[r->direction ^ 1u];
    uint32_t image[SIL_WORDS], flags = 0;
    sil_image(r, image);
    if (r->mode == SIL_PATCH)
        image[tag] = replacement;
    for (unsigned i = 0; i < SIL_WORDS; ++i)
        if (r->instruction[i] != image[i])
            flags |= SCR_BAD_CODE;
    for (unsigned i = 0; i < SIL_MIRROR_WORDS; ++i)
        if (r->mirror[i] != (r->mode != SIL_PATCH && i == tag ? replacement : sil_mirror_word(i)))
            flags |= SCR_BAD_WORD;
    return flags;
}

static void sil_grade(struct accu_result *result, struct sil_packet *p)
{
    if (p->count != p->expected || p->original[1] != p->restored[1] ||
        ((p->original[2] ^ p->restored[2]) & SCR_TIMER))
        p->flags |= SCR_BAD_RESTORE;
    for (unsigned i = 0; i < p->count; ++i) {
        struct sil_row *const r = &p->rows[i];
        if (r->witness.scr.s.done)
            r->witness.scr.flags |= sil_tag_flags(r) | sil_readback_flags(r);
        p->flags |= r->witness.scr.flags;
    }
    accu_exact(result, p->flags, 0);
    for (unsigned i = 0; !p->flags && i < p->count; ++i) {
        const struct sce_row *const r = &p->rows[i].witness;
        const int elapsed = 645 - r->scr.phase % 3;
        sce_exact_clocks(result, r->elapsed, elapsed);
        sce_exact_clocks(result, sce_close(r), elapsed);
    }
}

static void sil_capture(struct accu_result *result)
{
    struct sil_packet *const p = &SIL_PACKET;
    if (result->kind != ACCU_FAULT)
        sil_grade(result, p);
    accu_probe_capture(PROBE_ID, p, offsetof(struct sil_packet, rows) + p->count * p->stride);
}

static void sil_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct sil_packet *const p = &SIL_PACKET;
    memset(p, 0, offsetof(struct sil_packet, rows));
    p->magic = SIL_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof p->rows[0];
    p->expected = SIL_ROWS;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    p->original[0] = C0_COUNT();
    p->original[1] = C0_COMPARE();
    p->original[2] = C0_CAUSE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(sil_restore);
    accu_after_cleanup(sil_capture);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    p->sp[0] = *sp_status;
    p->dpc[0] = dpc[DPC_STATUS];
    if ((p->sp[0] & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED || vi[0]) {
        p->flags = SCR_BAD_SETUP;
        return;
    }

    data_cache_hit_writeback_invalidate((void *)SCR_BODY, sizeof p->body);
    data_cache_hit_writeback_invalidate((void *)SIL_MIRROR, sizeof p->mirror);
    data_cache_hit_writeback_invalidate((void *)SCR_PRIME, sizeof p->primer);
    for (unsigned i = 0; i < SIL_WORDS; ++i)
        p->body[i] = sil_body[i];
    for (unsigned i = 0; i < SIL_MIRROR_WORDS; ++i)
        p->mirror[i] = sil_mirror[i];
    p->primer = *sil_primer;
    for (unsigned i = 0; i < 3; ++i)
        p->ledger[i] = scr_ledger[(int)i - 1];
    p->saved = true;

    sce_caller(0, SCR_PRIME | 0x20000000u);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned ordinal = profile == SIL_REVERSE ? p->expected - 1 - i : i;
        struct sil_row *const r = &p->rows[p->count++];
        *r = (struct sil_row){0};
        sil_coordinates(r, ordinal);
        sil_measure(r);
        p->flags |= r->witness.scr.flags;
    }
    p->sp[1] = *sp_status;
    p->dpc[1] = dpc[DPC_STATUS];
    if (p->sp[0] != p->sp[1] || p->dpc[0] != p->dpc[1] || vi[0] || accu_refresh_devices_busy())
        p->flags |= SCR_BAD_SETUP;
}
