enum { DISTANCE_PHASES = 6, DISTANCE_ARMS = 4, DISTANCE_ORDERS = 2 };
enum { DISTANCE_BAD_PHASE = 0x100, DISTANCE_BAD_RI = 0x200, DISTANCE_BAD_MATCH = 0x400 };
enum { DISTANCE_BANK = 0x10000, DISTANCE_REFRESH = 0x20000 };
enum { DISTANCE_MAX_AGE = 288, DISTANCE_QUIET_CLOCKS = 5300 };
static const uint16_t distance_lengths[] = {
    1, 2, 3, 4, 10, 12, 13, 14, 15, 16, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 32, 64, 256,
};
enum {
    DISTANCE_LENGTHS = sizeof distance_lengths / sizeof *distance_lengths,
    DISTANCE_VISITS = DISTANCE_LENGTHS * DISTANCE_PHASES * DISTANCE_ARMS,
    DISTANCE_ROWS = DISTANCE_ORDERS * DISTANCE_VISITS,
};

struct reuse_distance_row {
    uint32_t order, length, phase, dirty, arm, flags, cycles, address[4];
    int32_t delta;
    struct reuse_distance_sample sample;
    uint32_t expected_cycles;
};
struct reuse_distance_packet {
    uint32_t magic, version, id, stride, expected, count, flags, origin, h_sync, leap, worker[2];
    struct reuse_distance_row rows[DISTANCE_ROWS];
};
#define REUSE_DISTANCE_PACKET (*(struct reuse_distance_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof REUSE_DISTANCE_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct reuse_distance_packet, rows) == 48 &&
               sizeof(struct reuse_distance_row) == 140, "Reuse distance capture");

static void capture_distance(struct accu_result *result)
{
    (void)result;
    const struct reuse_distance_packet *p = &REUSE_DISTANCE_PACKET;
    accu_probe_capture(p->id, p, offsetof(struct reuse_distance_packet, rows) + p->count * sizeof p->rows[0]);
}

static void reuse_distance_inspect(volatile struct reuse_distance_row *r, uint32_t origin)
{
    const volatile struct reuse_distance_sample *const s = &r->sample;
    const volatile uint32_t *const stamp = s->base.counts;
    uint32_t clocks;
    /* Three/five clocks at open and three/three at close resolve the
       free-running half-rate Count (VR4300 UM §6.3.3). */
    if (!accu_count_phase_cycles(stamp, &clocks) ||
        2 * ((stamp[2] - origin) % 3) + (stamp[1] - stamp[0] - 1) != r->phase)
        r->flags |= DISTANCE_BAD_PHASE;
    else
        r->cycles = clocks;
    if ((s->ri_before & (DISTANCE_BANK | DISTANCE_REFRESH)) != (DISTANCE_BANK | DISTANCE_REFRESH) ||
        ((s->ri_before ^ s->base.ri) & ~DISTANCE_BANK) || s->ri_end - stamp[5] > 128 ||
        stamp[2] - s->base.ring.edge_lo > DISTANCE_MAX_AGE)
        r->flags |= DISTANCE_BAD_RI;
}

static int32_t reuse_distance_quiet(struct reuse_arm arm, bool dirty, int32_t length, unsigned phase)
{
    const unsigned residue = phase % 3;
    const bool far = arm.geometry == FAR;
    if (arm.shift && length > 1) {
        const int32_t shifted_tail[] = {1, 0, 2};
        return 253 + 6 * dirty + 15 * far + shifted_tail[residue] + 96 * (length - 2);
    }
    if (!dirty)
        return (165 + 15 * far) * length - 6 + (residue == 0);
    if (arm.shift)
        return 163 + 15 * far + (residue != 1);
    const int32_t first = far ? 201 + (residue == 0) : 193 + (residue != 1);
    return first + 231 * (length - 1);
}

