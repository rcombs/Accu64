#define DS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.10.rdram_dpc_first_service")))
#define DS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.10.rdram_dpc_first_service")))

enum { DS_BOTH, DS_DP_ONLY, DS_SP_ONLY, DS_NEITHER };
enum { DS_COMMAND, DS_SHAM, DS_LATE, DS_STORE_SHAM, DS_LITERAL, DS_PAGE };
enum {
    DS_MAGIC = 0x44535631, /* DSV1 */
    DS_DELAY = 36,
    DS_COLOR_A = COMMAND_BASE_COLOR,
    DS_COLOR_B = COMMAND_FILL_COLOR,
};
static const uint16_t ds_gates[] DS_DATA = {176, 192, 208};
/* Include stores on both sides of each START/END pair. Use actual brackets
   to pair visits because the tap can defer the following START. */
static const uint16_t ds_writes[] DS_DATA = {152, 180, 188, 192, 196, 200, 204, 206, 208, 210, 212, 216, 224, 240};
static const uint16_t ds_outer_writes[] DS_DATA = {152, 184, 200, 208, 220, 240};
static const uint16_t ds_parked_writes[] DS_DATA = {192, 208};
static const uint16_t ds_page_gates[] DS_DATA = {120, 176, 192, 208, 276};
static const uint32_t ds_audit[] DS_DATA = {
    0xe7000000, 0, 0xff100007, COMMAND_COLOR_IMAGE, 0xed000000, 0x00020008,
    0xef300000, 0, 0xf6004000, 0,
    0xe7000000, 0, 0xf7000000, COMMAND_AUDIT_COLOR, 0xf6014000, 0x00010000,
    0xe9000000, 0,
};
enum {
    DS_TAG_BYTES = 8 + sizeof ds_audit,
    DS_GATES = sizeof ds_gates / sizeof *ds_gates,
    DS_WRITES = sizeof ds_writes / sizeof *ds_writes,
    DS_OUTER_WRITES = sizeof ds_outer_writes / sizeof *ds_outer_writes,
    DS_PARKED_WRITES = sizeof ds_parked_writes / sizeof *ds_parked_writes,
    DS_PAGE_GATES = sizeof ds_page_gates / sizeof *ds_page_gates,
    DS_LITERAL_ROWS = 10,
    DS_MARKER_ROWS = 2,
    DS_ROWS = VISITS * 2 * (4 * (DS_WRITES + 3) + 8 * (DS_OUTER_WRITES + 3) +
                               DS_GATES * (2 * (DS_PARKED_WRITES + 3) + 2 * DS_LITERAL_ROWS) +
                               DS_PAGE_GATES * 2 * 4 + 3 * DS_MARKER_ROWS),
};

struct ds_row {
    struct cross_row cross;
    uint32_t kind, clients, direction, store_address, initial, offered, backing, color, reference, guard;
    struct stamp late_write;
};
struct ds_report {
    uint32_t magic, version, count, completed, flags, stride, owner, line, h, v, control;
    uint32_t code, rsp_offer, rsp_tap, cpu_tap, cpu_start, cpu_end, cpu_demand, color_image;
    struct ds_row rows[DS_ROWS];
};
#define ds (*(struct ds_report *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct ds_row) == 236 && sizeof ds <= ACCU_probe_packet_BYTES &&
               DP_OFFSET + DS_TAG_BYTES + 4 < CPU_OFFSET, "First-service packet and command storage");

static DS_CODE void ds_stage_commands(uint32_t list, struct ds_row *row)
{
    volatile uint32_t *const words = (void *)(uintptr_t)(0xa0000000u | list);
    const bool tagged = row->kind <= DS_STORE_SHAM;
    words[-1] = OLD;
    words[0] = tagged ? 0xf7000000u : 0; /* SET_FILL_COLOR with either data word. */
    words[1] = tagged ? row->initial : 0;
    if (tagged) {
        for (unsigned i = 0; i < sizeof ds_audit / sizeof *ds_audit; ++i)
            words[2 + i] = ds_audit[i];
        words[DS_TAG_BYTES / 4] = OLD;
        volatile uint32_t *const surface = (void *)(uintptr_t)(0xa0000000u | COMMAND_COLOR_IMAGE);
        for (unsigned i = 0; i < 8; ++i)
            surface[i] = COMMAND_SENTINEL;
    } else {
        words[2] = 0xe9000000u;
        words[3] = 0;
        words[4] = OLD;
    }
    fence();
}

