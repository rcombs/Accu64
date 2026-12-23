/* Vary the two LCR1 stores at fixed PCs. Independent operands and one-slot
 * gaps separate a Count-result dependency from the store's successor. */
enum { CRS_MAGIC = 0x43525331, CRS_FORWARD = 1, CRS_REVERSE = 2, CRS_PHASES = 6 };
enum {
    CRS_STORE_EPC = 1, CRS_STORE_RETURN = 2, CRS_STATUS = 4, CRS_RESTORE = 8, CRS_PRESET_EPC = 16,
    CRS_JR = 32, CRS_REWRITE_EPC = 64, CRS_GAP_EPC = 128, CRS_GAP_RETURN = 256,
    CRS_INDEPENDENT = 512,
    CRS_CROSSOVER = 32, CRS_GAPS = 8, CRS_JUMPS = 8, CRS_REWRITES = 2, CRS_SOURCES = 12,
    CRS_ARMS = CRS_CROSSOVER + CRS_GAPS + CRS_JUMPS + CRS_REWRITES + CRS_SOURCES,
    CRS_ROWS = CRS_ARMS * CRS_PHASES,
    CRS_GATE_COMPENSATION = CRS_PHASES - CLR_REGS % CRS_PHASES,
    CRS_BAD_TIMING = 32,
};

struct crs_live {
    struct observation clocks;
    uint32_t pre_return, origin, phase, reserved;
};

struct crs_row {
    uint32_t arm, phase, mode, flags, cycles, departure, ready_sr, reserved;
    struct observation clocks;
    uint64_t data[CLR_REGS];
};

struct crs_packet {
    uint32_t magic, version, profile, count, flags, origin, arms, status;
    uint32_t runner, handler, trap, resume, frame, live, store_epc, epc_write, store_return, return_op;
    uint32_t vector_before[2], vector_after[2], epc_before, epc_after, status_after, reserved;
    struct crs_row row[CRS_ROWS];
};

extern const uint32_t accu_crs_runner[], accu_crs_runner_end[], accu_crs_trap[], accu_crs_resume[];
extern const uint32_t accu_crs_handler[], accu_crs_handler_end[], accu_crs_preinstall[], accu_crs_epc[];
extern const uint32_t accu_crs_status_arg[], accu_crs_status[], accu_crs_restore[], accu_crs_start_store[];
extern const uint32_t accu_crs_pre_return[], accu_crs_end_store[], accu_crs_return[];

static bool crs_video_saved;
#define CRS_PACKET ((struct crs_packet *)ACCU_SCRATCH(probe_packet))
#define CRS_RUN_PC(sym) (CLR_RUNNER + 4 * ((sym) - accu_crs_runner))
#define CRS_HANDLER_PC(sym) (CLR_HANDLER + 4 * ((sym) - accu_crs_handler))
_Static_assert(sizeof(struct crs_live) == CRS_LIVE_BYTES && offsetof(struct crs_live, pre_return) == CRS_PRE_RETURN &&
               offsetof(struct crs_live, origin) == CRS_ORIGIN && offsetof(struct crs_live, phase) == CRS_PHASE &&
               sizeof(struct crs_row) == 224 && offsetof(struct crs_packet, row) == 104 &&
               sizeof(struct crs_packet) <= ACCU_probe_packet_BYTES &&
               CLR_LIVE + CRS_LIVE_BYTES < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "CRS1 fixed observer and packet layout");

static unsigned crs_mode(unsigned index)
{
    if (index < CRS_CROSSOVER)
        return index;
    index -= CRS_CROSSOVER;
    if (index < CRS_GAPS) {
        const bool second = index & 2;
        const unsigned store = second ? CRS_STORE_RETURN : CRS_STORE_EPC;
        return (index & CRS_STATUS) | (second ? CRS_GAP_RETURN : CRS_GAP_EPC) | (index & 1 ? store : 0);
    }
    index -= CRS_GAPS;
    if (index < CRS_JUMPS)
        return index | CRS_PRESET_EPC | CRS_JR;
    index -= CRS_JUMPS;
    if (index < CRS_REWRITES)
        return CRS_PRESET_EPC | CRS_REWRITE_EPC | (index ? CRS_STATUS : 0);
    index -= CRS_REWRITES;
    const unsigned context = index / 3;
    return CRS_INDEPENDENT | (1 + index % 3) |
           (context & 1 ? CRS_STATUS : 0) | (context & 2 ? CRS_PRESET_EPC : 0);
}

