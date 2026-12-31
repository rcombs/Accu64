/* Extend SIL1's ORI replacement to two SP instruction banks.
   The redirect skips code with a distinct path marker. Its taken
   target and straight continuation have the same word parity. */
enum {
    SIL2_RAM_FORWARD = 0x182, SIL2_RAM_REVERSE, SIL2_DMEM_FORWARD, SIL2_DMEM_REVERSE,
    SIL2_IMEM_FORWARD, SIL2_IMEM_REVERSE,
    SIL2_MAGIC = 0x53494c32,
    SIL2_DISTANCES = 4, SIL2_FIRST_STORE = 6, SIL2_REDIRECT = 10,
    SIL2_TAP = 14, SIL2_OLDER_WORD = 28, SIL2_MIRROR_WORDS = 32,
    SIL2_ROWS = 2 * 2 * SIL_ALIGNMENTS * SIL2_DISTANCES * SIL_TAGS * SIL_MODES * SCR_PHASES,
    SIL2_MARKER = 0x7c8a,
};
enum { SIL2_MARK_PATH, SIL2_MARK_SKIPPED, SIL2_OLD_ALU, SIL2_OLD_STORE, SIL2_COUNT_TAP };

struct sil2_case {
    unsigned distance, slot, direction, mode;
    bool redirect, older;
};
struct sil2_row {
    struct sce_row witness;
    uint32_t ordinal, instruction[3], mirror[3], older_word, tap, footprint_flags;
};
struct sil2_packet {
    uint32_t magic, version, profile, count, expected, stride, flags, saved;
    uint32_t original[3], restored[3], sp[2], dpc[2];
    uint32_t body[SIL_WORDS], mirror[SIL2_MIRROR_WORDS], primer, ledger[3];
    struct sil2_row rows[SIL2_ROWS];
};

#define SIL2_PACKET (*(struct sil2_packet *)ACCU_SCRATCH(probe_packet))
#define SIL2_MIRROR_OFFSET (SIL_MIRROR - SCR_BODY)
static const unsigned sil2_targets[] = {SCR_RAM, SCR_DATA, SCR_INST};
extern const uint32_t sil_follow_ops[];

_Static_assert(sizeof SIL2_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct sil2_row) == 220 && offsetof(struct sil2_packet, rows) == 344 &&
               SIL2_TAP + SIL2_REDIRECT + 4 < SIL_WORDS &&
               SIL2_FIRST_STORE + SIL_ALIGNMENTS - 1 + SIL2_DISTANCES < SIL2_TAP &&
               SIL2_FIRST_STORE + SIL_ALIGNMENTS - 1 + SIL2_DISTANCES + SIL2_REDIRECT + 1 < SIL2_OLDER_WORD &&
               SIL2_MIRROR_OFFSET + SIL2_MIRROR_WORDS * 4 + 4 < SCR_LEDGER - SCR_DMEM,
               "SIL2 packet, complete paths and disjoint store footprints");

static struct sil2_case sil2_describe(unsigned ordinal)
{
    ordinal /= SCR_PHASES;
    const unsigned mode = ordinal % SIL_MODES;
    ordinal /= SIL_MODES;
    const unsigned direction = ordinal % SIL_TAGS;
    ordinal /= SIL_TAGS;
    const unsigned distance = 1 + ordinal % SIL2_DISTANCES;
    ordinal /= SIL2_DISTANCES;
    const unsigned slot = SIL2_FIRST_STORE + ordinal % SIL_ALIGNMENTS;
    ordinal /= SIL_ALIGNMENTS;
    return (struct sil2_case){distance, slot, direction, mode, ordinal / 2, ordinal % 2};
}

static unsigned sil2_tag_slot(struct sil2_case c)
{
    return c.slot + c.distance + (c.redirect ? SIL2_REDIRECT : 0);
}

static uint32_t sil2_replacement(struct sil2_case c)
{
    return sil_ops[SIL_TAG] | sil_tags[c.direction ^ 1u];
}

static void sil2_image(struct sil2_case c, uint32_t image[SIL_WORDS])
{
    const unsigned skip = c.redirect ? SIL2_REDIRECT : 0;
    const unsigned tag = sil2_tag_slot(c);
    const unsigned installed = c.direction ^ (c.mode == SIL_PREINSTALLED);
    const unsigned destination = 4 * tag + (c.mode == SIL_PATCH ? 0 : SIL2_MIRROR_OFFSET);
    memset(image, 0, SCR_BODY_BYTES);
    image[0] = sil_ops[SIL_UPPER];
    image[1] = sil_ops[SIL_IMMEDIATE] | sil_tags[c.direction ^ 1u];
    image[2] = sil_ops[SIL_SENTINEL];
    image[3] = sil_follow_ops[SIL2_MARK_PATH];
    image[c.slot - 2] = c.older ? sil_follow_ops[SIL2_OLD_STORE] | (SIL2_MIRROR_OFFSET + 4 * SIL2_OLDER_WORD) :
                                 sil_follow_ops[SIL2_OLD_ALU];
    if (c.redirect) {
        /* VR4300 User's Manual Ch. 16, BEQ. The offset is relative
           to the delay-slot PC. The delay slot holds our test SW. */
        image[c.slot - 1] = 0x10000000u | (SIL2_REDIRECT + 1);
        image[c.slot + 1] = sil_follow_ops[SIL2_MARK_SKIPPED];
    }
    image[c.slot] = sil_ops[SIL_STORE] | destination;
    image[tag] = sil_ops[SIL_TAG] | sil_tags[installed];
    image[SIL2_TAP + skip] = sil_follow_ops[SIL2_COUNT_TAP];
    for (unsigned i = SIL2_TAP + 1; i <= SIL2_TAP + 4; ++i)
        image[i + skip] = scr_body[i];
}

