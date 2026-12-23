/* IBW1 places one Count read at a time on either side of the DSC1 line
 * turn. It records the entire instruction path with and without that
 * read. A second path jumps into one line and returns from inside it. */
enum {
    IBW_ID = 2675, IBW_SCOPE = 4, IBW_MAGIC = 0x49425731,
    IBW_PLAIN = 0, IBW_PRE16, IBW_PRE20, IBW_PRE24, IBW_PRE28, IBW_NEXT0, IBW_NEXT4,
    IBW_LOAD_INDEP, IBW_LOAD_DEP, IBW_PROBE_INDEP, IBW_PROBE_DEP, IBW_DIRECT,
    IBW_ENTRIES = 6, IBW_VARIANTS = IBW_DIRECT + IBW_ENTRIES * 2,
    IBW_STATES = 2, IBW_MARKER = 0x3e20,
    IBW_MAX_ROWS = VISITS * DSC_WINDOWS * IBW_VARIANTS * PRIMES * PHASES * IBW_STATES,
};
#define IBW_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.163.icache_boundary")))

struct ibw_live {
    struct dsc_live dsc;
    uint32_t warm_word, inside;
};

struct ibw_row {
    uint8_t visit, window, variant, prime, phase, cold;
    uint16_t flags;
    uint32_t cycles;
    struct sample outer;
    uint32_t follower_tags[2], inside;
};

struct ibw_packet {
    uint32_t magic, version, stride, count, expected, flags, elapsed, full;
    uint32_t worker, offer, close, target, near, origin, windows[DSC_WINDOWS];
    uint32_t rcp_reference;
    struct video video[VISITS][DSC_WINDOWS];
    struct ibw_row rows[IBW_MAX_ROWS];
};

#define IBW_LIVE (*(struct ibw_live *)ACCU_SCRATCH(ivp_live))
#define IBW_PACKET (*(struct ibw_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t ibw_image[], ibw_offer[], ibw_return[];
extern const uint32_t ibw_load[], ibw_dep[], ibw_seed[], ibw_probe[], ibw_jump[];
typedef unsigned ibw_runner(uintptr_t, uintptr_t, struct ibw_live *, unsigned);

_Static_assert(offsetof(struct ibw_live, warm_word) == IBW_WARM_WORD &&
               offsetof(struct ibw_live, inside) == IBW_COUNT_SAMPLE &&
               sizeof(struct ibw_live) <= ACCU_cop1_zero_live_BYTES &&
               sizeof(struct ibw_row) == 108 && offsetof(struct ibw_packet, rows) == 244 &&
               sizeof IBW_PACKET <= ACCU_probe_packet_BYTES, "IBW1 runner and wire layout");
_Static_assert(IBW_WARM_WORD / 16 != IVP_TAGS / 16 &&
               IVP_LIVE + IBW_COUNT_SAMPLE < IVP_NEAR, "IBW1 warm data and scratch code");

static inline bool ibw_direct(unsigned variant)
{
    return variant >= IBW_DIRECT;
}

static inline unsigned ibw_entry(unsigned variant)
{
    return ibw_direct(variant) ? (variant - IBW_DIRECT) / 2 * 4 : 0;
}

static inline int ibw_probe_offset(unsigned variant)
{
    if (ibw_direct(variant))
        return (variant - IBW_DIRECT) & 1 ? (int)ibw_entry(variant) : -1;
    if (variant >= IBW_PROBE_INDEP)
        return 36;
    if (variant >= IBW_PRE16 && variant <= IBW_NEXT4)
        return 16 + 4 * (variant - IBW_PRE16);
    return -1;
}

static IBW_TEXT void ibw_build(uint32_t *code, unsigned variant)
{
    const unsigned entry = ibw_entry(variant);
    const int probe = ibw_probe_offset(variant);
    memset(code, 0, DSC_BODY_BYTES);
    if (ibw_direct(variant)) {
        /* Three instructions fit even at +20. The second line stays
           warm in both visits to remove a fetch miss at the return. */
        code[entry / 4 + 1] = *ibw_jump;
        code[entry / 4 + 2] = 0x34020000u | (IBW_MARKER + entry); /* ori v0,$zero,marker */
    } else {
        code[3] = *ibw_seed;
        /* Both load controls issue the same resident LW at +24. At
           +28 one consumes its result and the other uses the seed. */
        if (variant >= IBW_LOAD_INDEP) {
            code[6] = *ibw_load;
            code[7] = variant == IBW_LOAD_DEP || variant == IBW_PROBE_DEP ? *ibw_dep : *ibw_seed;
        }
        code[10] = *ibw_jump;
    }
    if (probe >= 0)
        code[probe / 4] = *ibw_probe;
}

