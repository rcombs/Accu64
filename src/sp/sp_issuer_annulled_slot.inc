enum {
    SAL_ID = 2500, SAL_MAGIC = 0x53414c31, /* SAL1 */
    SAL_VISITS = 2, SAL_ENTRY = 2, SAL_FIRST = 4, SAL_MAX_PAIRS = 64,
    SAL_MAX_WORDS = SAL_FIRST + 2 * SAL_MAX_PAIRS + 4,
};
enum {
    SAL_SINGLE, SAL_STRAIGHT, SAL_BNE, SAL_BNEL_ANNUL, SAL_BNEL_TAKEN,
    SAL_BEQL_FAR, SAL_BNEL_BACK, SAL_MODES,
};
static const unsigned sal_pairs[] = {1, 32, 64};
enum { SAL_LENGTHS = sizeof sal_pairs / sizeof *sal_pairs,
       SAL_CELLS = ISSUERS * SAL_MODES * SAL_LENGTHS,
       SAL_ROWS = SAL_VISITS * SAL_CELLS };

struct sal_row {
    uint32_t visit, issuer, mode, pairs, words, faults;
    struct observation time;
    struct bus_state before, after;
    uint32_t ri_before, ri_after;
};
struct sal_packet {
    uint32_t magic, version, profile, expected, count, flags, elapsed;
    uint32_t entry[ISSUERS], refresh;
    struct quiet_state start, end;
    struct sal_row rows[SAL_ROWS];
};
#define SAL_PACKET (*(struct sal_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(CODE + 4 * (SAL_MAX_WORDS + 1) <= 0x800 &&
               offsetof(struct sal_packet, rows) == 100 &&
               sizeof(struct sal_row) == 120 && sizeof SAL_PACKET <= ACCU_probe_packet_BYTES,
               "SAL1 fixed issuer layout and raw packet");

static unsigned sal_program(uint32_t *program, unsigned mode, unsigned pairs)
{
    /* VR4300 User's Manual, ch. 16, BNE/BNEL/BEQL. Branch offsets are
       relative to the slot. The witness and the predicate use disjoint
       registers. Both far targets return a distinct failure witness. */
    const uint32_t jr_ra = 0x03e00008, abort_witness = 0x2402ffff;
    const uint32_t increment = 0x24420001; /* addiu v0,v0,1 */
    program[0] = jr_ra;
    program[1] = abort_witness;
    program[SAL_ENTRY] = 0x00001025; /* or v0,zero,zero */
    program[SAL_ENTRY + 1] = 0;
    const unsigned end = SAL_FIRST + pairs * (mode == SAL_SINGLE ? 1 : 2);
    for (unsigned i = SAL_FIRST; i < end;) {
        uint32_t branch;
        switch (mode) {
        case SAL_SINGLE:
            program[i++] = increment;
            continue;
        case SAL_STRAIGHT:
            branch = 0;
            break;
        case SAL_BNE:
            branch = 0x14a00001; /* bne a1,zero,PC+8 */
            break;
        case SAL_BEQL_FAR:
            branch = 0x50a00000 | (uint16_t)(end + 2 - (i + 1));
            break;
        case SAL_BNEL_BACK:
            branch = 0x54a00000 | (uint16_t)-(int)(i + 1);
            break;
        default:
            branch = 0x54a00001; /* bnel a1,zero,PC+8 */
            break;
        }
        program[i++] = branch;
        program[i++] = increment;
    }
    program[end] = jr_ra;
    program[end + 1] = 0;
    program[end + 2] = jr_ra;
    program[end + 3] = abort_witness;
    return end + 4;
}

/* A branch-likely that falls through cancels the instruction in its delay slot.
 * Treat the missing access as part of the expected bus sequence. */
static bool sal_annuls(unsigned mode)
{
    return mode == SAL_BNEL_ANNUL || mode == SAL_BEQL_FAR || mode == SAL_BNEL_BACK;
}

static void sal_capture(struct accu_result *result)
{
    (void)result;
    struct sal_packet *const p = &SAL_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(SAL_ID, p, offsetof(struct sal_packet, rows) + p->count * sizeof(struct sal_row));
}

static void sal_measure(struct sal_packet *p, struct sal_row *row)
{
    const volatile uint32_t *const ri = (const void *)0xa4700010u;
    uint32_t program[SAL_MAX_WORDS];
    row->words = sal_program(program, row->mode, row->pairs);
    const struct body body = {program, program + row->words};
    volatile uint32_t *banks[ISSUERS] = {UncachedAddr(image), local[0], local[1]};
    volatile uint32_t *const code = banks[row->issuer] + CODE / 4;
    write_code(code, body, row->words);
    sync_bus();

    if (!intact_code(code, body, row->words)) {
        row->faults |= BAD_CODE;
        return;
    }
    row->before = bus_state();
    row->ri_before = *ri;
    if (!bus_idle(row->before) || (row->ri_before & ~0x10000u) != p->refresh) {
        row->faults |= BAD_DEVICE;
        return;
    }

    const unsigned warm = row->issuer ? 0 : (row->words - SAL_ENTRY) * sizeof(uint32_t);
    const unsigned operand = row->mode == SAL_BNEL_TAKEN || row->mode == SAL_BEQL_FAR;
    sp_cpu_measure_issuer_warm(p->entry[row->issuer], warm, operand, &row->time);

    row->ri_after = *ri;
    row->after = bus_state();
    if (!bus_idle(row->after) || row->before.pc != row->after.pc ||
        row->before.start != row->after.start || row->before.end != row->after.end ||
        row->before.current != row->after.current || (row->ri_after & ~0x10000u) != p->refresh)
        row->faults |= BAD_DEVICE;
    if (!intact_code(code, body, row->words))
        row->faults |= BAD_CODE;
    const uint32_t elapsed = row->time.returned - row->time.start;

    const uint32_t sync_tail = row->time.synced - row->time.returned;
    if (row->time.value != (sal_annuls(row->mode) ? 0 : row->pairs) ||
        !elapsed || elapsed > 16384 || !sync_tail || sync_tail > 256)
        row->faults |= BAD_EXECUTION;
}

