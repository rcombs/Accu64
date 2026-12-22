#define IRB_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.113.integer_backedge")))
#define IRB_DATA __attribute__((section(".rodata.accu64.after_scopes.final.113.integer_backedge")))

enum {
    IRB_MAGIC = 0x49524231, /* IRB1 */
    IRB_RECURRENCES = 3, IRB_OFFSETS = 2, IRB_SPILLS = 2, IRB_ADVANCES = 2,
    IRB_SINGLE_BODY = 0, IRB_TWO_BODIES, IRB_PATHS,
    IRB_LENGTHS = 2,
};

static const uint8_t irb_factor_masks[] IRB_DATA = {0, 1, 4};
static const struct irb_masks { uint8_t even, odd; } irb_pair_masks[] IRB_DATA = {
    {0, 0}, {4, 0}, {0, 1}, {4, 1}, {0, 2}, {4, 2},
};
enum {
    IRB_REGULAR_FACTOR_ROWS = sizeof irb_factor_masks * IRB_RECURRENCES * IRB_SPILLS * IRB_OFFSETS,
    IRB_FACTOR_ROWS = IRB_REGULAR_FACTOR_ROWS + sizeof irb_factor_masks * IRB_OFFSETS,
    IRB_PAIR_SETS = sizeof irb_pair_masks / sizeof irb_pair_masks[0] * IRB_ADVANCES * IRB_PATHS,
    IRB_VISIT_ROWS = IRB_FACTOR_ROWS + IRB_LENGTHS * IRB_PAIR_SETS,
    IRB_ROWS = RRP_VISITS * IRB_VISIT_ROWS,
};

struct irb_row {
    struct rrp_row timing;
    uint32_t group, path, offset, spill_io, odd_alias;
    uint32_t odd_before[DCT_ACTIVE_LINES], odd_after[DCT_ACTIVE_LINES];
};
struct irb_packet {
    uint32_t magic, version, complete, flags, stride, visit_rows;
    uint32_t demand, alias, scan, spill, live, code, loop, middle, runway, consumer, tail, backedge;
    uint32_t records, record_stride, line, scan_hash;
    uint32_t close, second_loop, second_backedge, paired_close;
    struct irb_row rows[IRB_ROWS];
};
_Static_assert(offsetof(struct irb_packet, rows) == 104 && sizeof(struct irb_row) == 272 &&
               sizeof(struct irb_packet) <= RRP_LIVE_DELTA &&
               (ACCU_integer_backedge_code_OFFSET - ACCU_fill_end_code_OFFSET) % 0x4000 == 0,
               "The backedge packet leaves the original tag observer indices free");

extern const uint32_t irb_image[], irb_end[], irb_loop[], irb_middle[], irb_runway[], irb_last[];
extern const uint32_t irb_consumer[], irb_backedge[], irb_close[], irb_timeout[], irb_code_end[];
extern const uint32_t irb_middle_transfer[], irb_last_witness[];

static IRB_CODE void irb_configure(struct irb_row *row, unsigned visit, unsigned cell)
{
    struct rrp_row *const r = &row->timing;
    struct dti_row *const d = &r->rso.dti;
    r->rso.launch = DCT_LAUNCH;
    r->rso.independent = 1;
    d->visit = visit;
    if (cell < IRB_FACTOR_ROWS) {
        r->records = DCT_RECORDS;
        if (cell < IRB_REGULAR_FACTOR_ROWS) {
            r->recurrence = cell % IRB_RECURRENCES;
            cell /= IRB_RECURRENCES;
            row->spill_io = cell % IRB_SPILLS;
            cell /= IRB_SPILLS;
        } else {
            /* One more recurrence slot lets the register-only arm
               match the warm period of the two-NOP spill control. */
            r->recurrence = IRB_RECURRENCES;
            cell -= IRB_REGULAR_FACTOR_ROWS;
        }
        row->offset = DCT_FP_OFFSET * (cell % IRB_OFFSETS);
        d->profile = cell / IRB_OFFSETS;
        d->alias = irb_factor_masks[d->profile];
        row->odd_alias = d->alias;
    } else {
        cell -= IRB_FACTOR_ROWS;
        row->group = 1;
        r->records = cell / IRB_PAIR_SETS ? DCT_RECORDS : 2;
        cell %= IRB_PAIR_SETS;
        r->recurrence = 1;
        row->spill_io = 1;
        row->path = cell % IRB_PATHS;
        cell /= IRB_PATHS;
        d->gaps = cell % IRB_ADVANCES;
        d->profile = cell / IRB_ADVANCES;
        d->alias = irb_pair_masks[d->profile].even;
        row->odd_alias = irb_pair_masks[d->profile].odd;
    }
}

static inline uint16_t irb_displacement(unsigned branch, unsigned target)
{
    return (uint16_t)((int)target - (int)branch - 1);
}

