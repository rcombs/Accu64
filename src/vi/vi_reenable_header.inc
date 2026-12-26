/* Keep the opening and frame store at their original PCs. The installed
   worker inserts only resident integer slots at the selected boundary. */
enum { VFH_MAGIC = 0x56464831, VFH_ALT = 0x60, VFH_STATES = 4 };
enum { VFH_ALIAS, VFH_COLD, VFH_RESIDENT = VRC_HEADER_RESIDENT };
static const uint8_t vfh_header_gaps[] = {0, 1, 2, 4, 8, 10, 12, 14, 16};
static const uint8_t vfh_demand_gaps[] __attribute__((section(".rodata.vfh_demand_gaps"))) = {0, 1, 2, 3, 4, 6, 8};
enum {
    VFH_HEADER_CELLS = sizeof vfh_header_gaps,
    VFH_ALIAS_CELLS = sizeof vfh_demand_gaps - 1,
    VFH_COLD_CELLS = sizeof vfh_demand_gaps,
    VFH_ROWS = (VFH_HEADER_CELLS + VFH_ALIAS_CELLS + VFH_COLD_CELLS + 2) * VFH_STATES * PHASES,
};

struct vfh_row {
    struct vrc_row base;
    struct vrc_next next;
    uint32_t dirty, header_gap, demand_gap, kind, demand_phase;
};

struct vfh_packet {
    struct vrc_header h;
    uint32_t frame_store, second_store;
    struct vfh_row row[VFH_ROWS];
};

_Static_assert(offsetof(struct vfh_packet, row) == 68 && sizeof(struct vfh_row) == 236 &&
               REUSE_OFFSET + sizeof(struct vfh_packet) <= ACCU_probe_packet_BYTES &&
               VRC_NEXT + sizeof(struct vrc_next) == VRC_HEADER_MASK && VRC_HEADER_KIND == VRC_HEADER_MASK + 4 &&
               VRC_HEADER_KIND + 4 <= VRC_VICTIM &&
               VRC_VICTIM + VFH_ALT + 16 <= VRC_FRAME && VICTIM / 0x800 == (VICTIM + VFH_ALT) / 0x800,
               "VFH1 packet and independent demand index");

extern const uint32_t vrc_warm_limit[], vrc_prime[], vrc_after_header[], vrc_record[], vrc_record_demand[], vrc_tags[];
extern const uint32_t vrc_header_pre[], vrc_header_prime[], vrc_header_post[], vrc_header_post_return[];
extern const uint32_t vrc_header_load[], vrc_header_end[];

static void vfh_branch(uintptr_t from, uintptr_t to, uint32_t instruction)
{
    const uint32_t branch = (instruction & 0xffff0000u) | (uint16_t)(((intptr_t)to - (intptr_t)from) / 4 - 1);
    accu_install_code((void *)from, &branch, sizeof branch);
}