static uint32_t sil2_mirror_value(struct sil2_case c, unsigned word)
{
    if (c.mode != SIL_PATCH && word == sil2_tag_slot(c))
        return sil2_replacement(c);
    if (c.older && word == SIL2_OLDER_WORD)
        return SCR_PRIME_WORD;
    return sil_mirror_word(word);
}

static void sil2_readback(struct sil2_row *r, struct sil2_case c, uint32_t image[SIL_WORDS])
{
    const uintptr_t entry = scr_targets[r->witness.scr.target];
    volatile const uint32_t *const body = (void *)entry;
    volatile const uint32_t *const mirror = (void *)(entry + SIL2_MIRROR_OFFSET);
    const unsigned tag = sil2_tag_slot(c);
    if (c.mode == SIL_PATCH)
        image[tag] = sil2_replacement(c);
    for (unsigned i = 0; i < SIL_WORDS; ++i) {
        const uint32_t word = body[i];
        if (i >= tag - 1 && i <= tag + 1)
            r->instruction[i + 1 - tag] = word;
        else if (word != image[i])
            r->footprint_flags |= SCR_BAD_CODE;
    }
    for (unsigned i = 0; i < SIL2_MIRROR_WORDS; ++i) {
        const uint32_t word = mirror[i];
        if (i >= tag - 1 && i <= tag + 1)
            r->mirror[i + 1 - tag] = word;
        else if (i == SIL2_OLDER_WORD)
            r->older_word = word;
        else if (word != sil2_mirror_value(c, i))
            r->footprint_flags |= SCR_BAD_WORD;
    }
}

static void sil2_measure(struct sil2_row *r)
{
    struct scr_row *const w = &r->witness.scr;
    const struct sil2_case c = sil2_describe(r->ordinal);
    const uintptr_t entry = scr_targets[w->target];
    volatile uint32_t *const mirror = (void *)(entry + SIL2_MIRROR_OFFSET);
    uint32_t image[SIL_WORDS];
    sil2_image(c, image);
    scr_stage(image, w->target);
    for (unsigned i = 0; i < SIL2_MIRROR_WORDS; ++i)
        mirror[i] = sil_mirror_word(i);
    __asm__ volatile("sync" ::: "memory");
    sce_observe(&r->witness, entry);
    if (w->s.done) {
        r->tap = SCE_LIVE.repeat_late;
        sil2_readback(r, c, image);
    }
}

