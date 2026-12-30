enum { APERTURE_GAP = 10, TAP_ANCHOR = 1856, TAP_SETTLED = 1984, LATE_OFFER = 66 };
static const uint8_t aperture_slots[] = {
    4, 10, 16, 22, 28, 34, 40, 46, 52, 58, 64, 70, SPS_SERIAL_SLOT, 82, 88, 94,
};

struct aperture_case {
    uint16_t delay[2];
    uint8_t mode;
    bool sham;
};

static const struct aperture_case sweep[] = {
    {{0, 0}, OFFER_CUT, true}, {{0, 0}, UNTAPPED, true},
    {{TAP_ANCHOR, TAP_ANCHOR}, STATUS_TAP, true},
    {{1760, 1846}, STATUS_TAP, false},
};

static const struct aperture_case boundary[] = {
    {{1760, 1846}, INTERRUPT_TAP, true},
    {{TAP_ANCHOR, TAP_ANCHOR}, INTERRUPT_TAP, true},
    {{TAP_SETTLED, TAP_SETTLED}, STATUS_TAP, true},
    {{TAP_SETTLED, TAP_SETTLED}, INTERRUPT_TAP, true},
    {{0, 0}, TRANSLATED_CUT, true}, {{0, 0}, TRANSLATED_REPLY, true},
};

static bool near_boundary(unsigned slot)
{
    return slot >= 46 && slot <= SPS_SERIAL_SLOT;
}

static unsigned aperture_case_count(const struct aperture_case *sample)
{
    const unsigned places = translated(sample->mode) ? 1 : 2;
    const unsigned arms = offer_cut(sample->mode) || !sample->sham ? 1 : ARMS;
    return places * arms * PHASES;
}

static unsigned aperture_rows(void)
{
    unsigned count = 0;
    for (unsigned i = 0; i < sizeof aperture_slots; ++i) {
        for (unsigned j = 0; j < sizeof sweep / sizeof *sweep; ++j)
            count += aperture_case_count(&sweep[j]);
        if (near_boundary(aperture_slots[i]))
            for (unsigned j = 0; j < sizeof boundary / sizeof *boundary; ++j)
                count += aperture_case_count(&boundary[j]);
    }
    return count;
}

static void patch_serial_launch(uint32_t *image, unsigned slot)
{
    uint32_t *const phase = image + (sps_phase_offset - sps_runner);
    uint32_t *const serial = image + (sps_serial_offset - sps_runner);
    /* The extra multiple of six keeps the numerator positive for the
       windows above slot 84. Earlier windows have a full extra serial
       period of runway after the final BANK read. Slot 76 keeps the
       original cartridge and IMEM launch and cut. */
    *phase = (*phase & 0xffff0000u) | (180 - slot);
    const unsigned runway = slot < SPS_SERIAL_SLOT ? 2 * SPS_SERIAL_CYCLE : SPS_SERIAL_CYCLE;
    *serial = (*serial & 0xffff0000u) | (runway + slot - 8);
}

static void install_aperture(unsigned slot, bool tap)
{
    uint32_t image[(SPS_BODY_OFFSET + SPS_BODY_BYTES) / 4];
    memcpy(image, sps_runner, sizeof image);
    patch_serial_launch(image, slot);
    if (tap)
        memcpy(image + (sps_prepare - sps_runner), sps_probe_patch, sizeof sps_probe_patch);
    accu_install_code((void *)SPS_RUNNER, image, sizeof image);
}

static bool aperture_case(struct packet *p, const struct aperture_case *sample,
                          unsigned slot, unsigned index, bool reverse)
{
    const unsigned mode = sample->mode;
    const bool tap = register_tap(mode);
    const unsigned places = translated(mode) ? 1 : 2;
    const unsigned arms = offer_cut(mode) ? 1 : ARMS;
    const unsigned reads = mode == UNTAPPED || mode == TRANSLATED_REPLY ? EARLY : NO_READ;
    install_aperture(slot, tap);
    for (unsigned x = 0; x < places; ++x)
        for (unsigned w = 0; w < arms; ++w) {
            const unsigned place = ordered(x, places, reverse);
            const unsigned store = ordered(w, arms, reverse);
            if (!store && !sample->sham)
                continue;
            if (!install(place, APERTURE_GAP, store, false, reads, true, mode)) {
                p->flags |= BAD_DATA;
                return false;
            }
            for (unsigned f = 0; f < PHASES; ++f) {
                const unsigned before = p->count;
                visit_at(p, (struct row){.place = place, .store = store, .slot = slot, .reads = reads,
                         .gap = tap ? index : APERTURE_GAP, .phase = ordered(f, PHASES, reverse), .mode = mode},
                         sample->delay[place]);
                if (neutral_pending || before == p->count)
                    return false;
            }
        }
    return true;
}