static IBW_TEXT unsigned ibw_check(struct ibw_row *r, uint32_t origin)
{
    const struct sample *const s = &r->outer;
    const bool direct = ibw_direct(r->variant);
    const uint32_t demand_before = tag(direct && r->cold ? IVP_NEAR : IVP_TARGET);
    const uint32_t next_before = tag((!direct && r->cold ? IVP_NEAR : IVP_TARGET) + DSC_LINE_BYTES);
    const uint32_t next_after = tag(IVP_TARGET + DSC_LINE_BYTES);
    unsigned flags = 0;

    if ((s->tags[0] & 0xffffffc0u) != demand_before || (s->tags[1] & 0xffffffc0u) != tag(IVP_TARGET) ||
            (r->follower_tags[0] & 0xffffffc0u) != next_before ||
            (r->follower_tags[1] & 0xffffffc0u) != next_after)
        flags |= BAD_TAG;
    if (s->marker != (direct ? IBW_MARKER + ibw_entry(r->variant) : (uint32_t)SEED) || s->prime_data != SEED)
        flags |= BAD_RESULT;

    flags |= dsc_sample_flags(s, origin, r->phase, 64, &r->cycles);
    if (dsc_fetch_phase_at(s, origin) != r->phase)
        flags |= BAD_PHASE;
    if (ibw_probe_offset(r->variant) < 0 ? r->inside != 0 :
            r->inside - s->stamp[2] > s->stamp[3] - s->stamp[2])
        flags |= BAD_PHASE;
    return flags;
}

static IBW_TEXT bool ibw_group(struct ibw_packet *p, unsigned visit, unsigned window, unsigned variant)
{
    uint32_t image[DSC_BODY_BYTES / 4];
    const unsigned phases = p->full ? PHASES : 1;
    const unsigned cells = PRIMES * phases * IBW_STATES;
    ibw_build(image, variant);
    accu_install_code((void *)IVP_TARGET, image, sizeof image);
    accu_install_code((void *)IVP_NEAR, image, sizeof image);

    for (unsigned i = 0; i < cells; ++i) {
        const unsigned cell = visit ? cells - i - 1 : i;
        struct ibw_row *const r = &p->rows[p->count];
        r->visit = visit;
        r->window = window;
        r->variant = variant;
        r->prime = cell / (phases * IBW_STATES);
        r->phase = p->full ? cell / IBW_STATES % phases : 3;
        r->cold = cell % IBW_STATES;
        r->cycles = 0;

        const bool direct = ibw_direct(variant);
        const uintptr_t demand = direct && r->cold ? IVP_NEAR : IVP_TARGET;
        const uintptr_t follower = !direct && r->cold ? IVP_NEAR : IVP_TARGET;
        IBW_LIVE.dsc.ivp.sample.prime_addr = (uintptr_t)UncachedAddr((void *)prime_addresses[r->prime]);
        IBW_LIVE.dsc.follower_fill = follower + DSC_LINE_BYTES;

        if (((ibw_runner *)(uintptr_t)p->worker)(IVP_TARGET + ibw_entry(variant), demand, &IBW_LIVE, r->phase)) {
            p->flags |= BAD_BEAM;
            return false;
        }
        r->outer = IBW_LIVE.dsc.ivp.sample;
        r->inside = IBW_LIVE.inside;
        r->follower_tags[0] = IBW_LIVE.dsc.follower_tags[0];
        r->follower_tags[1] = IBW_LIVE.dsc.follower_tags[1];
        r->flags = ibw_check(r, p->origin);
        p->flags |= r->flags;
        ++p->count;
    }
    if (!image_intact(IVP_TARGET, image, sizeof image) || !image_intact(IVP_NEAR, image, sizeof image))
        p->flags |= BAD_CODE;
    return true;
}

static inline bool ibw_load_dep(unsigned variant)
{
    return variant == IBW_LOAD_DEP || variant == IBW_PROBE_DEP;
}

static struct dsc_aperture ibw_opening(const struct ibw_row *r, uint32_t origin)
{
    const struct sample *const s = &r->outer;
    return (struct dsc_aperture){
        dsc_fetch_phase_at(s, origin), s->stamp[2] - s->edge[1], s->stamp[2] - s->edge[0],
    };
}