static bool vfh_install(const struct vfh_row *r)
{
    static const uint32_t padding[16];
    const unsigned header_bytes = 4 * r->header_gap, demand_bytes = 4 * r->demand_gap;
    const unsigned shift = header_bytes + demand_bytes;
    const uintptr_t second = code_at(vrc_header_tail), demand = code_at(vrc_reload);
    const uintptr_t compact_end = code_at(vrc_reuse_entry) + shift;
    const uintptr_t helpers = (compact_end + 31) & ~(uintptr_t)31;
    const unsigned helper_bytes = (vrc_header_end - vrc_header_pre) * 4;
    const unsigned bytes = helpers + helper_bytes - (uintptr_t)CODE;
    const bool mixed = r->dirty == 1 || r->dirty == 2;
    if (bytes > ACCU_cache_pressure_code_BYTES)
        return false;

    /* The Count gate and its jump target are in the fixed prefix.
       Relocate the one header exit that crosses the second insertion.
       Both ends of each other compact branch move together. */
    accu_install_code(CODE, vrc_image, second - (uintptr_t)CODE);
    if (header_bytes)
        accu_install_code((void *)second, padding, header_bytes);
    accu_install_code((void *)(second + header_bytes), vrc_header_tail, demand - second);
    if (demand_bytes)
        accu_install_code((void *)(demand + header_bytes), padding, demand_bytes);
    accu_install_code((void *)(demand + shift), vrc_reload, code_at(vrc_reuse_entry) - demand);
    if (helpers != compact_end)
        accu_install_code((void *)compact_end, padding, helpers - compact_end);
    accu_install_code((void *)helpers, vrc_header_pre, helper_bytes);

    const uint32_t warm = (vrc_warm_limit[0] & 0xffff0000u) | bytes;
    accu_install_code((void *)code_at(vrc_warm_limit), &warm, sizeof warm);
    if (demand_bytes)
        vfh_branch(code_at(vrc_after_header) + header_bytes, code_at(vrc_record) + shift, vrc_after_header[0]);
    if (mixed || r->kind != VFH_ALIAS) {
        vfh_branch(code_at(vrc_before_prime), helpers, 0x10000000u);
        vfh_branch(helpers + (vrc_header_prime - vrc_header_pre) * 4, code_at(vrc_prime), 0x10000000u);
    }
    if (r->kind != VFH_ALIAS) {
        accu_install_code((void *)(demand + shift), vrc_header_load, 4);
        vfh_branch(code_at(vrc_record_demand) + shift, helpers + (vrc_header_post - vrc_header_pre) * 4, 0x10000000u);
        vfh_branch(helpers + (vrc_header_post_return - vrc_header_pre) * 4, code_at(vrc_tags) + shift, 0x10000000u);
    }
    return true;
}

static void vfh_plan(struct vfh_row *r, unsigned visit)
{
    unsigned cell = visit / (VFH_STATES * PHASES);
    const unsigned dirty = visit / PHASES % VFH_STATES;
    *r = (struct vfh_row){.base = {.arm = 2 + (dirty == 3), .stage = AFTER_DEMAND, .phase = visit % PHASES},
                          .dirty = dirty};
    if (cell < VFH_HEADER_CELLS) {
        r->header_gap = vfh_header_gaps[cell];
    } else if ((cell -= VFH_HEADER_CELLS) < VFH_ALIAS_CELLS) {
        r->demand_gap = vfh_demand_gaps[cell + 1];
    } else if ((cell -= VFH_ALIAS_CELLS) < VFH_COLD_CELLS) {
        r->kind = VFH_COLD;
        r->demand_gap = vfh_demand_gaps[cell];
    } else {
        r->kind = VFH_RESIDENT;
        r->demand_gap = cell == VFH_COLD_CELLS ? 0 : vfh_demand_gaps[VFH_COLD_CELLS - 1];
    }
}

static bool vfh_measure(struct accu_result *result, const struct vrc_header *h, struct vfh_row *r)
{
    struct vrc_row *const base = &r->base;
    const bool independent = r->kind != VFH_ALIAS;
    uint32_t *const output = (void *)h->dest[1];
    uint32_t *const victim = (void *)h->victim;
    uint32_t *const alt = victim + VFH_ALT / sizeof *victim;
    reset_lines(victim, output, r->dirty, false);
    if (independent) {
        data_cache_hit_writeback_invalidate(alt, 16);
        *(volatile uint32_t *)UncachedAddr(alt) = ALT_WORD;
    }
    *WORK = (struct vrc_work){.dest = (uintptr_t)output, .origin = h->origin, .phase = base->phase,
                             .stop = AFTER_DEMAND, .dirty = r->dirty == 3, .seed = SEED};
    *NEXT = (struct vrc_next){.addr = independent ? (uintptr_t)alt : 0};
    volatile uint32_t *const header = (void *)((uintptr_t)WORK + VRC_HEADER_MASK);
    header[0] = r->dirty;
    header[1] = r->kind;
    /* A cold reverse opener with BANK zero extended the header even
       with refresh disabled. Match the rising-BANK setup across arms. */
    if (!vfh_install(r) || !capture_visit(result, base, h->code, 0, true))
        return false;
    r->next = *NEXT;

    if (!check_tags(base, true, independent, false))
        base->flags |= BAD_TAG;
    if (!check_clock_cuts(base))
        base->flags |= BAD_PHASE;
    const uint32_t *const header_close = base->work.cuts[0];
    const unsigned half = header_close[1] - header_close[0] - 1;
    /* The two Count reads are three CPU clocks apart (VR4300 §6.3.3).
       ADDIU, branch, delay slot and runway precede the demand issue. */
    r->demand_phase = (2 * ((header_close[0] - h->origin) % 3) + half + 7 + r->demand_gap) % PHASES;

    if (independent) {
        const uint32_t expected = tag((uintptr_t)alt);
        const uint32_t pre = r->next.pre & 0x0fffffc0u;
        if ((r->kind == VFH_RESIDENT ? pre != expected : (pre & 0xc0) != 0) ||
            (r->next.post & 0x0fffffc0u) != expected)
            base->flags |= BAD_TAG;
        if (r->next.backing != ALT_WORD)
            base->flags |= BAD_DATA;
    }
    if (base->work.word != (independent ? ALT_WORD : SEED) ||
        base->work.backing[0] != SEED || base->work.backing[1] != SEED)
        base->flags |= BAD_DATA;

    data_cache_hit_writeback_invalidate(victim, 32);
    data_cache_hit_writeback_invalidate(output - 2, 32);
    const volatile uint32_t *const logged = UncachedAddr(output);
    for (unsigned i = 0; i < 5; ++i) {
        base->output[i] = logged[i];
        if (base->output[i] != (i < 4 ? SEED : UNWRITTEN))
            base->flags |= BAD_DATA;
    }
    return true;
}