static IRB_CODE void irb_install(uint32_t *code, const struct irb_row *row)
{
    const struct rrp_row *const r = &row->timing;
    uint32_t image[ACCU_integer_backedge_code_BYTES / sizeof *code];
    memcpy(image, irb_image, sizeof image);
    const unsigned loop = irb_loop - irb_image;
    const unsigned last = irb_last - irb_image;
    const unsigned consumer = irb_consumer - irb_image;
    const unsigned branch = irb_backedge - irb_image;
    const unsigned close = irb_close - irb_image;
    const unsigned target = loop - r->recurrence;
    rso_patch_body(image, last, consumer, r->rso.dti.gaps, false);
    image[loop] = (image[loop] & 0xffff0000u) | row->offset;
    if (!row->spill_io) {
        image[loop + 1] = 0x02805825u; /* OR t3,s4,zero. Preserve the spill checksum. */
        image[loop + 2] = 0;
    }
    image[irb_middle - irb_image] = rrp_integer_words.middle_load;
    image[irb_middle_transfer - irb_image] = rrp_integer_words.middle_move;
    image[last - r->rso.dti.gaps] = rrp_integer_words.last_load;
    image[consumer] = rrp_integer_words.independent_move;
    image[irb_last_witness - irb_image] = rrp_integer_words.last_store;

    const uint32_t branch_op = image[branch] & 0xffff0000u;
    image[branch] = branch_op | irb_displacement(branch, target);
    if (row->path == IRB_TWO_BODIES) {
        /* The first BNE falls through its original delay slot, then one
           NOP. The second copy takes the real backedge between pairs.
           Keep a closing MFC0 directly after the last delay slot. */
        const unsigned extra = close - loop + 1;
        memmove(image + close + extra, image + close,
                (irb_code_end - irb_close) * sizeof *image);
        image[close] = 0;
        memcpy(image + close + 1, image + loop, (close - loop) * sizeof *image);
        image[branch] = 0x14000000u | irb_displacement(branch, target); /* BNE zero,zero */
        image[branch + extra] = branch_op | irb_displacement(branch + extra, target);
        const unsigned timeout = irb_timeout - irb_image;
        image[timeout] = (image[timeout] & 0xffff0000u) | (uint16_t)(image[timeout] + extra);
    }
    accu_install_code(code, image, sizeof image);
}

static IRB_CODE void integer_refill_backedge(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct irb_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct rso_observer *const live = (void *)(ACCU_SCRATCH(probe_packet) + RRP_LIVE_DELTA);
    uint32_t *const code = (void *)ACCU_SCRATCH(integer_backedge_code);
    uint32_t *const scan = (void *)ACCU_SCRATCH(timed_scanout);
    const unsigned extra = irb_close - irb_loop + 1;
    *p = (struct irb_packet){
        .magic = IRB_MAGIC, .version = 1, .stride = sizeof(struct irb_row), .visit_rows = IRB_VISIT_ROWS,
        .demand = PhysicalAddr(ACCU_SCRATCH(cop1_cache_window) + DCT_TARGET_OFFSET),
        .scan = PhysicalAddr(scan), .spill = DCT_SPILL, .live = (uintptr_t)live, .code = (uintptr_t)code,
        .loop = (uintptr_t)(code + (irb_loop - irb_image)),
        .middle = (uintptr_t)(code + (irb_middle - irb_image)),
        .runway = (uintptr_t)(code + (irb_runway - irb_image)),
        .consumer = (uintptr_t)(code + (irb_consumer - irb_image)),
        .backedge = (uintptr_t)(code + (irb_backedge - irb_image)),
        .close = (uintptr_t)(code + (irb_close - irb_image)),
        .second_loop = (uintptr_t)(code + (irb_loop - irb_image) + extra),
        .second_backedge = (uintptr_t)(code + (irb_backedge - irb_image) + extra),
        .paired_close = (uintptr_t)(code + (irb_close - irb_image) + extra),
        .records = DCT_RECORDS, .record_stride = DCT_STRIDE, .line = DCT_BEAM,
    };
    p->alias = p->demand + DCT_ALIAS;
    p->tail = p->demand + DCT_BYTES - DCT_LINE;

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if ((irb_end - irb_image) * sizeof *code != ACCU_integer_backedge_code_BYTES ||
        irb_end - irb_code_end < (ptrdiff_t)extra || !accu_probe_quiet_ntsc_video()) {
        p->flags = DCT_BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < MIX_SCAN_BYTES / 4; ++i)
        scan[i] = i / 1280 & 1 ? 0x52495249 : 0x29492949;
    data_cache_hit_writeback_invalidate(scan, MIX_SCAN_BYTES);
    p->scan_hash = dct_scan_hash(scan);
    if (!dct_video(false, p->scan)) {
        p->flags = DCT_BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < RRP_VISITS; ++visit)
        for (unsigned i = 0; i < p->visit_rows; ++i) {
            struct irb_row *const row = &p->rows[p->complete++];
            struct rrp_row *const r = &row->timing;
            struct dti_row *const d = &r->rso.dti;
            irb_configure(row, visit, visit ? p->visit_rows - 1 - i : i);
            irb_install(code, row);
            const unsigned masks = d->alias | ((d->alias ^ row->odd_alias) << 12) | r->records << 16;
            rso_sample_layout(&r->rso, code, live, p->scan, masks, r->records, true, row->odd_alias);
            memcpy(row->odd_before, live->clock.pre_tags + DCT_ACTIVE_LINES, sizeof row->odd_before);
            memcpy(row->odd_after, live->clock.post_tags + DCT_ACTIVE_LINES, sizeof row->odd_after);
            p->flags |= d->flags;
            if (d->flags & (DCT_BAD_SETUP | DCT_BAD_PHASE))
                goto done;
        }
    if (dct_scan_hash(scan) != p->scan_hash)
        p->flags |= DCT_BAD_DATA;

done:
    const size_t bytes = offsetof(struct irb_packet, rows) + p->complete * sizeof(struct irb_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(COP1_EDGE_ID, p, bytes);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, IRB_ROWS);
}

#undef IRB_DATA
#undef IRB_CODE