static void collect_aperture(struct packet *p)
{
    const bool reverse = p->profile == APERTURE_REVERSE;
    const unsigned coarse = sizeof sweep / sizeof *sweep;
    const unsigned detail = sizeof boundary / sizeof *boundary;
    accu_install_code((void *)SPS_PROBE_CODE, sps_probe_image, SPS_PROBE_BYTES);
    for (unsigned i = 0; i < sizeof aperture_slots; ++i) {
        const unsigned slot = aperture_slots[ordered(i, sizeof aperture_slots, reverse)];
        const unsigned count = coarse + (near_boundary(slot) ? detail : 0);
        for (unsigned j = 0; j < count; ++j) {
            const unsigned k = ordered(j, count, reverse);
            const struct aperture_case *const sample = k < coarse ? &sweep[k] : &boundary[k - coarse];
            if (!aperture_case(p, sample, slot, k, reverse))
                return;
        }
    }
}

static int offer_clock(const struct row *r)
{
    static const uint8_t imem[] = {89, 88, 90};
    return r->place == IMEM ? imem[r->phase % 3] : 3 + translated(r->mode);
}

static int serial_reference_correction(const struct row *r, int floor, bool allow_within_rcp_cycle)
{
    /* In the shifted sweep the earlier reference can return one RCP
       cycle later relative to the serial wire. Both the main reply and
       independent readback then move together in the recorded epoch.
       Allow a correction only when both resolve the same displacement. */
    const int offset = (serial_close(r) - floor + SPS_SERIAL_CYCLE) % SPS_SERIAL_CYCLE;
    const int shift = offset <= SPS_SERIAL_CYCLE / 2 ? offset : offset - SPS_SERIAL_CYCLE;
    const int magnitude = shift < 0 ? -shift : shift;
    if (magnitude <= 3 && (magnitude == 3 || allow_within_rcp_cycle) &&
        serial_follow(r) == (unsigned)offset)
        return shift;
    return 0;
}

static int aperture_reply_clock(const struct row *r, int floor)
{
    const bool anchor = r->slot == SPS_SERIAL_SLOT && !translated(r->mode);
    return serial_close(r) - (anchor ? 0 : serial_reference_correction(r, floor, false));
}

static void grade_aperture(struct accu_result *result, struct packet *p)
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
        else if (delay == TAP_SETTLED)
            unexpected |= (r->values[0] ^ (r->mode == STATUS_TAP ? SI_IRQ : MI_SI)) & mask;
        else if (r->slot == SPS_SERIAL_SLOT && r->place == IMEM && delay == TAP_ANCHOR)
            unexpected |= (r->values[0] ^ (r->mode == STATUS_TAP ? SI_IO_BUSY : 0)) & mask;
    }
    accu_exact(result, unexpected, 0);
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        if (offer_cut(r->mode)) {
            /* One Count reading at the SW PC bounds issue to two
               CPU clocks. Check that it encloses the predicted clock. */
            const int offer = (int)(2 * (r->values[0] - r->open[2])) - (int)half(r->open);
            const int expected = offer_clock(r);
            accu_timing_check(result, offer, expected - 1, expected);
        } else if (!register_tap(r->mode)) {
            const int shift = (serial_opening(r) + PHASES - r->phase) % 3;
            const bool anchor = r->slot == SPS_SERIAL_SLOT && !translated(r->mode);
            int floor = anchor ? serial_floor(r) : r->place == CACHED ? 2019 + r->store * CACHED_POST_SERVICE :
                        2489 + shift + r->store * SP_POST_SERVICE;
            const int close = aperture_reply_clock(r, floor);
            if (r->store && !anchor) {
                const int correction = close - serial_close(r);
                const int slot = ((int)(serial_opening(r) % SPS_SERIAL_CYCLE) + SPS_SERIAL_CYCLE +
                                  correction) % SPS_SERIAL_CYCLE;
                const int offer = slot + offer_clock(r) - (r->place == IMEM ? SPS_SERIAL_CYCLE : 0);
                /* Grade the extra serial period beyond the ambiguous
                   edge. The late guard leaves a six-clock phase group
                   beyond the last early plateau. */
                if (offer >= LATE_OFFER)
                    floor += SPS_SERIAL_CYCLE;
            }
            grade_minimum(result, close, floor);
            if (r->place == CACHED || !r->store)
                accu_timing_check(result, (close - floor) % SPS_SERIAL_CYCLE, 0, 0);
        }
    }
}