static IBW_TEXT void ibw_grade(struct accu_result *result, struct ibw_packet *p)
{
    for (unsigned i = 0; i < p->count; i += IBW_STATES) {
        const struct ibw_row *const pair = &p->rows[i];
        const struct ibw_row *const hot = &pair[pair[0].cold];
        const struct ibw_row *const cold = &pair[!pair[0].cold];
        struct dsc_aperture aperture = ibw_opening(hot, p->origin);
        if (!dsc_intersect(&aperture, ibw_opening(cold, p->origin)) ||
                ((hot->outer.ri[0] ^ cold->outer.ri[0]) & ~RI_BANK)) {
            p->flags |= BAD_PHASE;
            continue;
        }

        /* UM §§4.6.3 and 11.3.3 put the refill before restart. The
           JALR scaffold places a direct request four clocks from opening,
           with eight more resident instructions before a follower request. */
        const bool direct = ibw_direct(hot->variant);
        const bool dependency = ibw_load_dep(hot->variant);
        const int base = (direct ? 7 : 16) + dependency;
        const unsigned offer = hot->phase + (direct ? 4 : 12) + dependency;
        int low = hot->prime ? 50 : 43;
        int high = low + 1;
        if (p->rcp_reference)
            low = high = dsc_fill(offer, hot->prime);
        accu_timing_check(result, hot->cycles, base, base);
        accu_timing_check(result, cold->cycles, base + low, base + high);

        if (ibw_probe_offset(hot->variant) < 0)
            continue;
        const int hot_age = hot->inside - hot->outer.stamp[2];
        const int cold_age = cold->inside - cold->outer.stamp[2];
        const int prefix = 2 * (cold_age - hot_age);
        const int total = (int)cold->cycles - (int)hot->cycles;
        /* The probe reports half-rate Count. Matching the opening
           phase leaves up to one clock of uncertainty in the split.
           Retain the independent exact enclosing measurement. */
        if (hot->variant == IBW_PRE16 || hot->variant == IBW_PRE20)
            accu_timing_check(result, prefix, 0, 0);
        else
            accu_timing_check(result, total - prefix, -1, 1);
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static IBW_TEXT void ibw_capture(unsigned id)
{
    struct ibw_packet *const p = &IBW_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(id, p, offsetof(struct ibw_packet, rows) + p->count * sizeof(*p->rows));
}

static void ibw_capture_full(struct accu_result *result)
{
    (void)result;
    ibw_capture(DSC_ID);
}

static void ibw_capture_compact(struct accu_result *result)
{
    (void)result;
    ibw_capture(IBW_ID);
}

static IBW_TEXT void ibw_run(struct accu_result *result, bool full)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct ibw_packet *const p = &IBW_PACKET;
    const unsigned visits = full ? VISITS : 1;
    const unsigned windows = full ? DSC_WINDOWS : 1;
    const unsigned phases = full ? PHASES : 1;
    const uint32_t video_origin = PhysicalAddr(ACCU_SCRATCH(timed_scanout));

    memset(p, 0, offsetof(struct ibw_packet, rows));
    p->magic = IBW_MAGIC;
    p->version = 2;
    p->stride = sizeof(*p->rows);
    p->expected = visits * windows * IBW_VARIANTS * PRIMES * phases * IBW_STATES;
    p->elapsed = TICKS_READ();
    p->full = full;
    p->worker = DSC_PHASE_CODE;
    p->offer = DSC_PHASE_CODE + (ibw_offer - ibw_image) * 4;
    p->close = DSC_PHASE_CODE + (ibw_return - ibw_image) * 4;
    p->target = IVP_TARGET;
    p->near = IVP_NEAR;
    memcpy(p->windows, dsc_windows, sizeof p->windows);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(full ? ibw_capture_full : ibw_capture_compact);
    /* The slow idle DPC read labels the RCP phase across boots when
       available. A single free-running origin still matches the actual
       CPU half-Count phase within a run on a machine with a different
       DPC response. No grade depends on the names of the phase labels. */
    p->rcp_reference = accu_rdp_entry_phase(&p->origin);
    if (!p->rcp_reference)
        p->origin = TICKS_READ();
    unsigned active_window = full ? 0 : 1;
    if (!prepare_video(video_origin, dsc_windows[active_window])) {
        p->flags = BAD_DEVICE;
        goto finish;
    }
    IBW_LIVE.dsc.origin = p->origin;
    IBW_LIVE.warm_word = SEED;
    accu_install_code((void *)DSC_PHASE_CODE, ibw_image, DSC_PHASE_BYTES);
    accu_install_code((void *)DSC_GATE_CODE, dsc_gate_image, DSC_GATE_BYTES);
    for (unsigned i = 0; i < PRIMES; ++i)
        set_prime(prime_addresses[i]);

    for (unsigned visit = 0; visit < visits; ++visit) {
        for (unsigned w = 0; w < windows; ++w) {
            const unsigned window = full ? (visit ? DSC_WINDOWS - w - 1 : w) : 1;
            if (!dsc_select_window(&active_window, window)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            snapshot(&p->video[visit][window]);
            if (!dsc_video_ok(&p->video[visit][window], window, video_origin)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            for (unsigned i = 0; i < IBW_VARIANTS; ++i) {
                const unsigned variant = visit ? IBW_VARIANTS - i - 1 : i;
                if (!ibw_group(p, visit, window, variant))
                    goto finish;
            }
            struct video after;
            snapshot(&after);
            if (!dsc_video_ok(&after, window, video_origin))
                p->flags |= BAD_DEVICE;
        }
    }
    if (!image_intact(DSC_PHASE_CODE, ibw_image, DSC_PHASE_BYTES) ||
            !image_intact(DSC_GATE_CODE, dsc_gate_image, DSC_GATE_BYTES))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < PRIMES; ++i)
        if (!prime_intact(prime_addresses[i]))
            p->flags |= BAD_CODE;
finish:
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        ibw_grade(result, p);
}

static void ibw_compact(struct accu_result *result)
{
    ibw_run(result, false);
}
