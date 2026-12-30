/* The same JR and its store delay slot select either copy of the
   target. Nothing in the timed runner depends on the target location
   before execution reaches that jump. */
enum { CACHE_CACHE, CACHE_IMEM, IMEM_CACHE, IMEM_IMEM, IMEM_SHORT, PRE_IMEM, STORE_CACHE, STORE_IMEM };
struct after_route {
    uint8_t source, target, target_slots;
    bool prefix;
};
static const struct after_route after_routes[] = {
    [CACHE_CACHE] = {CACHED, CACHED, 5, false},
    [CACHE_IMEM] = {CACHED, IMEM, 5, false},
    [IMEM_CACHE] = {IMEM, CACHED, 5, false},
    [IMEM_IMEM] = {IMEM, IMEM, 5, false},
    [IMEM_SHORT] = {IMEM, IMEM, 1, false},
    [PRE_IMEM] = {CACHED, CACHED, 5, true},
    [STORE_CACHE] = {IMEM, CACHED, 5, false},
    [STORE_IMEM] = {IMEM, IMEM, 5, false},
};
static const uint8_t after_imem[] = {IMEM_CACHE, IMEM_IMEM, IMEM_SHORT};
static const uint8_t after_cached[] = {CACHE_CACHE, CACHE_IMEM, PRE_IMEM};
static const uint8_t after_store[] = {STORE_CACHE, STORE_IMEM};
static const uint8_t imem_slots[] = {4, 22, 28, 34, 40, 64, SPS_SERIAL_SLOT, 94};
static const uint8_t cached_slots[] = {4, 28, 40, 52, 58, 64, SPS_SERIAL_SLOT, 94};
static const uint8_t store_slots[] = {4, 22, 28, 34, 40, 64, SPS_SERIAL_SLOT, 94};

enum { AFTER_REPLY_DELAY = 432, AFTER_SETTLED = 2112, IMEM_COLD_CUT = 1904, CACHED_COLD_CUT = 1792 };
enum { AFTER_SHAM_FLOOR = 2411, AFTER_POST_FLOOR = 5387 };
struct after_sample {
    uint16_t delay;
    uint8_t mode, arms;
};
static const struct after_sample after_samples[] = {
    {0, BRANCH_CUT, 1}, {0, DELAY_CUT, 1}, {0, TARGET_CUT, ARMS},
    {AFTER_REPLY_DELAY, ROUTED_REPLY, ARMS},
    {TAP_ANCHOR, STATUS_TAP, ARMS}, {TAP_ANCHOR, INTERRUPT_TAP, ARMS},
    {AFTER_SETTLED, STATUS_TAP, ARMS},
    {0, STATUS_TAP, 1}, {0, INTERRUPT_TAP, 1},
};
extern const uint32_t sps_route_prefix[2], sps_route_jump[2], sps_route_cut[3], sps_route_return[];
extern const uint32_t sps_route_target_load[], sps_route_prefix_load[];
extern const uint32_t sps_probe_target_slot[], sps_probe_observer_slot[], sps_gate_prefix_slot[];
extern const uint32_t sps_after_reference[], sps_route_wait[];

static unsigned after_arms(unsigned profile, struct after_sample sample)
{
    return sample.mode == BRANCH_CUT && profile >= AFTER_STORE_FORWARD ? ARMS : sample.arms;
}

static unsigned after_rows(unsigned profile)
{
    const unsigned slots = profile < AFTER_CACHED_FORWARD ? sizeof imem_slots :
                           profile < AFTER_STORE_FORWARD ? sizeof cached_slots : sizeof store_slots;
    const unsigned routes = profile < AFTER_CACHED_FORWARD ? sizeof after_imem :
                             profile < AFTER_STORE_FORWARD ? sizeof after_cached : sizeof after_store;
    unsigned arms = 0;
    for (unsigned i = 0; i < sizeof after_samples / sizeof *after_samples; ++i)
        arms += after_arms(profile, after_samples[i]);
    return slots * routes * arms * PHASES;
}