static void vfh_score(struct accu_result *result, const struct vfh_row *r)
{
    /* Clean header costs after subtracting the runway, indexed by
       sampled spacing and opening residue. The measured early limits
       below grade the two cuts without assuming an internal tail. */
    static const uint8_t clean[17][3] = {
        [0] = {86, 85, 84}, [1] = {85, 84, 83}, [2] = {84, 83, 83},
        [4] = {85, 84, 83}, [8] = {84, 83, 83}, [10] = {85, 84, 83},
        [12] = {84, 83, 84}, [14] = {84, 83, 83}, [16] = {85, 84, 83},
    };
    const struct vrc_row *const base = &r->base;
    const unsigned phase = base->phase % 3;
    unsigned header = clean[r->header_gap][phase] + r->header_gap;
    const unsigned early_header = 96 - (phase == 1);
    /* The +8 store evicts the higher-address victim. The other
       allocation evicts the lower-address victim before the LW. */
    if ((r->dirty & 2) && header < early_header)
        header = early_header;
    const unsigned unpadded = (base->phase + header + 7) % PHASES;
    const unsigned issue = (unpadded + r->demand_gap) % PHASES;
    unsigned demand = 43 + (issue % 3 == 1);
    const unsigned early_demand = 46 + (unpadded % 3 == 1) - r->demand_gap;
    if ((r->dirty & 1) && demand < early_demand)
        demand = early_demand;
    if (r->kind == VFH_RESIDENT)
        demand = 10;
    demand += r->demand_gap;

    accu_timing_check(result, base->clocks[0], header, header);
    accu_timing_check(result, r->demand_phase, issue, issue);
    accu_timing_check(result, base->clocks[1], demand, demand);
}

static void header_test(struct accu_result *result, unsigned selector)
{
    struct vfh_packet *const p = (void *)((uint8_t *)PACKET + REUSE_OFFSET);
    struct vrc_header *const h = &p->h;
    const uint32_t start = TICKS_READ();
    const bool prepared = prepare(result, h, selector, false);
    h->magic = VFH_MAGIC;
    h->stride = sizeof(struct vfh_row);
    p->frame_store = code_at(vrc_first_store) + 4;
    p->second_store = code_at(vrc_header_tail);
    if (prepared) {
        for (unsigned i = 0; i < VFH_ROWS; ++i) {
            struct vfh_row *const r = &p->row[h->count++];
            vfh_plan(r, selector & 1 ? VFH_ROWS - i - 1 : i);
            if (!vfh_measure(result, h, r)) {
                h->flags |= BAD_SETUP;
                break;
            }
            h->flags |= r->base.flags;
        }
        accu_refresh_cleanup(result);
    }
    if (result_ready(result, h->flags))
        for (unsigned i = 0; i < h->count; ++i)
            vfh_score(result, &p->row[i]);
    h->elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, p, offsetof(struct vfh_packet, row) + h->count * sizeof p->row[0]);
}
