enum {
    MI_TIMING_MAGIC = 0x4d495431, /* MIT1 */
    MI_TRAIN_ID = 4078, MI_CACHED_ID = 4079, MI_SP_ID = 4080, MI_UNCACHED_ID = 4081, MI_REFILL_ID = 4082,
    MI_TIMING_PARTS = 3,
};

struct mi_timing_part {
    uint32_t bytes;
    struct accu_result result;
};
struct mi_timing_report {
    uint32_t magic, version, id, count, flags, active_mi, restored_mi;
    struct mi_timing_part parts[MI_TIMING_PARTS];
    unsigned char payload[];
};

_Static_assert(sizeof(struct mi_timing_report) == 88, "MIT1 wire layout");
_Static_assert(sizeof(struct report) + sizeof(struct mi_timing_report) +
               sizeof(struct mst_report) + MST_COMPACT_ROWS * sizeof(struct mst_row) +
               sizeof(struct mwd_report) + MWD_COMPACT_ROWS * sizeof(struct mwd_row) <= ACCU_probe_packet_BYTES,
               "MI train and drain packets fit in scratch");
_Static_assert(sizeof(struct report) + sizeof(struct mi_timing_report) +
               2 * sizeof(struct mop_report) + (28 + 112) * sizeof(struct mop_row) +
               sizeof(struct mfd_report) + 144 * sizeof(struct mfd_row) <= ACCU_probe_packet_BYTES,
               "MI instruction supply packets fit in scratch");

static unsigned mi_score_part(void *raw)
{
    switch (*(const uint32_t *)raw) {
    case MST_MAGIC: {
        struct mst_report *p = raw;
        if (!p->flags)
            mst_score(p);
        return p->flags;
    }
    case MWD_MAGIC: {
        struct mwd_report *p = raw;
        if (!p->flags)
            mwd_score(p);
        return p->flags;
    }
    case MOP_MAGIC: {
        struct mop_report *p = raw;
        if (!p->flags)
            mop_score(p);
        return p->flags;
    }
    case MFD_MAGIC: {
        struct mfd_report *p = raw;
        if (!p->flags)
            mfd_score(p);
        return p->flags;
    }
    }
    return BAD_SETUP;
}

static void mi_score_packet(struct accu_result *result, struct mi_timing_report *p)
{
    unsigned char *raw = p->payload;
    for (unsigned i = 0; i < p->count; ++i) {
        struct mi_timing_part *const part = &p->parts[i];
        const struct accu_result previous = accu_timing_checkpoint();
        accu_timing_restore((struct accu_result){0});
        const unsigned flags = mi_score_part(raw);
        accu_exact_scored(&part->result, flags, BAD_TIMING);
        accu_timing_finish(&part->result);
        const struct accu_result timing = accu_timing_checkpoint();
        accu_timing_restore(previous);
        if (accu_has_timing(&timing))
            accu_timing_in_range((int32_t)timing.value, (int32_t)timing.lower, (int32_t)timing.upper);
        p->flags |= flags;
        raw += part->bytes;
    }
    accu_exact_scored(result, p->flags, BAD_TIMING);
}

static void mi_keep_part(struct mi_timing_report *p, size_t *bytes, size_t part_bytes)
{
    p->parts[p->count++].bytes = part_bytes;
    *bytes += part_bytes;
}

enum mi_timing_group { MI_TRAIN, MI_CACHED, MI_SP, MI_UNCACHED, MI_REFILL };

static void mi_capture_timing(struct mi_timing_report *p, size_t *bytes, enum mi_timing_group group)
{
    const uint32_t active_mi = p->active_mi;
    unsigned char *const base = (void *)p;
    if (group == MI_TRAIN) {
        struct mst_report *const train = (void *)(base + *bytes);
        mst_sweep(train, MST_COMPACT, active_mi);
        mi_keep_part(p, bytes, mst_bytes(train));
        if (train->flags)
            return;
        struct mwd_report *const drain = (void *)(base + *bytes);
        mwd_sweep(drain, MWD_COMPACT, active_mi);
        mi_keep_part(p, bytes, mwd_bytes(drain));
        return;
    }

    if (group == MI_CACHED || group == MI_SP) {
        const unsigned issuers = group == MI_CACHED ? MFD_CACHED : MFD_DMEM | MOP_BIT(MOP_IMEM);
        struct mop_report *const operand = (void *)(base + *bytes);
        mop_sweep_issuers(operand, 0, active_mi, issuers);
        mi_keep_part(p, bytes, mop_bytes(operand));
        if (operand->flags)
            return;
        struct mop_report *const consumer = (void *)(base + *bytes);
        mop_sweep_issuers(consumer, MOP_USER_COMPACT, active_mi, issuers);
        mi_keep_part(p, bytes, mop_bytes(consumer));
        if (consumer->flags)
            return;
    }
    struct mfd_report *const demand = (void *)(base + *bytes);
    if (group == MI_REFILL) {
        mfd_measure(demand, MFD_COMPACT, active_mi, mfd_refills, sizeof mfd_refills / sizeof *mfd_refills);
    } else {
        const unsigned issuer = group == MI_CACHED ? MOP_CACHED : group == MI_SP ? MOP_DMEM : MOP_UNCACHED;
        const struct mfd_block supply = {
            {MOP_BIT(issuer), 7, 3, MOP_MASK_CONTROL, 3, MFD_CONSUMERS, MOP_USER_CUTS}, MFD_NORMAL, false,
        };
        mfd_measure(demand, MFD_COMPACT, active_mi, &supply, 1);
    }
    mi_keep_part(p, bytes, mfd_bytes(demand));
}

static void mi_timing_row(struct accu_result *result, unsigned id, enum mi_timing_group group)
{
    volatile struct report *const fixture = mode_begin(result, 0, true);
    if (!fixture)
        return;
    struct mi_timing_report *const p = (void *)(fixture + 1);
    *p = (struct mi_timing_report){.magic = MI_TIMING_MAGIC, .version = 1, .id = id, .active_mi = fixture->active_mi};
    size_t bytes = sizeof *p;
    if (!fixture->flags) {
        mi_capture_timing(p, &bytes, group);
        mode_check_installed(fixture);
    }
    mode_end(fixture, p->count != 0);
    p->restored_mi = fixture->restored_mi;
    p->flags = fixture->flags;
    mi_score_packet(result, p);
    accu_probe_capture(id, p, bytes);
}

static void mi_train_timing(struct accu_result *result) { mi_timing_row(result, MI_TRAIN_ID, MI_TRAIN); }
static void mi_cached_timing(struct accu_result *result) { mi_timing_row(result, MI_CACHED_ID, MI_CACHED); }
static void mi_sp_timing(struct accu_result *result) { mi_timing_row(result, MI_SP_ID, MI_SP); }
static void mi_uncached_timing(struct accu_result *result) { mi_timing_row(result, MI_UNCACHED_ID, MI_UNCACHED); }
static void mi_refill_timing(struct accu_result *result) { mi_timing_row(result, MI_REFILL_ID, MI_REFILL); }
