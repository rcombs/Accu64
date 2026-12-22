#define MIX_DEPTH_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.145.rdp_mixed_refill_depth")))

enum {
    MIX_DEPTH_MAGIC = 0x4d435232, /* MCR2 */
    MIX_DEPTH_ID = 1537,
    MIX_COLOR_OTHER = (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_mixed_refill_color_OFFSET + 32,
    MIX_DEPTH_ARMS = 2 * 2 * 2 * 2 * MIX_MODES,
    MIX_NO_Z = MIX_MODE_LO & ~(SOM_Z_COMPARE | SOM_Z_WRITE),
};

struct mix_depth_row {
    struct mix_row work;
    uint32_t placement, z;
};

struct mix_depth_packet {
    struct mix_header header;
    uint32_t color_other, no_z, draws;
    struct mix_depth_row rows[VISITS * MIX_DEPTH_ARMS];
};

#define mix_depth_report (*(struct mix_depth_packet *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(mixed_refill_color, PRESS_PIXELS * 2 + 64, 32);
ACCU_SCRATCH_BEFORE(mixed_refill_color, cache_pressure_code);
ACCU_SCRATCH_BEFORE(mixed_refill_color, isolated_fill_live);
ACCU_SCRATCH_BEFORE(mixed_refill_color, probe_packet);
_Static_assert(MIX_COLOR_OTHER + PRESS_PIXELS * 2 + 32 < 0x400000 &&
               (MIX_COLOR_OTHER & 0xffff) == (PRESS_COLOR & 0xffff) &&
               offsetof(struct mix_depth_packet, rows) == 120 &&
               sizeof(struct mix_depth_row) == 1336 &&
               sizeof mix_depth_report + 64 <= ACCU_probe_packet_BYTES,
               "MCR2 color placement and mailbox");

static MIX_DEPTH_CODE void mix_depth_trial(struct mix_depth_row *r)
{
    mix_trial_at(&r->work, r->placement ? MIX_COLOR_OTHER : PRESS_COLOR, r->z, false);
}

/* Depth reads and CPU refills both reach RAM. Change the placement of the depth
 * surface to vary their address relationship without changing the draw. */
static MIX_DEPTH_CODE void raster_mixed_refill_depth(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct mix_depth_packet *const p = &mix_depth_report;
    struct mix_header *const header = &p->header;
    *p = (struct mix_depth_packet){
        .header = mix_header(MIX_DEPTH_MAGIC, VISITS * MIX_DEPTH_ARMS, sizeof(struct mix_depth_row)),
        .color_other = MIX_COLOR_OTHER, .no_z = MIX_NO_Z, .draws = PRESS_DRAWS,
    };
    if (!mix_prepare(header, false)) {
        header->errors = BAD_SETUP;
        goto done;
    }

    uint32_t command_hash[2] = {0}, color_hash[2] = {0}, depth_hash[2][2] = {{0}};
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned ordinal = 0; ordinal < MIX_DEPTH_ARMS; ++ordinal) {
            const unsigned arm = visit ? MIX_DEPTH_ARMS - 1 - ordinal : ordinal;
            const unsigned setting = arm / MIX_MODES;
            struct mix_depth_row *const r = &p->rows[header->completed++];
            *r = (struct mix_depth_row){
                .work = {.visit = visit, .mode = arm % MIX_MODES, .draw = setting & 1,
                         .visible = setting >> 1 & 1},
                .z = setting >> 2 & 1, .placement = setting >> 3,
            };
            mix_depth_trial(r);
            struct mix_row *const w = &r->work;
            if (!w->errors) {
                uint32_t *const list = &command_hash[w->draw];
                uint32_t *const color = &color_hash[w->draw];
                uint32_t *const depth = &depth_hash[w->draw][r->z];
                if ((*list && *list != w->command_hash) || (*color && *color != w->color_hash) ||
                    (*depth && *depth != w->depth_hash))
                    w->errors |= BAD_PAIR;
                *list = w->command_hash;
                *color = w->color_hash;
                *depth = w->depth_hash;
            }
            header->errors |= w->errors;
            if (w->errors & (BAD_SETUP | BAD_ORDER))
                goto done;
        }
done:
    if (raster_hash(UncachedAddr(pressure_ram(PRESS_SCAN)), PRESS_PIXELS / 2) != header->scan_hash)
        header->errors |= BAD_RENDER;

    C0_WRITE_STATUS(status);
    accu_probe_capture(MIX_DEPTH_ID, p,
                      offsetof(struct mix_depth_packet, rows) + header->completed * sizeof(struct mix_depth_row));
    accu_exact(result, header->errors ? header->errors : header->count - header->completed, 0);
}

#undef MIX_DEPTH_CODE
