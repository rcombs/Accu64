/* Offsets are CPU issue slots from START in the existing long-gap
 * cached body. END is slot 1 and the first RI load stays at its old PC. */
enum {
    DRO_ORDER_MAGIC = 0x44524f34, /* DRO4 */
    DRO_ORDER_GAP = 32,
    DRO_ORDER_BANK_WORD = RFC_WORD_PHYS - 0x100000 + DRO_STORE_OFFSET,
    DRO_ORDER_DEVICE_WORD = RFC_WORD_PHYS + 0x400000 + DRO_STORE_OFFSET,
};
enum { DRO_ORDER_SHAM, DRO_ORDER_SAME, DRO_ORDER_ALT, DRO_ORDER_BANK, DRO_ORDER_DEVICE };
static const struct dro_order_arm {
    uint8_t placement, edit, freeze;
} dro_order_arms[] = {
    {DRO_ORDER_SHAM, 2, 3}, {DRO_ORDER_SAME, 2, 3}, {DRO_ORDER_ALT, 2, 3},
    {DRO_ORDER_BANK, 2, 3}, {DRO_ORDER_DEVICE, 2, 3},
    {DRO_ORDER_SAME, 4, 3}, {DRO_ORDER_SAME, 6, 3},
    {DRO_ORDER_SHAM, 2, 5}, {DRO_ORDER_SAME, 2, 5}, {DRO_ORDER_SAME, 4, 5},
};
static const uint32_t dro_order_addresses[] = {
    RFC_WORD_PHYS + DRO_STORE_OFFSET, RFC_WORD_PHYS + DRO_STORE_OFFSET, RFC_WORD_PHYS + DRO_ALT_OFFSET,
    DRO_ORDER_BANK_WORD, DRO_ORDER_DEVICE_WORD,
};
static const uint32_t dro_order_route[] = {DRO_NO_EDIT, 0, DRO_ALT_EDIT, DRO_REMOTE_EDIT, DRO_REMOTE_EDIT};
enum { DRO_ORDER_ARMS = sizeof dro_order_arms / sizeof *dro_order_arms,
       DRO_ORDER_PASS = 2 * 2 * 2 * DRO_ORDER_ARMS, DRO_ORDER_ROWS = 2 * DRO_ORDER_PASS };

struct dro_order_prime {
    uint32_t open, command, edit, close;
};
struct dro_order_live {
    struct work body;
    struct dro_order_prime prime;
};
struct dro_order_row {
    struct dro_iso_row iso;
    struct dro_order_prime prime;
    uint32_t arm, edit_pc, freeze_pc, address;
    uint32_t bank_before[3], bank_after[3], device_before[3], device_after[3];
};
struct dro_order_report {
    uint32_t magic, version, count, expected, stride, flags;
    uint32_t command, code, start_pc, read_pc, scratch, alternate, bank, device, gap;
    struct dro_order_row row[];
};
#define DRO_ORDER_REPORT (*(struct dro_order_report *)ACCU_SCRATCH(probe_packet))
#define DRO_ORDER_LIVE (*(struct dro_order_live *)ACCU_SCRATCH(dcr_work))

_Static_assert(offsetof(struct dro_order_live, prime) == DRO_ORDER_PRIME_OPEN &&
               offsetof(struct dro_order_live, prime.close) == DRO_ORDER_PRIME_CLOSE &&
               sizeof(struct dro_order_live) <= ACCU_dcr_work_BYTES &&
               sizeof(struct dro_order_row) == 420 && sizeof(struct dro_order_report) == 60 &&
               sizeof(struct dro_order_report) + DRO_ORDER_ROWS * sizeof(struct dro_order_row) <= ACCU_probe_packet_BYTES,
               "DRO4 uses the fixed work line and reserved packet");
_Static_assert((ACCU_ORIGINAL_OPAQUE_BASE & 0x1fffffffu) <= DRO_ORDER_BANK_WORD - 16 &&
               DRO_ORDER_BANK_WORD + 16 <= (ACCU_ORIGINAL_OPAQUE_BASE & 0x1fffffffu) + ACCU_ORIGINAL_OPAQUE_BYTES &&
               DRO_ORDER_DEVICE_WORD - 16 >= ACCU_EXPANSION_BASE &&
               DRO_ORDER_DEVICE_WORD + 16 <= ACCU_EXPANSION_FIXTURE_END,
               "Other-bank and other-device guards fit the existing reserved arenas");

