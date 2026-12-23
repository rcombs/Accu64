/* Does a parked VI comparator keep raw MI.VI and CP0 Cause.IP2 clear
 * while the system runs for several fields? Keep the VI mask enabled
 * and CPU delivery disabled, then exercise a real live comparison. */
enum {
    VSI_ID = 2845, VSI_MAGIC = 0x56534931, /* VSI1 */
};
enum {
    VSI_STATUS, VSI_ORIGIN, VSI_WIDTH, VSI_COMPARE, VSI_CURRENT, VSI_BURST,
    VSI_VSYNC, VSI_HSYNC, VSI_LEAP, VSI_HSTART, VSI_VSTART, VSI_BURST_V,
    VSI_XSCALE, VSI_YSCALE, VSI_REGISTERS,
};
enum {
    VSI_STOP_ZERO, VSI_STOP_NTSC, VSI_BLANK, VSI_LIVE, VSI_ROWS,
    VSI_PARK = 1023, VSI_ENTRY = 64, VSI_LINE = 192,
    VSI_FIELD = 783526, VSI_MID_AGE = VSI_FIELD + VSI_FIELD / 3,
    VSI_HOLD_AGE = 3 * VSI_FIELD + VSI_FIELD / 2,
    VSI_REFRESH_BANK = 1 << 16, VSI_REFRESH_ENABLE = 1 << 17,
    VSI_BEFORE = 0, VSI_MIDDLE, VSI_HELD, VSI_ACKED, VSI_POINTS,
};
enum {
    VSI_BAD_SETUP = 1, VSI_BAD_EDGE = 2, VSI_BAD_HOLD = 4,
    VSI_BAD_IRQ = 8, VSI_BAD_ACK = 16, VSI_BAD_RESTORE = 32, VSI_BAD_REFRESH = 64,
};
struct vsi_sample { uint32_t lo, mi, cause, current, hi; };
struct vsi_row {
    uint32_t mode, flags, idle_mi, control, vertical, compare, ri_before, ri_after;
    struct edge start, signal;
    struct vsi_sample sample[VSI_POINTS];
};
struct vsi_packet {
    uint32_t magic, version, id, parameter, count, expected, flags, complete;
    uint32_t mask_saved, mask_live, mask_restored, status_live, initial_mi, final_mi, hold;
    uint32_t saved[VSI_REGISTERS], restored[VSI_REGISTERS];
    struct vsi_row row[VSI_ROWS];
};

#define VSI (*(struct vsi_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct vsi_packet, row) == 172 && sizeof(struct vsi_row) == 160 &&
               sizeof VSI <= ACCU_probe_packet_BYTES, "VSI1 wire layout");
static volatile const uint32_t *const vsi_ri = (void *)0xa4700010u;
static bool vsi_owned;

static struct vsi_sample vsi_sample(void)
{
    struct vsi_sample s;
    s.lo = TICKS_READ();
    s.mi = *pending;
    s.current = vi[VSI_CURRENT];
    s.cause = cause();
    s.hi = TICKS_READ();
    return s;
}

static bool vsi_edge(unsigned target, struct edge *edge)
{
    const uint32_t start = TICKS_READ();
    bool armed = false;
    do {
        struct read r;
        r.lo = TICKS_READ();
        r.value = vi[VSI_CURRENT];
        r.hi = TICKS_READ();
        const unsigned line = r.value & 0x3fe;
        if (line == target - 2) {
            edge->last = r;
            armed = true;
        } else if (armed && line == target) {
            edge->first = r;
            return true;
        }
    } while (TICKS_READ() - start < VSI_FIELD * 2);
    return false;
}

static void vsi_wait(uint32_t start, unsigned age)
{
    while (TICKS_READ() - start < age) {}
}

static void vsi_restore(void)
{
    if (!vsi_owned)
        return;
    vsi_owned = false;
    *mask = MI_CLEAR_MASK;
    ack_vi();
    accu_probe_restore_video();
    uint32_t command = MI_CLEAR_MASK;
    for (unsigned i = 0; i < 6; ++i)
        if (VSI.mask_saved & (1u << i))
            command ^= 3u << (2 * i);
    *mask = command;
    __asm__ volatile("sync" ::: "memory");
    VSI.mask_restored = *mask;
    VSI.final_mi = *pending;
    for (unsigned i = 0; i < VSI_REGISTERS; ++i)
        VSI.restored[i] = vi[i];
}

static unsigned vsi_grade(const struct vsi_row *r)
{
    const struct vsi_sample *const before = &r->sample[VSI_BEFORE];
    const struct vsi_sample *const middle = &r->sample[VSI_MIDDLE];
    const struct vsi_sample *const held = &r->sample[VSI_HELD];
    const struct vsi_sample *const acked = &r->sample[VSI_ACKED];
    const bool live = r->mode == VSI_LIVE;
    const bool stopped = r->mode <= VSI_STOP_NTSC;
    const unsigned expected_irq = live ? MI_VI : 0;
    unsigned flags = 0;
    if (r->control != (stopped ? 0 : VI_CONTROL) || r->vertical != (r->mode == VSI_STOP_ZERO ? 0 : NTSC_V) ||
            r->compare != (live ? VSI_LINE : VSI_PARK))
        flags |= VSI_BAD_SETUP;
    if (r->start.first.hi - r->start.last.lo >= 128 ||
            (live && r->signal.first.hi - r->signal.last.lo >= 128))
        flags |= VSI_BAD_EDGE;
    if (!live && (middle->lo - before->hi < VSI_MID_AGE || held->lo - before->hi < VSI_HOLD_AGE))
        flags |= VSI_BAD_HOLD;
    if (r->mode == VSI_BLANK && ((middle->current & 0x3fe) == (before->current & 0x3fe) ||
                               (middle->current & 0x3fe) == (held->current & 0x3fe)))
        flags |= VSI_BAD_EDGE;
    if (before->mi != r->idle_mi || middle->mi != (r->idle_mi | expected_irq) ||
            held->mi != (r->idle_mi | expected_irq) || (before->cause & IP2) ||
            (middle->cause & IP2) != (live ? IP2 : 0) || (held->cause & IP2) != (live ? IP2 : 0))
        flags |= VSI_BAD_IRQ;
    if (acked->mi != r->idle_mi || (acked->cause & IP2))
        flags |= VSI_BAD_ACK;
    if (!(r->ri_before & r->ri_after & VSI_REFRESH_ENABLE) ||
            ((r->ri_before ^ r->ri_after) & ~(uint32_t)VSI_REFRESH_BANK))
        flags |= VSI_BAD_REFRESH;
    return flags;
}