static DS_CODE void ds_finish(struct dip_row *work, struct ds_row *row, uint32_t list, uint32_t source)
{
    const bool dp_live = !(row->clients & DS_SP_ONLY);
    const bool sp_live = !(row->clients & DS_DP_ONLY);
    const bool tagged = row->kind <= DS_STORE_SHAM;
    const unsigned end = dp_live ? list + 8 : INC_OLD_LIST;
    work->dp_current = dp[2];
    work->dp_end = dp[1];
    work->dp_status = dp[3];
    work->sp_status = sp[4];
    work->sp_dram = sp[1];
    work->sp_len = sp[2];
    work->mi = *mi;
    if (work->dp_current != end || work->dp_end != end ||
        work->dp_status & DPC_BUSY_MASK || work->mi & MI_DP)
        work->flags |= BAD_DP;
    if ((work->sp_status & 0x10d) != 0x101 || !(work->mi & MI_SP) ||
        (sp_live ? work->sp_dram != source + 8 : !dip_address(work->sp_dram, source)))
        work->flags |= BAD_SP;

    volatile uint32_t *const words = (void *)(uintptr_t)(0xa0000000u | list);
    if (row->kind == DS_LATE) {
        row->late_write.lo = TICKS_READ();
        words[1] = row->offered;
        fence();
        row->late_write.hi = TICKS_READ();
    }
    const unsigned bytes = tagged ? DS_TAG_BYTES : 16;
    if (dp_live && !(work->flags & (BAD_CLOCK | BAD_DP))) {
        work->fullsync.lo = TICKS_READ();
        dp[1] = list + bytes;
        fence();
        work->fullsync.hi = TICKS_READ();
        do {
            const uint32_t lo = TICKS_READ(), state = *mi, hi = TICKS_READ();
            note_edge(&work->irq, lo, hi, state & MI_DP);
        } while (!work->irq.hi && TICKS_READ() - work->fullsync.lo < TIMEOUT);
        if (!work->irq.hi || dp[2] != list + bytes)
            work->flags |= BAD_DP;
    }

    work->ri_after = REG(RI_REFRESH);
    if (!(work->ri_before & work->ri_after & FIRST_REFRESH_ENABLED))
        work->flags |= BAD_CLOCK;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_HALT;
    REG(0xa4300000u) = 0x800;
    fence();
    work->ack = *mi;
    if (work->ack & (MI_SP | MI_DP))
        work->flags |= BAD_ACK;
    if (work->sp_status & 0xc)
        return;

    const unsigned dest = PGO_SP_OWNER_DEST / 4;
    const unsigned observer = work->key.observer;
    const uint32_t original = RHG_TAG_HIGH | work->key.swap, replacement = DIP_REWRITE | work->key.swap;
    work->local_value = dmem[PGO_SP_RESULT / 4];
    work->tag_hi = dmem[dest];
    work->tag_lo = dmem[dest + 1];
    work->source_word = REG(0xa0000000u | source);
    work->sham_word = REG(0xa0000000u | (source + (DIP_SHAM_OFFSET - SP_OFFSET)));
    work->errors += work->source_word != (observer == DIP_SOURCE ? replacement : original);
    work->errors += work->sham_word != (observer == DIP_SHAM && row->kind != DS_COMMAND ? row->offered : OLD);
    work->errors += work->tag_hi != (sp_live ? original : OLD) &&
                    (observer != DIP_SOURCE || work->tag_hi != replacement);
    work->errors += work->tag_lo != (sp_live ? (RHG_TAG_LOW | work->key.swap) : OLD) ||
                    dmem[dest - 1] != OLD || dmem[dest + 2] != OLD;
    if (observer == DIP_LOCAL_TAG)
        work->errors += work->local_value != OLD && work->local_value != original;
    if (observer == DIP_LOCAL_BUSY)
        work->errors += work->local_value > 1;
    if (observer == DIP_LOCAL_DRAM)
        work->errors += !dip_address(work->local_value, source);

    row->backing = words[1];
    work->errors += words[-1] != OLD || words[bytes / 4] != OLD;
    if (tagged) {
        const volatile uint32_t *const surface = (void *)(uintptr_t)(0xa0000000u | COMMAND_COLOR_IMAGE);
        row->color = surface[0];
        row->reference = surface[2];
        row->guard = surface[1];
        work->errors += row->backing != (row->kind == DS_SHAM || row->kind == DS_STORE_SHAM ? row->initial : row->offered);
        work->errors += words[0] != 0xf7000000u;
        for (unsigned i = 0; i < sizeof ds_audit / sizeof *ds_audit; ++i)
            work->errors += words[2 + i] != ds_audit[i];
        if (!dp_live) {
            work->errors += row->color != COMMAND_SENTINEL || row->reference != COMMAND_SENTINEL;
        } else {
            work->errors += row->color != row->initial &&
                            (row->kind != DS_COMMAND || row->color != row->offered);
            work->errors += row->reference != COMMAND_AUDIT_COLOR;
        }
        work->errors += row->guard != COMMAND_SENTINEL || surface[3] != COMMAND_SENTINEL ||
                        surface[4] != COMMAND_SENTINEL;
    } else {
        work->errors += words[0] || row->backing || words[2] != 0xe9000000u || words[3];
    }
    if (work->errors)
        work->flags |= BAD_DATA;
}