static void reuse_distance_score(struct accu_result *result, volatile struct reuse_distance_packet *p,
                                 const struct reuse_arm arms[2])
{
    accu_exact(result, 0, 0);
    for (unsigned i = 0; i < p->count; i += DISTANCE_ARMS) {
        const bool reverse = p->rows[i].order != 0;
        volatile struct reuse_distance_row *const group = &p->rows[i];
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned j = 0; j < DISTANCE_ARMS; ++j) {
            const volatile struct reuse_distance_sample *const s = &group[j].sample;
            const uint32_t youngest = s->base.ring.start - s->base.ring.edge_hi;
            const uint32_t oldest = s->base.ring.start - s->base.ring.edge_lo;
            if (youngest > lo)
                lo = youngest;
            if (oldest < hi)
                hi = oldest;
            /* Even at the oldest admitted opening the quiet schedules
               finish by +2938 Count, ahead of the next NTSC BANK edge.
               Refresh-crossing clocks depend on where the burst meets
               the edge within the observed RI bracket. */
            const int32_t expected = reuse_distance_quiet(arms[group[j].arm], group[j].dirty,
                                                          group[j].length, group[j].phase);
            if (expected <= DISTANCE_QUIET_CLOCKS) {
                group[j].expected_cycles = expected;
                accu_timing_check(result, group[j].cycles, expected, expected);
            }
        }
        if (lo > hi) {
            group[0].flags |= DISTANCE_BAD_MATCH;
            p->flags |= DISTANCE_BAD_MATCH;
        }
        for (unsigned dirty = 0; dirty < 2; ++dirty) {
            const unsigned j = 2 * dirty;
            volatile struct reuse_distance_row *const control = &group[reverse ? 3 - j : j];
            volatile struct reuse_distance_row *const treatment = &group[reverse ? 2 - j : j + 1];
            treatment->delta = (int32_t)treatment->cycles - (int32_t)control->cycles;
            if (control->expected_cycles && treatment->expected_cycles) {
                const int32_t expected = (int32_t)treatment->expected_cycles - (int32_t)control->expected_cycles;
                accu_timing_check(result, treatment->delta, expected, expected);
            }
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void reuse_distance_case(struct accu_result *result, unsigned id, const struct reuse_arm arms[2])
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_quiet_bus(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(restore_walk);
    struct reuse_distance_packet *const p = &REUSE_DISTANCE_PACKET;
    data_cache_hit_writeback_invalidate(p, sizeof *p);
    volatile struct reuse_distance_packet *const out = UncachedAddr(p);
    out->magic = 0x52554431; /* RUD1 */
    out->version = 2;
    out->id = id;
    out->stride = sizeof *out->rows;
    out->expected = DISTANCE_ROWS;
    out->count = 0;
    out->flags = 0;
    out->origin = 0;
    out->h_sync = 0;
    out->leap = 0;
    out->worker[0] = (uintptr_t)accu_reuse_clean_distance;
    out->worker[1] = (uintptr_t)accu_reuse_dirty_distance;
    accu_after_cleanup(capture_distance);

    uint32_t origin;
    struct refresh_vi_horizontal horizontal;
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, 1, 0);
        return;
    }
    refresh_vi_match_ntsc(&horizontal, 0);
    out->h_sync = refresh_read(0xa440001c);
    out->leap = refresh_read(0xa4400020);
    if (out->h_sync != REFRESH_NTSC_TOTAL || out->leap != (REFRESH_NTSC_TOTAL << 16 | REFRESH_NTSC_TOTAL) ||
        !(refresh_read(0xa4700010) & DISTANCE_REFRESH) || !accu_rdp_entry_phase(&origin)) {
        accu_exact(result, 1, 0);
        return;
    }
    out->origin = origin;

    for (unsigned order = 0; order < DISTANCE_ORDERS; ++order)
        for (unsigned i = 0; i < DISTANCE_VISITS; ++i) {
            const unsigned cell = order ? DISTANCE_VISITS - 1 - i : i;
            const unsigned length = distance_lengths[cell / (DISTANCE_PHASES * DISTANCE_ARMS)];
            const unsigned phase = cell / DISTANCE_ARMS % DISTANCE_PHASES;
            const unsigned dirty = cell / 2 % 2, arm = cell % 2;
            volatile struct reuse_distance_row *const r = &out->rows[out->count++];
            *r = (struct reuse_distance_row){.order = order, .length = length, .phase = phase,
                .dirty = dirty, .arm = arm, .sample.base.origin = origin};
            r->flags = sample(arms[arm], dirty, &r->sample.base.ring, r->address, length, phase,
                              dirty ? accu_reuse_dirty_distance : accu_reuse_clean_distance);
            reuse_distance_inspect(r, origin);
            out->flags |= r->flags;
        }
    reuse_distance_score(result, out, arms);
}
