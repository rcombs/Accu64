/* Rotate all four data operations together. No observer runs at
   the seam. The straight and taken unrolled arms share the same
   PCs, trip counter and data addresses. */
enum { SML_ROT_LOOP, SML_ROT_STRAIGHT, SML_ROT_TAKEN };
enum {
    SML_ROT_TRIPS = 10, SML_ROT_EXIT_TRIPS = 9, SML_ROT_QUIET_TRIPS = 4, SML_ROT_SEAM_TRIP = 2,
    SML_ROT_ORIGINAL_AGE = 1956, SML_ROT_ALU_COUNT = 15,
    SML_ROT_ENTRY_AGE = 2784, SML_ROT_EXIT_AGE = 300,
    SML_ROT_WORDS = SCR_BODY_BYTES / 4 + (SML_ROT_TRIPS - 1) * SML_TRIP,
};

struct sml_rot_case {
    uint16_t age;
    uint8_t phase, rotation, kind, count;
};
struct sml_rot_variant {
    uint8_t rotation, kind, spaced, reserved;
};

extern const uint32_t sml_rot_branch[];

_Static_assert((sizeof(struct sml_row) + sizeof(struct sml_rot_variant)) * SML_ROWS +
               offsetof(struct sml_packet, rows) <= ACCU_probe_packet_BYTES &&
               (SCR_IMEM & 0xfff) + 4 * SML_ROT_WORDS <= 0x1000 &&
               SML_LW2 + 1 + 2 < SML_TRIP - 3,
               "SML1 rotation packets and unrolled IMEM body");

static struct sml_rot_variant *sml_rot_variants(struct sml_packet *p)
{
    return (void *)&p->rows[p->expected];
}

static void sml_rot_add(struct sml_rot_case *visits, unsigned *n, struct sml_rot_case c)
{
    if (visits)
        visits[*n] = c;
    ++*n;
}

static unsigned sml_rot_schedule(struct sml_rot_case *visits, unsigned profile)
{
    const bool seam = profile == SML_ROT_SEAM_FORWARD || profile == SML_ROT_SEAM_REVERSE;
    const bool ends = profile == SML_ROT_ENDS_FORWARD || profile == SML_ROT_ENDS_REVERSE;
    unsigned n = 0;
    for (unsigned kind = seam ? SML_ROT_STRAIGHT : SML_ROT_LOOP;
         kind <= (seam ? SML_ROT_TAKEN : SML_ROT_LOOP); ++kind)
        for (unsigned rotation = 0; rotation <= 2; ++rotation) {
            for (unsigned phase = 0; phase < SCR_PHASES; ++phase)
                sml_rot_add(visits, &n, (struct sml_rot_case){sml_ages[0], phase, rotation, kind, SML_ROT_QUIET_TRIPS});
            if (ends) {
                for (int offset = -4; offset <= 4; ++offset)
                    for (unsigned phase = 2; phase < SCR_PHASES; phase += 3) {
                        const int entry = SML_ROT_ENTRY_AGE - (int)rotation * SML_ROT_ALU_COUNT;
                        sml_rot_add(visits, &n, (struct sml_rot_case){entry + offset, phase, rotation, kind, SML_ROT_TRIPS});
                        sml_rot_add(visits, &n, (struct sml_rot_case){SML_ROT_EXIT_AGE + offset, phase,
                                                                     rotation, kind, SML_ROT_EXIT_TRIPS});
                    }
                continue;
            }
            for (unsigned band = 0; band <= (rotation != 0); ++band) {
                /* Extend the translated unrolled sweeps one Count later
                   to include the trailing side of the moved opening. */
                const int center = SML_ROT_ORIGINAL_AGE - (int)(band * rotation) * SML_ROT_ALU_COUNT + (seam && band);
                const int radius = seam ? 2 : 4;
                for (int offset = -radius; offset <= radius; ++offset)
                    for (unsigned phase = 0; phase < SCR_PHASES; ++phase)
                        if (phase % 3 == 2 || (!seam && !offset))
                            sml_rot_add(visits, &n, (struct sml_rot_case){center + offset, phase, rotation, kind, SML_ROT_TRIPS});
            }
        }
    return n;
}

static void sml_rot_operations(uint32_t *trip, unsigned rotation, bool spaced)
{
    trip[SML_SW1 + rotation] = sml_slots[0];
    trip[SML_SW2 + rotation + spaced] = sml_slots[1];
    trip[SML_LW1 + rotation + spaced] = sml_slots[2];
    trip[SML_LW2 + rotation + spaced] = sml_slots[3];
}