static void sil2_restore(void)
{
    struct sil2_packet *const p = &SIL2_PACKET;
    if (p->saved) {
        const uintptr_t entry = scr_targets[sil2_targets[(p->profile - SIL2_RAM_FORWARD) / 2]];
        volatile uint32_t *const body = (void *)entry;
        volatile uint32_t *const mirror = (void *)(entry + SIL2_MIRROR_OFFSET);
        if (entry == scr_targets[SCR_RAM]) {
            accu_install_code((void *)SCR_BODY, p->body, sizeof p->body);
        } else {
            for (unsigned i = 0; i < SIL_WORDS; ++i)
                body[i] = p->body[i];
        }
        for (unsigned i = 0; i < SIL2_MIRROR_WORDS; ++i)
            mirror[i] = p->mirror[i];
        *sil_primer = p->primer;
        for (unsigned i = 0; i < 3; ++i)
            scr_ledger[(int)i - 1] = p->ledger[i];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned i = 0; i < SIL_WORDS; ++i)
            if (body[i] != p->body[i])
                p->flags |= SCR_BAD_RESTORE;
        for (unsigned i = 0; i < SIL2_MIRROR_WORDS; ++i)
            if (mirror[i] != p->mirror[i])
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

static uint32_t sil2_data_flags(const struct sil2_row *r)
{
    const struct scr_sample *const s = &r->witness.scr.s;
    const struct sil2_case c = sil2_describe(r->ordinal);
    const unsigned tag = sil2_tag_slot(c);
    uint32_t image[SIL_WORDS];
    sil2_image(c, image);
    if (c.mode == SIL_PATCH)
        image[tag] = sil2_replacement(c);
    uint32_t flags = r->footprint_flags;
    for (unsigned i = 0; i < 3; ++i) {
        if (r->instruction[i] != image[tag + i - 1])
            flags |= SCR_BAD_CODE;
        if (r->mirror[i] != sil2_mirror_value(c, tag + i - 1))
            flags |= SCR_BAD_WORD;
    }
    if (r->older_word != sil2_mirror_value(c, SIL2_OLDER_WORD) || s->early != SCR_SENTINEL ||
        s->marker != SCR_TAG || s->gpr != s->late || r->witness.copy != SIL2_MARKER)
        flags |= SCR_BAD_WORD;
    if (s->gpr != sil_expected_tag(c.mode, c.direction, c.distance))
        flags |= SIL_BAD_TAG;
    return flags;
}

static int sil2_elapsed(const struct sil2_row *r)
{
    const struct scr_row *const w = &r->witness.scr;
    const struct sil2_case c = sil2_describe(r->ordinal);
    const unsigned phase = w->phase % 3;
    if (w->target == SCR_RAM)
        return 645 - phase + (c.older ? 12 : 0);
    /* The SP entry phase uses the SCE1 DMEM/IMEM fetch residues.
       In these streams a local DMEM offer adds three clocks and
       an IMEM offer adds nine. The two paths and three younger
       destinations share the measured total within a bank. */
    static const int dmem[] = {575, 577, 576};
    const int store = w->target == SCR_INST ? 9 : 3;
    return dmem[phase] + (store - 3) + (c.older ? store : 0);
}

static int sil2_tap_clocks(const struct sil2_row *r, int elapsed)
{
    /* Complementary Count halves place the fixed interior tap
       this many CPU clocks before the closing triplet. */
    return elapsed - (r->witness.scr.target == SCR_RAM ? 69 : 63);
}

static void sil2_timing(struct accu_result *result, const struct sil2_row *r)
{
    const struct scr_sample *const s = &r->witness.scr.s;
    const int expected = sil2_elapsed(r);
    const int tap = (sil2_tap_clocks(r, expected) + sce_half(s->open)) / 2;
    sce_exact_clocks(result, r->witness.elapsed, expected);
    sce_exact_clocks(result, sce_close(&r->witness), expected);
    sce_exact_clocks(result, sce_cpu_clocks(r->tap - s->open[2], 0), 2 * tap);
}

static void sil2_capture(struct accu_result *result)
{
    struct sil2_packet *const p = &SIL2_PACKET;
    if (p->count != p->expected || p->original[1] != p->restored[1] ||
        ((p->original[2] ^ p->restored[2]) & SCR_TIMER))
        p->flags |= SCR_BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        for (unsigned i = 0; i < p->count; ++i) {
            struct sil2_row *const r = &p->rows[i];
            if (r->witness.scr.s.done)
                r->witness.scr.flags |= sil2_data_flags(r);
            p->flags |= r->witness.scr.flags;
        }
        accu_exact(result, p->flags, 0);
        for (unsigned i = 0; !p->flags && i < p->count; ++i)
            sil2_timing(result, &p->rows[i]);
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct sil2_packet, rows) + p->count * p->stride);
}

static void sil2_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct sil2_packet *const p = &SIL2_PACKET;
    memset(p, 0, offsetof(struct sil2_packet, rows));
    p->magic = SIL2_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->stride = sizeof p->rows[0];
    p->expected = SIL2_ROWS;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    p->original[0] = C0_COUNT();
    p->original[1] = C0_COMPARE();
    p->original[2] = C0_CAUSE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(sil2_restore);
    accu_after_cleanup(sil2_capture);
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

    const unsigned target = sil2_targets[(profile - SIL2_RAM_FORWARD) / 2];
    const uintptr_t entry = scr_targets[target];
    if (target == SCR_RAM) {
        data_cache_hit_writeback_invalidate((void *)SCR_BODY, sizeof p->body);
        data_cache_hit_writeback_invalidate((void *)SIL_MIRROR, sizeof p->mirror);
    }
    data_cache_hit_writeback_invalidate((void *)SCR_PRIME, sizeof p->primer);
    volatile const uint32_t *const body = (void *)entry;
    volatile const uint32_t *const mirror = (void *)(entry + SIL2_MIRROR_OFFSET);
    for (unsigned i = 0; i < SIL_WORDS; ++i)
        p->body[i] = body[i];
    for (unsigned i = 0; i < SIL2_MIRROR_WORDS; ++i)
        p->mirror[i] = mirror[i];
    p->primer = *sil_primer;
    for (unsigned i = 0; i < 3; ++i)
        p->ledger[i] = scr_ledger[(int)i - 1];
    p->saved = true;

    sce_caller(0, SCR_PRIME | 0x20000000u);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned ordinal = profile & 1 ? p->expected - 1 - i : i;
        struct sil2_row *const r = &p->rows[p->count++];
        *r = (struct sil2_row){.ordinal = ordinal};
        r->witness.scr.target = target;
        r->witness.scr.phase = ordinal % SCR_PHASES;
        sil2_measure(r);
    }
    p->sp[1] = *sp_status;
    p->dpc[1] = dpc[DPC_STATUS];
    if (p->sp[0] != p->sp[1] || p->dpc[0] != p->dpc[1] || vi[0] || accu_refresh_devices_busy())
        p->flags |= SCR_BAD_SETUP;
}