extern const uint32_t dro_order_base[], dro_order_prime[], dro_order_bank_age[], dro_order_cpu_end[];
extern const uint32_t dro_warm_limit[], dro_order_irq_wait[];

static volatile uint32_t *dro_order_word(uint32_t physical)
{
    return (void *)(uintptr_t)(0xa0000000u | physical);
}

static void dro_order_seed(uint32_t physical, uint32_t before[3])
{
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | (physical - 16)), 32);
    volatile uint32_t *const data = dro_order_word(physical);
    data[-1] = GUARD;
    data[0] = 0;
    data[1] = ~GUARD;
    sync_bus();
    for (unsigned i = 0; i < 3; ++i)
        before[i] = (data - 1)[i];
}

static bool dro_order_backing(uint32_t physical, const uint32_t before[3], uint32_t after[3], uint32_t value)
{
    const volatile uint32_t *const data = dro_order_word(physical) - 1;
    for (unsigned i = 0; i < 3; ++i)
        after[i] = data[i];
    return before[0] == GUARD && before[1] == 0 && before[2] == ~GUARD &&
           after[0] == GUARD && after[1] == value && after[2] == ~GUARD;
}

static void dro_order_install(struct dro_order_row *r, size_t bytes)
{
    const struct dro_order_arm *const arm = &dro_order_arms[r->arm];
    uint32_t image[RFC_CODE_BYTES / 4];
    dro_image(image, r->iso.cpu.trial.route, DRO_ORDER_GAP, bytes);
    uint32_t *const start = image + (rfc_start - rfc_cpu) - DRO_ORDER_GAP;
    const uint32_t store = *rfc_rewrite & 0xffff0000u;
    start[2] = 0;
    start[3] = 0;
    if (arm->placement != DRO_ORDER_SHAM)
        start[arm->edit] = store;
    start[arm->freeze] = *rfc_freeze;

    const uint32_t address = 0xa0000000u | r->address;
    uint32_t *const base = image + (dro_order_base - rfc_cpu);
    base[0] = (base[0] & 0xffff0000u) | (address >> 16);
    base[1] = (base[1] & 0xffff0000u) | (address & 0xffff);
    image[dro_warm_limit - rfc_cpu] += 4 * (dro_order_cpu_end - rfc_cpu_end);
    image[dro_order_bank_age - rfc_cpu] = image[rfc_bank_age - rfc_cpu];
    image[rfc_bank_age - rfc_cpu] = dipub_branch(rfc_bank_age, dro_order_prime);
    /* Preserve the 512-Count minimum. Give the poll extra time after
       both scouts captured a closing stamp at 511 Count. */
    image[dro_order_irq_wait - rfc_cpu] += 2;
    accu_install_code((void *)(uintptr_t)RFC_CODE, image, bytes);
    r->edit_pc = RFC_CODE + 4 * (start - image + arm->edit);
    r->freeze_pc = RFC_CODE + 4 * (start - image + arm->freeze);
}

static unsigned dro_order_visit(struct dro_order_row *r, size_t bytes)
{
    if (!dro_iso_prepare(&r->iso))
        return BAD_SETUP;
    dro_order_seed(DRO_ORDER_BANK_WORD, r->bank_before);
    dro_order_seed(DRO_ORDER_DEVICE_WORD, r->device_before);
    dro_order_install(r, bytes);
    struct row *const q = &r->iso.cpu.trial;
    const unsigned phase = (q->phase + DRO_ORDER_GAP) % PHASES;
    DRO_ORDER_LIVE.prime = (struct dro_order_prime){0};
    if (!dro_iso_open(&r->iso) || !measure(q, DRO_NOP_DATA, phase))
        return BAD_SETUP;
    r->prime = DRO_ORDER_LIVE.prime;
    unsigned flags = dro_iso_finish(&r->iso, phase);
    const bool bank = dro_order_backing(DRO_ORDER_BANK_WORD, r->bank_before, r->bank_after,
        r->address == DRO_ORDER_BANK_WORD ? DRO_NOP_DATA : 0);
    const bool device = dro_order_backing(DRO_ORDER_DEVICE_WORD, r->device_before, r->device_after,
        r->address == DRO_ORDER_DEVICE_WORD ? DRO_NOP_DATA : 0);
    if (!bank || !device || r->prime.command || r->prime.edit)
        flags |= BAD_SOURCE;
    if (r->prime.open - q->w.anchor[1] >= RFC_BANK_AGE ||
        r->prime.close - q->w.anchor[1] >= RFC_BANK_AGE + DRO_ORDER_GAP / 2 ||
        r->prime.close - r->prime.open >= RFC_BANK_AGE ||
        q->w.stamp[0] - r->prime.close >= RFC_BANK_WAIT)
        flags |= BAD_CLOCK;
    return flags;
}