static DS_CODE void ds_visit(struct dip_key key, unsigned kind, unsigned clients, unsigned direction)
{
#include "rdram_dpc_first_visit.inc"
}

static DS_CODE void ds_matrix(unsigned visit, unsigned swap)
{
    struct dip_key key = {.visit = visit, .swap = swap, .probe = swap, .delay = DS_DELAY};
    for (unsigned g = 0; g < DS_GATES && !ds.flags; ++g) {
        key.gate = ds_gates[ordered(g, DS_GATES, visit)];
        for (unsigned a = 0; a < 3 && !ds.flags; ++a) {
            const unsigned clients = ordered(a, 3, visit);
            for (unsigned d = 0; d < 2 && !ds.flags; ++d) {
                const unsigned direction = ordered(d, 2, visit);
                const uint16_t *writes = ds_writes;
                unsigned count = DS_WRITES;
                if (clients == DS_SP_ONLY) {
                    writes = ds_parked_writes;
                    count = DS_PARKED_WRITES;
                } else if (key.gate != 192) {
                    writes = ds_outer_writes;
                    count = DS_OUTER_WRITES;
                }
                for (unsigned i = 0; i < count + 3 && !ds.flags; ++i) {
                    const unsigned j = ordered(i, count + 3, visit);
                    const unsigned kind = j < count ? DS_COMMAND :
                                          j == count ? DS_STORE_SHAM :
                                          j == count + 1 ? DS_LATE : DS_SHAM;
                    key.cut = j < count ? writes[j] : 208;
                    key.observer = kind == DS_COMMAND || kind == DS_STORE_SHAM ? DIP_SHAM : DIP_CPU_TAG;
                    ds_visit(key, kind, clients, direction);
                }
            }
        }
        for (unsigned a = 0; a < 2 && !ds.flags; ++a) {
            const unsigned clients = ordered(a, 2, visit) ? DS_SP_ONLY : DS_BOTH;
            for (unsigned i = 0; i < DS_LITERAL_ROWS && !ds.flags; ++i) {
                const unsigned j = ordered(i, DS_LITERAL_ROWS, visit);
                const uint8_t cuts[] = {192, 200, 208, 216, 228, 208, 208};
                key.observer = j < 5 ? DIP_CPU_STATUS : j == 5 ? DIP_SOURCE : j == 6 ? DIP_SHAM :
                               DIP_LOCAL_TAG + j - 7;
                key.cut = j < 7 ? cuts[j] : CROSS_LOCAL_CENTRAL;
                ds_visit(key, DS_LITERAL, clients, 0);
            }
        }
    }
    for (unsigned g = 0; g < DS_PAGE_GATES && !ds.flags; ++g) {
        key.gate = ds_page_gates[ordered(g, DS_PAGE_GATES, visit)];
        key.cut = key.gate;
        key.observer = DIP_CPU_TAG; /* No CPU data access until the warmed demand. */
        for (unsigned p = 0; p < 2 && !ds.flags; ++p) {
            key.probe = ordered(p, 2, visit);
            for (unsigned a = 0; a < 4 && !ds.flags; ++a)
                ds_visit(key, DS_PAGE, ordered(a, 4, visit), 0);
        }
    }
    /* The outer gates provide separated offer controls. Sample only one
       device per visit, in addition to the ordinary settling brackets. */
    key.probe = swap;
    for (unsigned i = 0; i < DS_MARKER_ROWS && !ds.flags; ++i) {
        key.gate = ds_page_gates[0];
        key.observer = DIP_LOCAL_CURRENT + ordered(i, DS_MARKER_ROWS, visit);
        key.cut = CROSS_LOCAL_CENTRAL;
        ds_visit(key, DS_LITERAL, DS_BOTH, 0);
        key.observer = DIP_CPU_STATUS;
        key.cut = 176 + 8 * ordered(i, DS_MARKER_ROWS, visit);
        ds_visit(key, DS_LITERAL, DS_BOTH, 0);
        key.gate = ds_page_gates[DS_PAGE_GATES - 1];
        key.observer = DIP_CPU_STATUS;
        key.cut = 250 + 10 * ordered(i, DS_MARKER_ROWS, visit);
        ds_visit(key, DS_LITERAL, DS_BOTH, 0);
    }
}