static void install_after_runner(unsigned slot, bool observe)
{
    uint32_t image[(SPS_BODY_OFFSET + SPS_BODY_BYTES) / 4];
    uint32_t probe[SPS_PROBE_BYTES / 4];
    memcpy(image, sps_runner, sizeof image);
    memcpy(probe, sps_probe_image, sizeof probe);

    patch_serial_launch(image, slot);
    /* Keep the phase residue calculation in the jump delay slot.
       The warmed helper supplies the displaced RI base and resumes
       at the next instruction of the unchanged BANK poll. */
    const unsigned wait = SPS_PROBE_CODE + 4 * (sps_route_wait - sps_probe_image);
    uint32_t *const after_reference = image + (sps_after_reference - sps_runner);
    after_reference[1] = after_reference[0];
    after_reference[0] = 0x08000000u | ((wait >> 2) & 0x03ffffffu);
    memcpy(image + (sps_prepare - sps_runner), sps_probe_patch, sizeof sps_probe_patch);
    image[sps_gate_prefix_slot - sps_runner] = *sps_route_prefix_load;
    probe[sps_probe_target_slot - sps_probe_image] = *sps_route_target_load;
    if (!observe) {
        uint32_t *const observer = probe + (sps_probe_observer_slot - sps_probe_image);
        *observer = (*observer & 0xffff0000u) | (4 * (sps_route_return - sps_probe_image));
    }
    accu_install_code((void *)SPS_PROBE_CODE, probe, sizeof probe);
    accu_install_code((void *)SPS_RUNNER, image, sizeof image);
}

static bool install_after_body(const struct after_route *route, unsigned kind, bool posted, bool store_first)
{
    uint32_t body[SPS_BODY_BYTES / 4] = {0};
    uint32_t *const branch = body + SPS_ROUTE_BRANCH / 4;
    uint32_t *const target = body + SPS_ROUTE_BODY / 4;
    memcpy(body, sps_route_prefix, sizeof sps_route_prefix);
    if (store_first) {
        branch[0] = posted ? sps_route_jump[1] : sps_store[0];
        branch[1] = sps_route_jump[0];
        if (kind == BRANCH_CUT)
            memcpy(branch + 1, sps_route_cut, sizeof sps_route_cut);
        else if (kind == DELAY_CUT)
            branch[0] = *sps_issue_cut;
    } else {
        memcpy(branch, sps_route_jump, sizeof sps_route_jump);
        if (kind == BRANCH_CUT)
            memcpy(branch, sps_route_cut, sizeof sps_route_cut);
        else if (kind == DELAY_CUT)
            branch[1] = *sps_issue_cut;
        else if (!posted)
            branch[1] = sps_store[0];
    }
    if (kind == TARGET_CUT)
        target[0] = *sps_issue_cut;
    memcpy(target + route->target_slots, sps_probe_jump, sizeof sps_probe_jump);
    accu_install_code((void *)(uintptr_t)body_pc[CACHED], body, sizeof body);
    volatile uint32_t *const imem = (void *)(uintptr_t)body_pc[IMEM];
    for (unsigned i = 0; i < sizeof body / sizeof *body; ++i)
        imem[i] = body[i];
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < sizeof body / sizeof *body; ++i)
        if (imem[i] != body[i])
            return false;
    return true;
}

static void collect_after(struct packet *p)
{
    const bool reverse = p->profile == AFTER_IMEM_REVERSE || p->profile == AFTER_CACHED_REVERSE ||
                         p->profile == AFTER_STORE_REVERSE;
    const bool imem = p->profile < AFTER_CACHED_FORWARD;
    const bool store_first = p->profile >= AFTER_STORE_FORWARD;
    const uint8_t *const routes = imem ? after_imem : store_first ? after_store : after_cached;
    const uint8_t *const slots = imem ? imem_slots : store_first ? store_slots : cached_slots;
    const unsigned count = imem ? sizeof after_imem : store_first ? sizeof after_store : sizeof after_cached;
    const unsigned slot_count = imem ? sizeof imem_slots : store_first ? sizeof store_slots : sizeof cached_slots;
    const unsigned samples = sizeof after_samples / sizeof *after_samples;
    for (unsigned g = 0; g < slot_count; ++g)
        for (unsigned m = 0; m < samples; ++m) {
            const unsigned slot = slots[ordered(g, slot_count, reverse)];
            const struct after_sample sample = after_samples[ordered(m, samples, reverse)];
            install_after_runner(slot, gated_observer(sample.mode));
            for (unsigned x = 0; x < count; ++x) {
                const unsigned path = routes[ordered(x, count, reverse)];
                const struct after_route route = after_routes[path];
                const uint32_t entry = route.prefix ? SPS_IMEM : body_pc[route.source] + SPS_ROUTE_BRANCH;
                const unsigned arms = after_arms(p->profile, sample);
                for (unsigned w = 0; w < arms; ++w) {
                    const bool extra_tap = register_tap(sample.mode) && !sample.delay;
                    const unsigned store = extra_tap ? 1 : ordered(w, arms, reverse);
                    const unsigned delay = extra_tap ? (imem || store_first ? IMEM_COLD_CUT : CACHED_COLD_CUT) :
                                           sample.delay;
                    if (!install_after_body(&route, sample.mode, store, store_first)) {
                        p->flags |= BAD_DATA;
                        return;
                    }
                    for (unsigned f = 0; f < PHASES; ++f) {
                        const unsigned before = p->count;
                        visit_body(p, (struct row){.place = route.source, .store = store, .slot = slot,
                                   .reads = sample.mode == ROUTED_REPLY ? EARLY : NO_READ, .gap = path,
                                   .phase = ordered(f, PHASES, reverse), .mode = sample.mode},
                                   delay, entry, body_pc[route.target] + SPS_ROUTE_BODY,
                                   body_pc[CACHED] + SPS_ROUTE_BRANCH);
                        if (neutral_pending || before == p->count)
                            return;
                    }
                }
            }
        }
}