static void crs_install(unsigned mode)
{
    uint32_t image[CODE_MAX / sizeof(uint32_t)];
    const size_t bytes = 4 * (accu_crs_handler_end - accu_crs_handler);
    memcpy(image, accu_crs_handler, bytes);
    const unsigned epc_write = accu_crs_epc - accu_crs_handler;
    if (mode & CRS_PRESET_EPC) {
        image[accu_crs_preinstall - accu_crs_handler] = image[epc_write];
        if (!(mode & CRS_REWRITE_EPC))
            image[epc_write] = 0;
    }
    const unsigned start_store = accu_crs_start_store - accu_crs_handler;
    const unsigned end_store = accu_crs_end_store - accu_crs_handler;
    if (mode & CRS_INDEPENDENT) {
        image[start_store] = memory_instruction(0x2b, 16, 20, CLR_TAIL); /* sw s4, CLR_TAIL(s0) */
        image[end_store] = memory_instruction(0x2b, 16, 20, CLR_ERET);   /* sw s4, CLR_ERET(s0) */
    }
    if (!(mode & CRS_STORE_EPC))
        image[start_store] = 0;
    if (!(mode & CRS_STORE_RETURN))
        image[end_store] = 0;
    if (mode & CRS_STATUS)
        image[accu_crs_status - accu_crs_handler] = 0x409a6000; /* mtc0 k0, Status */
    if (mode & CRS_RESTORE)
        for (unsigned i = 0; i < CLR_REGS; ++i)
            image[accu_crs_restore - accu_crs_handler + i] = memory_instruction(0x37, 29, targets[i], 16 * i);

    /* The gap peers keep exactly the same footprint. The first swap
       delays EPC by one slot. The second uses the final sham restore
       slot to move the late Count and store one slot earlier. */
    if (mode & CRS_GAP_EPC) {
        const unsigned arg = accu_crs_status_arg - accu_crs_handler;
        image[epc_write] = image[arg];
        image[arg] = accu_crs_epc[0];
    }
    if (mode & CRS_GAP_RETURN) {
        const unsigned stamp = accu_crs_pre_return - accu_crs_handler;
        image[stamp - 1] = image[stamp];
        image[stamp] = image[stamp + 1];
        image[stamp + 1] = 0;
    }
    if (mode & CRS_JR)
        image[accu_crs_return - accu_crs_handler] = 0x02400008; /* jr s2 */
    accu_install_code((void *)CLR_HANDLER, image, bytes);
}

static void crs_cleanup(void)
{
    if (crs_video_saved) {
        crs_video_saved = false;
        accu_probe_restore_video();
    }
    restore();
}

static void crs_capture(struct accu_result *result)
{
    (void)result;
    const struct crs_packet *const p = CRS_PACKET;
    accu_probe_capture(TEST_ID, p, offsetof(struct crs_packet, row) + p->count * sizeof *p->row);
}

static bool crs_count_at(uint32_t sampled, uint32_t opening, int opening_half, int age)
{
    const int32_t lower = 2 * (int32_t)(sampled - opening) - opening_half;
    return accu_timing_overlaps(lower, lower + 1, age, age);
}

static void crs_score(struct crs_row *r, uint32_t opening)
{
    const unsigned mode = r->mode;
    const bool epc_write = !(mode & CRS_PRESET_EPC) || (mode & CRS_REWRITE_EPC);
    const bool status_write = (mode & CRS_STATUS) != 0;
    const bool early_dep = (mode & CRS_STORE_EPC) && !(mode & CRS_INDEPENDENT);
    const bool late_dep = (mode & CRS_STORE_RETURN) && !(mode & CRS_INDEPENDENT);
    const int opening_half = r->phase & 1;
    const int intermediate = 21 + epc_write + status_write + early_dep - ((mode & CRS_GAP_RETURN) != 0);
    const int total = 25 + epc_write + status_write + early_dep + late_dep;

    /* The JR delay slot and the ERET return have equal elapsed time.
       Grade the register sample and forwarded store sample separately. */
    bool pass = accu_timing_in_range(r->cycles, total, total);
    pass &= crs_count_at(r->clocks.count[2], opening, opening_half, early_dep);
    pass &= crs_count_at(r->departure, opening, opening_half, intermediate + late_dep);
    if (late_dep)
        pass &= crs_count_at(r->clocks.eret, opening, opening_half, intermediate);
    if (!pass)
        r->flags |= CRS_BAD_TIMING;
}