DS_CODE void accu_rdram_dpc_first_service(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    prepare_video();
    memset(&ds, 0, sizeof ds);
    ds.magic = DS_MAGIC;
    ds.version = 1;
    ds.count = DS_ROWS;
    ds.stride = sizeof(struct ds_row);
    ds.owner = INC_OLD_LIST;
    ds.line = LINE;
    ds.h = vi[9];
    ds.v = vi[10];
    ds.control = vi[0];
    ds.code = (uintptr_t)ACCU_SCRATCH(grant_inc_code);
    ds.rsp_offer = 4 * (accu_first_rsp_offer - accu_first_rsp);
    ds.rsp_tap = 4 * (accu_first_rsp_read - accu_first_rsp);
    const uintptr_t extra = ds.code + 4 * (accu_row_inc_end - accu_row_cpu);
    ds.cpu_tap = extra + 4 * (accu_cross_access - accu_cross_extra);
    ds.cpu_start = extra + 4 * (accu_cross_start - accu_cross_extra);
    ds.cpu_end = extra + 4 * (accu_cross_end - accu_cross_extra);
    ds.cpu_demand = ds.code + 4 * (accu_row_cpu_load - accu_row_cpu);
    ds.color_image = COMMAND_COLOR_IMAGE;
    if (!cross_install() || REG(0xa4500004u) || REG(0xa450000cu) & 0xc0000000u ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || *mi & (MI_SP | MI_DP)) {
        ds.flags = BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        dp[3] = 0x15;
        seed_row_history(ARENA, 0);
        seed_row_history(RHG_NEAR, 1);
        REG(0xa0000000u | RHG_CLEAN_PRIME) = PRIME;
        REG(0xa0000000u | DIP_PRIMER) = PRIME;
        REG(0xa0000000u | (DIP_PRIMER + 4)) = OLD;
        for (unsigned i = 0; i < (unsigned)(accu_first_rsp_end - accu_first_rsp); ++i)
            imem[i] = accu_first_rsp[i];
        fence();
        struct row settle;
        if (!align_beam(&settle))
            ds.flags |= BAD_BEAM;
        for (unsigned visit = 0; visit < VISITS && !ds.flags; ++visit)
            for (unsigned s = 0; s < 2 && !ds.flags; ++s)
                ds_matrix(visit, ordered(s, 2, visit));
    }
    if (ds.completed != ds.count)
        ds.flags |= BAD_SETUP;
    const size_t bytes = offsetof(struct ds_report, rows) + ds.count * sizeof *ds.rows;
    data_cache_hit_writeback(&ds, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, &ds, bytes);
    accu_exact(result, ds.flags, 0);
}