static void sml_rot_measure(struct sml_packet *p, struct sml_row *row, struct sml_rot_case c)
{
    const bool spaced = p->header.profile == SML_ROT_SPACED_FORWARD || p->header.profile == SML_ROT_SPACED_REVERSE;
    struct sml_rot_variant *const variant = &sml_rot_variants(p)[p->complete - 1];
    *variant = (struct sml_rot_variant){c.rotation, c.kind, spaced, 0};
    row->run = (struct scs_row){.pc = SCR_IMEM, .phase = c.phase, .source = SML_SOURCE,
                                .count = c.count, .arm = SML_MIXED};
    row->age = c.age;
    row->length = c.count == SML_ROT_QUIET_TRIPS ? UINT32_MAX : 1;

    uint32_t code[SML_ROT_WORDS];
    const unsigned tail = SCR_BODY_BYTES / 4 - SML_PREFIX - SML_TRIP;
    unsigned words = SCR_BODY_BYTES / 4;
    if (c.kind == SML_ROT_LOOP) {
        memcpy(code, sml_body, SCR_BODY_BYTES);
        sml_rot_operations(code + SML_PREFIX, c.rotation, spaced);
    } else {
        memcpy(code, sml_body, 4 * SML_PREFIX);
        uint32_t *trip = code + SML_PREFIX;
        for (unsigned i = 0; i < c.count; ++i, trip += SML_TRIP) {
            memcpy(trip, sml_body + SML_PREFIX, 4 * SML_TRIP);
            trip[SML_TRIP - 2] = c.kind == SML_ROT_TAKEN && i == SML_ROT_SEAM_TRIP ?
                                 *sml_rot_branch : trip[SML_TRIP - 1];
            sml_rot_operations(trip, c.rotation, spaced);
        }
        memcpy(trip, sml_body + SML_PREFIX + SML_TRIP, 4 * tail);
        words = (trip - code) + tail;
    }
    sml_execute(p, row, code, words);
}

static void sml_rot_run(struct sml_packet *p)
{
    struct sml_rot_case cases[SML_ROWS];
    if (p->expected > SML_ROWS) {
        p->expected = 0;
        p->header.flags |= SCR_BAD_SETUP;
        return;
    }
    sml_rot_schedule(cases, p->header.profile);
    const bool reverse = (p->header.profile - SML_ROT_FORWARD) & 1;
    for (unsigned i = 0; i < p->expected; ++i) {
        struct sml_row *const row = &p->rows[p->complete++];
        sml_rot_measure(p, row, cases[reverse ? p->expected - 1 - i : i]);
        p->header.flags |= row->run.flags;
    }
}

static void sml_rot_capture(struct accu_result *result)
{
    struct sml_packet *const p = &SML_PACKET;
    struct sml_rot_variant *const variants = sml_rot_variants(p);
    if (p->complete != p->expected)
        p->header.flags |= SCR_BAD_SETUP;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct sml_row *const row = &p->rows[i];
        if (row->run.flags)
            continue;
        if (!sml_clock(row, variants[i].spaced, false)) {
            row->run.flags |= LOCAL_BAD_FIT;
        } else {
            const int quiet = 2 * sml_quiet(&row->run);
            const bool edge_free = row->length == UINT32_MAX;
            /* Require one physically bracketed rising edge in each
               active train, even if the stall adds three CPU clocks. */
            if (edge_free ? row->next_edge[0] <= quiet :
                row->next_edge[1] >= quiet || row->next_edge[0] + row->period_lo <= quiet + 6)
                row->run.flags |= SPA_BAD_APERTURE;
            else
                row->stalls[0] = edge_free ? 1 : 3; /* Bits for 0 and 3 CPU clocks. */
        }
        p->header.flags |= row->run.flags;
    }
    spa_finish(&p->header, result);
    if (!p->header.flags && result->kind != ACCU_FAULT)
        for (unsigned i = 0; i < p->complete; ++i) {
            const struct sml_row *const row = &p->rows[i];
            const int extra = (int)row->run.clocks - sml_quiet(&row->run);
            const int expected = extra == 3 && (row->stalls[0] & 2) ? 3 : 0;
            accu_timing_check(result, extra, expected, expected);
        }
    memmove(&p->rows[p->complete], variants, p->complete * sizeof *variants);
    accu_probe_capture(PROBE_ID, p, offsetof(struct sml_packet, rows) +
                       p->complete * (sizeof p->rows[0] + sizeof *variants));
}