static void crs_measure(struct crs_packet *p, unsigned index, unsigned phase, unsigned mode)
{
    const struct arm arm = {.kind = (mode & CRS_STATUS) ? EPC_AND_STATUS : EPC_ONLY,
                            .restore = (mode & CRS_RESTORE) != 0};
    struct crs_row *const r = &p->row[p->count++];
    *r = (struct crs_row){.arm = index, .phase = phase, .mode = mode};
    struct crs_live *const live = (void *)CLR_LIVE;
    /* context seed adds sixteen clocks between the phase gate and the stamp. */
    *live = (struct crs_live){.origin = p->origin, .phase = (phase + CRS_GATE_COMPENSATION) % CRS_PHASES};
    prepare_frame();
    ((void (*)(void))CLR_RUNNER)();
    r->clocks = live->clocks;
    r->departure = live->pre_return;
    r->ready_sr = status();
    if (!frame_matches(&arm, r->data))
        r->flags |= BAD_DATA;

    const struct observation *const o = &r->clocks;
    const uint32_t quiet_sr = p->status & ~0xff01u;
    if ((o->cause & 0x8000007c) != 0x20 || o->epc != p->trap || o->return_epc != p->resume ||
            o->entry_sr != (quiet_sr | 2) || o->exit_sr != (quiet_sr | ((mode & CRS_JR) ? 2 : 0)) ||
            r->ready_sr != quiet_sr)
        r->flags |= BAD_EXCEPTION;
    /* A dependent SW may consume the opening Count one clock before the
       register's settled sample. Reconstruct the issue cut from the
       unaffected first two reads and preserve both raw store witnesses. */
    uint32_t stamp[6];
    memcpy(stamp, o->count, sizeof stamp);
    stamp[2] = stamp[0] + 4;
    const bool independent = (mode & CRS_INDEPENDENT) != 0;
    const uint32_t tail = (mode & CRS_STORE_EPC) ? (independent ? stamp[0] : stamp[2]) : 0;
    const bool late_store = (mode & CRS_STORE_RETURN) != 0;
    const bool late_valid = late_store && !independent ? r->departure - o->eret <= 1 :
                            o->eret == (late_store ? stamp[0] : 0);
    if (o->tail != tail || !late_valid)
        r->flags |= BAD_DATA;

    const uint32_t phase_stamp = stamp[2] - p->origin;
    if (!accu_count_phase_cycles(stamp, &r->cycles) ||
            2 * (phase_stamp % 3) + stamp[1] - stamp[0] - 1 != phase ||
            o->count[2] - stamp[2] > ((mode & CRS_STORE_EPC) && !independent ? 1u : 0u) ||
            o->saved - o->entry > 100 || o->count[2] - o->saved > 160 ||
            r->departure - o->count[2] > 64 || o->count[3] - r->departure > 64 ||
            o->resume != o->count[3])
        r->flags |= BAD_STAMPS;
    if (!(r->flags & BAD_STAMPS))
        crs_score(r, stamp[2]);
    p->flags |= r->flags;
    if (!(r->flags & BAD_EXCEPTION))
        accu_record_handled_exception();
}

static void crs_test(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct crs_packet *const p = CRS_PACKET;
    *p = (struct crs_packet){
        .magic = CRS_MAGIC, .version = 1, .profile = profile, .arms = CRS_ARMS,
        .status = status(), .runner = CLR_RUNNER, .handler = CLR_HANDLER, .frame = CLR_FRAME, .live = CLR_LIVE,
        .trap = CRS_RUN_PC(accu_crs_trap), .resume = CRS_RUN_PC(accu_crs_resume),
        .store_epc = CRS_HANDLER_PC(accu_crs_start_store), .epc_write = CRS_HANDLER_PC(accu_crs_epc),
        .store_return = CRS_HANDLER_PC(accu_crs_end_store), .return_op = CRS_HANDLER_PC(accu_crs_return),
    };
    accu_after_cleanup(crs_capture);
    if ((p->status & UNSUPPORTED_STATUS) ||
            accu_crs_runner_end - accu_crs_runner > CODE_MAX / 4 ||
            accu_crs_handler_end - accu_crs_handler > CODE_MAX / 4) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }
    saved.status = p->status;
    saved.epc = p->epc_before = epc();
    saved.vector[0] = p->vector_before[0] = vector[0];
    saved.vector[1] = p->vector_before[1] = vector[1];
    saved.armed = true;
    accu_on_cleanup(crs_cleanup);
    set_status(saved.status & ~0xff01u);
    accu_probe_save_video();
    crs_video_saved = true;
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
    } else {
        set_vector(0x08000000 | ((CLR_HANDLER >> 2) & 0x03ffffff), 0x401b4800); /* mfc0 k1, Count */
        accu_install_code((void *)CLR_RUNNER, accu_crs_runner, 4 * (accu_crs_runner_end - accu_crs_runner));
        for (unsigned i = 0; i < CRS_ROWS; ++i) {
            const unsigned cell = profile == CRS_REVERSE ? CRS_ROWS - 1 - i : i;
            const unsigned arm = cell / CRS_PHASES;
            const unsigned mode = crs_mode(arm);
            if (i % CRS_PHASES == 0)
                crs_install(mode);
            crs_measure(p, arm, cell % CRS_PHASES, mode);
        }
    }
    crs_cleanup();
    p->vector_after[0] = vector[0];
    p->vector_after[1] = vector[1];
    p->status_after = status();
    p->epc_after = epc();
    if (p->status_after != p->status || p->epc_before != p->epc_after ||
            memcmp(p->vector_before, p->vector_after, sizeof p->vector_before))
        p->flags |= BAD_RESTORE;
    accu_exact_scored(result, p->flags, CRS_BAD_TIMING);
}

static const struct accu_parameter_range crs_ranges[] = {
    {CRS_FORWARD, CRS_REVERSE, 1, "Warm EPC and exception-return store isolation in reciprocal orders"},
};
static const struct accu_parameters crs_parameters = {.ranges = crs_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2437 = {.parameters = &crs_parameters};

#undef CRS_PACKET
#undef CRS_RUN_PC
#undef CRS_HANDLER_PC