static int after_offer_clock(const struct row *r)
{
    static const uint8_t clock[][3] = {
        [CACHE_CACHE] = {4, 4, 4}, [CACHE_IMEM] = {62, 61, 60},
        [IMEM_CACHE] = {61, 60, 62}, [IMEM_IMEM] = {119, 118, 120},
        [IMEM_SHORT] = {119, 118, 120}, [PRE_IMEM] = {63, 62, 64},
        [STORE_CACHE] = {89, 88, 90}, [STORE_IMEM] = {89, 88, 90},
    };
    return clock[r->gap][r->phase % 3];
}

static int after_cut_clock(const struct row *r)
{
    const int offer = after_offer_clock(r);
    const bool store_first = r->gap >= STORE_CACHE;
    if (r->mode == DELAY_CUT)
        return offer;
    if (r->mode == BRANCH_CUT) {
        /* The independent cut removes the branch's target fetch.
           Its Count result is not one stage of the active branch. */
        static const uint8_t imem[] = {89, 88, 90};
        if (store_first)
            return offer + 30 + 4 * r->store;
        if (r->gap == PRE_IMEM)
            return offer - 1;
        return r->place == IMEM ? imem[r->phase % 3] : 3;
    }
    if (after_routes[r->gap].target == CACHED)
        return offer + (store_first ? 3 : 1);
    return offer + (store_first ? 90 + 3 * r->store : 30 + 4 * r->store);
}

static void grade_after(struct accu_result *result, struct packet *p)
{
    unsigned unexpected = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        if (!register_tap(r->mode))
            continue;
        const unsigned delay = probe_records(p)[i].delay;
        const unsigned mask = r->mode == STATUS_TAP ? SI_IO_BUSY | SI_IRQ : MI_SI;
        if (!r->store)
            unexpected |= r->values[0] & mask;
        else if (delay == AFTER_SETTLED)
            unexpected |= (r->values[0] ^ SI_IRQ) & mask;
        else if (r->slot == SPS_SERIAL_SLOT && delay == TAP_ANCHOR &&
                 (r->gap == IMEM_IMEM || r->gap == IMEM_SHORT))
            unexpected |= (r->values[0] ^ (r->mode == STATUS_TAP ? SI_IO_BUSY : 0)) & mask;
    }
    accu_exact(result, unexpected, 0);
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        if (r->mode == BRANCH_CUT || r->mode == DELAY_CUT || r->mode == TARGET_CUT) {
            const int issue = (int)(2 * (r->values[0] - r->open[2])) - (int)half(r->open);
            const int expected = after_cut_clock(r);
            accu_timing_check(result, issue, expected - 1, expected);
        } else if (r->mode == ROUTED_REPLY) {
            /* The matched serial returns can share a displacement
               within one RCP cycle. A single shifted reply cannot
               move the floor. */
            const int correction = serial_reference_correction(r, AFTER_SHAM_FLOOR, true);
            const int offer = (int)(serial_opening(r) % SPS_SERIAL_CYCLE) + after_offer_clock(r) - correction;
            const int close = serial_close(r) - correction;
            const int extra = (offer >= LATE_OFFER) + (offer >= LATE_OFFER + SPS_SERIAL_CYCLE);
            const int floor = r->store ? AFTER_POST_FLOOR + extra * SPS_SERIAL_CYCLE : AFTER_SHAM_FLOOR;
            grade_minimum(result, close, floor);
            accu_timing_check(result, (close - floor) % SPS_SERIAL_CYCLE, 0, 0);
        }
    }
}