static void sal_grade(const struct sal_packet *p, unsigned visits)
{
    /* Count runs at half the VR4300 pipeline rate (§6.3.3). The
       console resolves a two-cycle cached likely branch even when
       it annuls. In either SP bank the annulled pair costs one
       15-Count instruction. Allow for the observed entry variation,
       including the backward IMEM arm's 9-Count short-run spread. */
    for (unsigned visit = 0; visit < visits; ++visit) {
        int32_t count[ISSUERS][SAL_MODES][SAL_LENGTHS];
        for (unsigned i = 0; i < SAL_CELLS; ++i) {
            const struct sal_row *const row = &p->rows[visit * SAL_CELLS + i];
            const unsigned size = row->pairs == 1 ? 0 : row->pairs == 32 ? 1 : 2;
            count[row->issuer][row->mode][size] = row->time.returned - row->time.start;
        }
        for (unsigned issuer = 0; issuer < ISSUERS; ++issuer) {
            const int32_t wrapper = issuer ? 62 : 4, twice_opcode = issuer ? 30 : 1;
            const int32_t tolerance = issuer ? 16 : 3;
            const int32_t *const single = count[issuer][SAL_SINGLE];
            const int32_t *const ordinary = count[issuer][SAL_BNE];
            const int32_t single_growth = single[2] - single[1];
            const int32_t ordinary_growth = ordinary[2] - ordinary[1];
            for (unsigned mode = 0; mode < SAL_MODES; ++mode) {
                const int32_t *const sample = count[issuer][mode];
                const int32_t slots = mode == SAL_SINGLE || (issuer && sal_annuls(mode)) ? 1 : 2;
                const int32_t growth = sample[2] - sample[1];
                const int32_t expected_growth = sal_pairs[1] * twice_opcode * slots / 2;
                for (unsigned size = 0; size < SAL_LENGTHS; ++size) {
                    const int32_t expected = wrapper + sal_pairs[size] * twice_opcode * slots / 2;
                    accu_timing_in_range(sample[size], expected - tolerance, expected + tolerance);
                }
                accu_timing_in_range(growth, expected_growth - tolerance, expected_growth + tolerance);
                if (mode != SAL_SINGLE) {
                    const int32_t from_single = (slots - 1) * twice_opcode * (int32_t)sal_pairs[1] / 2;
                    const int32_t from_ordinary = (slots - 2) * twice_opcode * (int32_t)sal_pairs[1] / 2;
                    const int32_t one_pair = (slots - 1) * twice_opcode / 2;
                    const int32_t edge_tolerance = issuer ? 12 : 2;
                    accu_timing_in_range(growth - single_growth, from_single - tolerance, from_single + tolerance);
                    accu_timing_in_range(growth - ordinary_growth, from_ordinary - tolerance, from_ordinary + tolerance);
                    accu_timing_in_range(sample[0] - single[0], one_pair - edge_tolerance, one_pair + edge_tolerance);
                }
            }
        }
    }
}

static void sal_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }

    struct sal_packet *const p = &SAL_PACKET;
    const unsigned profile = accu_test_argument();
    const unsigned visits = profile ? SAL_VISITS : 1;
    memset(p, 0, offsetof(struct sal_packet, rows));
    p->magic = SAL_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = visits * SAL_CELLS;
    p->elapsed = TICKS_READ();
    p->entry[0] = (uintptr_t)image + CODE + 4 * SAL_ENTRY;
    p->entry[1] = (uintptr_t)local[0] + CODE + 4 * SAL_ENTRY;
    p->entry[2] = (uintptr_t)local[1] + CODE + 4 * SAL_ENTRY;

    if (!accu_probe_claim_sp_video(result))
        return;
    accu_after_cleanup(sal_capture);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_DEVICE;
        goto finish;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const volatile uint32_t *const ri = (const void *)0xa4700010u;
    p->refresh = *ri & ~0x10000u;
    p->start = quiet_state();

    if (!(p->refresh & 0x20000u) || vi[9] || !quiet(p->start)) {
        p->flags = BAD_DEVICE;
        goto finish;
    }
    data_cache_hit_writeback_invalidate(image, sizeof image);
    for (unsigned visit = 0; visit < visits; ++visit) {
        const bool reverse = (visit != 0) ^ (profile == 2);
        for (unsigned i = 0; i < SAL_CELLS; ++i) {
            const unsigned cell = reverse ? SAL_CELLS - 1 - i : i;
            struct sal_row *const row = &p->rows[p->count++];
            *row = (struct sal_row){
                .visit = visit, .issuer = cell % ISSUERS,
                .mode = cell / (ISSUERS * SAL_LENGTHS),
                .pairs = sal_pairs[cell / ISSUERS % SAL_LENGTHS],
            };
            sal_measure(p, row);
            p->flags |= row->faults;
            if (row->faults & (BAD_DEVICE | BAD_CODE))
                goto finish;
        }
    }
    p->end = quiet_state();

    if (vi[9] || !quiet(p->end))
        p->flags |= BAD_DEVICE;
finish:
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        sal_grade(p, visits);
}

static const struct accu_parameter_range sal_ranges[] = {{1, 2, 1, "Full annulment sweep, forward or reverse"}};
static const struct accu_parameters sal_parameters = {.ranges = sal_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2500 = {.parameters = &sal_parameters};