static unsigned vsi_visit(struct vsi_row *r)
{
    /* Cross an empty field before either stop. Both negative controls
     * enter the observation window on the same beam edge as the live
     * comparator control. */
    accu_vi_stop_scanout();
    vi[VSI_COMPARE] = VSI_PARK;
    vi[VSI_BURST] = 0x03e52239;
    vi[VSI_VSYNC] = NTSC_V;
    vi[VSI_HSYNC] = NTSC_H;
    vi[VSI_LEAP] = 0x0c150c15;
    if (!accu_vi_start_scanout(VI_CONTROL, 0, EMPTY) || !vsi_edge(VSI_ENTRY, &r->start))
        return VSI_BAD_EDGE;

    if (r->mode <= VSI_STOP_NTSC)
        vi[VSI_STATUS] = 0;
    if (r->mode == VSI_STOP_ZERO)
        vi[VSI_VSYNC] = 0;
    ack_vi();
    r->control = vi[VSI_STATUS];
    r->vertical = vi[VSI_VSYNC];
    r->ri_before = *vsi_ri;
    r->sample[VSI_BEFORE] = vsi_sample();
    r->idle_mi = r->sample[VSI_BEFORE].mi & ~MI_VI;

    if (r->mode == VSI_LIVE) {
        /* Arm the future line once the initial quiet sample is complete.
         * The 192 to 194 bracket closes after the comparator has matched,
         * giving Cause time to reflect the MI line before sampling. */
        vi[VSI_COMPARE] = VSI_LINE;
        if (!vsi_edge(VSI_LINE + 2, &r->signal))
            return VSI_BAD_EDGE;
        r->sample[VSI_MIDDLE] = vsi_sample();
        vsi_wait(r->sample[VSI_MIDDLE].hi, 256);
    } else {
        /* Count continues with V_SYNC zero. Observe a mid-hold point and
         * a final point after more than three nominal NTSC fields. */
        const uint32_t start = r->sample[VSI_BEFORE].hi;
        vsi_wait(start, VSI_MID_AGE);
        r->sample[VSI_MIDDLE] = vsi_sample();
        vsi_wait(start, VSI_HOLD_AGE);
    }
    r->sample[VSI_HELD] = vsi_sample();
    r->compare = vi[VSI_COMPARE];
    r->ri_after = *vsi_ri;
    ack_vi();
    r->sample[VSI_ACKED] = vsi_sample();
    return vsi_grade(r);
}

static void vsi_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct vsi_packet *const p = &VSI;
    *p = (struct vsi_packet){
        .magic = VSI_MAGIC, .version = 1, .id = VSI_ID, .parameter = accu_test_argument(),
        .expected = VSI_ROWS, .hold = VSI_HOLD_AGE,
    };
    accu_probe_capture(VSI_ID, p, sizeof *p);
    if (!quiet()) {
        p->flags = VSI_BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }

    p->mask_saved = *mask;
    p->initial_mi = *pending;
    for (unsigned i = 0; i < VSI_REGISTERS; ++i)
        p->saved[i] = vi[i];
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    p->status_live = C0_STATUS();
    accu_probe_save_video();
    vsi_owned = true;
    accu_on_cleanup(vsi_restore);
    *mask = 0x595; /* Set VI and clear the other MI masks. */
    p->mask_live = *mask;
    if (p->mask_live != MI_VI || (p->status_live & INTERRUPT_MASK)) {
        p->flags |= VSI_BAD_SETUP;
    } else {
        for (unsigned i = 0; i < VSI_ROWS; ++i) {
            struct vsi_row *const r = &p->row[p->count++];
            r->mode = p->parameter && i < VSI_LIVE ? VSI_BLANK - i : i;
            r->flags = vsi_visit(r);
            p->flags |= r->flags;
        }
    }

    vsi_restore();
    for (unsigned i = 0; i < VSI_REGISTERS; ++i)
        if (i != VSI_CURRENT && p->saved[i] != p->restored[i])
            p->flags |= VSI_BAD_RESTORE;
    if (p->mask_saved != p->mask_restored)
        p->flags |= VSI_BAD_RESTORE;
    p->complete = p->count == p->expected;
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range vsi_ranges[] = {
    {1, 1, 1, "Reverse quiet arms before the live comparator"},
};
static const struct accu_parameters vsi_parameters = {
    .ranges = vsi_ranges, .range_count = sizeof vsi_ranges / sizeof *vsi_ranges,
};
const struct accu_test_meta accu_meta_2845 = {.parameters = &vsi_parameters};

#undef VSI