static void dro_order_score(struct accu_result *result, const struct dro_order_report *p)
{
    static const struct { int low, high; } bounds[DRO_ORDER_ARMS] = {
        {0, 0}, {5, 12}, {15, 15}, {8, 8}, {8, 8}, {3, 3}, {3, 3}, {0, 0}, {8, 8}, {5, 12},
    };
    for (unsigned i = 0; i < p->count; ++i) {
        const struct dro_order_row *const r = &p->row[i];
        const struct row *const q = &r->iso.cpu.trial;
        if (q->route & DRO_EMPTY)
            continue;
        const struct work *const empty = &p->row[q->pass ? i - 1 : i + 1].iso.cpu.trial.w;
        const int elapsed = (int)(q->w.early.current_close - q->w.stamp[3]);
        const int control = (int)(empty->early.current_close - empty->stamp[3]);
        accu_timing_check(result, elapsed - control, bounds[r->arm].low, bounds[r->arm].high);
    }
}

static void dro_ordered_write_bank(struct accu_result *result)
{
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct dro_order_report *const p = &DRO_ORDER_REPORT;
    *p = (struct dro_order_report){.magic = DRO_ORDER_MAGIC, .version = 1, .expected = DRO_ORDER_ROWS,
        .stride = sizeof(struct dro_order_row), .command = RFC_WORD_PHYS, .code = RFC_CODE,
        .start_pc = RFC_CODE + 4 * (rfc_start - rfc_cpu - DRO_ORDER_GAP),
        .read_pc = RFC_CODE + 4 * (rfc_current - rfc_cpu) + 4,
        .scratch = RFC_WORD_PHYS + DRO_STORE_OFFSET, .alternate = RFC_WORD_PHYS + DRO_ALT_OFFSET,
        .bank = DRO_ORDER_BANK_WORD, .device = DRO_ORDER_DEVICE_WORD, .gap = DRO_ORDER_GAP};
    const size_t bytes = 4 * (dro_order_cpu_end - rfc_cpu);
    if (!accu_expansion_workspace(DRO_ORDER_DEVICE_WORD - 16, 32) ||
        !accu_probe_quiet_ntsc_video() || bytes > RFC_CODE_BYTES) {
        p->flags = BAD_SETUP;
        goto publish;
    }
    for (unsigned i = 0; i < DRO_ORDER_ROWS; ++i) {
        const bool reverse = i >= DRO_ORDER_PASS;
        const unsigned cell = reverse ? DRO_ORDER_ROWS - 1 - i : i;
        const unsigned arm = cell / 2 % DRO_ORDER_ARMS;
        const unsigned cohort = cell / (2 * DRO_ORDER_ARMS);
        const unsigned placement = dro_order_arms[arm].placement;
        const unsigned route = DRO_RI | DRO_DISJOINT | DRO_SAFE_NOP | dro_order_route[placement] |
                               (cell & 1 ? DRO_EMPTY : 0) | (cohort & 1 ? DRO_PRE_FROZEN : 0);
        struct dro_order_row *const r = &p->row[p->count++];
        *r = (struct dro_order_row){.iso = {.cpu = {.gap = DRO_ORDER_GAP,
                 .trial = {.pass = reverse, .phase = 0, .bank = cohort / 2, .route = route}}},
             .arm = arm, .address = dro_order_addresses[placement]};
        r->iso.cpu.trial.flags = dro_order_visit(r, bytes);
        p->flags |= r->iso.cpu.trial.flags;
        if (p->flags & (BAD_SETUP | BAD_DRAIN))
            break;
    }
publish:
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dro_order_score(result, p);
    accu_probe_capture(DRO_ID, p, sizeof(*p) + p->count * sizeof(struct dro_order_row));
}
