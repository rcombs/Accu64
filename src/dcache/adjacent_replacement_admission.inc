/* The first cut block covers prior-read admission, the middle block covers
   the buffered write, and the final block reaches the incoming demand and
   its successor. The compare-to-LW offsets schedule visits only. The host
   analysis derives physical slots from independent strobe observations. */
static void admission_plan(struct admission_row *row, unsigned index, bool reverse)
{
    struct epoch_row *const s = &row->epoch;
    struct row *const r = &s->walk.walk;
    *row = (struct admission_row){0};
    r->pass = reverse;
    r->stride = LINE;
    s->kind = index >= ADMISSION_BLOCK ? ADMISSION_STOPPED : 0;
    const unsigned slot = index % ADMISSION_BLOCK;
    if (slot < ADMISSION_CUTS * ADMISSION_ARMS) {
        const unsigned cut = slot / ADMISSION_ARMS, arm = slot % ADMISSION_ARMS;
        if (arm == 4) {
            s->kind |= EPOCH_MARKER | (cut % 5 == 4 ? EPOCH_HOLDOUT : 0);
            s->walk.delay = 5958 - 2 * ADR_EPOCH_LEAD - 32 + (29 * cut % 67);
            r->length = 1;
            r->state = HIT;
        } else {
            s->walk.delay = cut < 18 ? cut : cut < 36 ? cut + 5 : cut + 11;
            r->length = 79 + arm;
            r->state = arm ? DIRTY : CLEAN;
        }
    } else if (slot < ADMISSION_CUTS * ADMISSION_ARMS + ADMISSION_QUIET) {
        const unsigned i = slot - ADMISSION_CUTS * ADMISSION_ARMS;
        s->walk.delay = -216 + (int)(i % 6);
        r->length = 80 + i / 6;
        r->state = DIRTY;
    } else if (slot < ADMISSION_CUTS * ADMISSION_ARMS + ADMISSION_QUIET + ADMISSION_MASKS) {
        const unsigned i = slot - ADMISSION_CUTS * ADMISSION_ARMS - ADMISSION_QUIET;
        static const uint8_t offsets[] = {1, 12, 28, 39, 47, 62};
        s->kind |= ADMISSION_STATUS;
        s->walk.delay = offsets[i / 2];
        r->length = i % 2 ? 81 : 80;
        r->state = DIRTY;
    } else {
        const unsigned i = slot - ADMISSION_CUTS * ADMISSION_ARMS - ADMISSION_QUIET - ADMISSION_MASKS;
        s->kind |= ADMISSION_SINGLE;
        s->walk.delay = i < 6 ? -216 + (int)i : 5958 - 2 * ADR_EPOCH_LEAD - 21 + 3 * (int)(i - 6);
        r->length = 1;
        r->state = CLEAN;
    }
}

static void measure_admission(bool reverse)
{
    if (4 * (adr_admission_end - adr_image) != ADR_ADMISSION_BYTES || !install_epoch(true)) {
        PACKET.flags |= BAD_SETUP;
        return;
    }
    const uint32_t select[] = {0x10000000u | (uint16_t)(adr_admission - adr_epoch_control - 1), 0};
    const uint32_t log[] = {0x10000000u | (uint16_t)(adr_admission_log - adr_log - 1), 0};
    accu_install_code((void *)(uintptr_t)(ADR_CODE + 4 * (adr_epoch_control - adr_image)),
                      select, sizeof select);
    accu_install_code((void *)(uintptr_t)(ADR_CODE + 4 * (adr_log - adr_image)), log, sizeof log);
    for (unsigned i = 0; i < ADMISSION_CELLS; ++i) {
        struct admission_row row;
        admission_plan(&row, reverse ? ADMISSION_CELLS - 1 - i : i, reverse);
        epoch_visit(&row.epoch, &row);
        const struct epoch_row *const s = &row.epoch;
        const struct row *const r = &s->walk.walk;
        const uint32_t saved = s->kind & ADMISSION_STOPPED ? 0 : 2;
        if (row.control != saved || vi[6] != 525 || vi[7] != 3093 || vi[8] != 0x0c150c15 ||
            vi[9] || vi[10] != EMPTY_WINDOW)
            row.epoch.walk.walk.flags |= BAD_DEVICE;
        if (row.control_edge[0] - r->edge[1] > 32 ||
            row.control_edge[1] - row.control_edge[0] > 32 ||
            r->stamp[2] - row.control_edge[1] > 4096 ||
            row.mask_after[0] - r->synced[1] > 16 ||
            /* The read itself can wait behind the refresh just reached
               by the measured walk. Bound the bracket, not its latency. */
            row.mask_after[2] - row.mask_after[0] > 128 ||
            ((s->kind & ADMISSION_STATUS) &&
             (row.mask_before[0] - row.control_edge[1] > 32 ||
              row.mask_before[2] - row.mask_before[0] > 32)))
            row.epoch.walk.walk.flags |= BAD_EDGE;
        ADMISSION_ROWS[PACKET.complete++] = row;
        PACKET.flags |= r->flags;
        /* The next visit needs a new VI compare even after stopped VI.
           Preserve H_SYNC, LEAP and the empty geometry across the pair. */
        if (saved == 0) {
            vi[0] = 2;
            __asm__ volatile("sync" ::: "memory");
        }
    }
}

static void score_admission(struct accu_result *result)
{
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        struct epoch_row *const s = &ADMISSION_ROWS[i].epoch;
        const struct row *const r = &s->walk.walk;
        if (s->kind & EPOCH_MARKER || (s->walk.delay >= 0 && r->state != CLEAN) ||
            ((s->kind & ADMISSION_SINGLE) && s->walk.delay >= 0))
            continue;
        /* The established quiet recurrence is exact at the known DPC
           opening residue. Leave refresh-crossing slots observational
           until the independent witnesses admit a unique prediction. */
        const unsigned cadence = r->state == DIRTY ? 141 : 75;
        const unsigned quiet = (78 + (r->length - 1) * cadence + r->phase % 3) / 2;
        s->grade = EPOCH_EXACT_QUIET;
        score_row(result, r, (struct range){quiet, quiet});
    }
}
