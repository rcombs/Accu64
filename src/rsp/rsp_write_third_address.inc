/* Spend the SWT1 NOP slots on independent third-address writes. */
#define SWA_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.131.sp_write_third_address")))
#define SWA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.131.sp_write_third_address")))

enum {
    SWA_MAGIC = 0x53574131, /* SWA1 */
    SWA_GAP = 8, SWA_MARK = 20, SWA_LATE_MEM = 54, SWA_LATE_DRAM = 55,
};
struct swa_arm {
    uint8_t mem, dram, mem_rewrite, dram_rewrite, successor, third, mark;
};

#define SWA_LIVE(mem, dram) {mem, dram, 0, 0, 1, SWT_SETTLED, 0}
#define SWA_INERT_SECOND(mem, dram) {mem, dram, 0, 0, 0, SWT_SETTLED, 0}
#define SWA_EARLY_MARK(mem, dram, second) {mem, dram, 0, 0, second, 0, SWA_MARK}
static const struct swa_arm swa_arms[] SWA_DATA = {
    SWA_LIVE(9, SWA_LATE_DRAM), SWA_LIVE(10, SWA_LATE_DRAM), SWA_LIVE(11, SWA_LATE_DRAM),
    SWA_LIVE(12, SWA_LATE_DRAM), SWA_LIVE(13, SWA_LATE_DRAM), SWA_LIVE(14, SWA_LATE_DRAM),
    SWA_LIVE(15, SWA_LATE_DRAM), SWA_LIVE(SWA_LATE_MEM, SWA_LATE_DRAM),
    SWA_LIVE(10, 9), SWA_LIVE(11, 9), SWA_LIVE(12, 9), SWA_LIVE(13, 9),
    SWA_LIVE(14, 9), SWA_LIVE(15, 9), SWA_LIVE(SWA_LATE_MEM, 9),
    SWA_LIVE(9, 10),
    {9, 10, SWA_LATE_MEM, 0, 1, SWT_SETTLED, 0},
    {9, 10, 0, SWA_LATE_DRAM, 1, SWT_SETTLED, 0},
    SWA_INERT_SECOND(9, SWA_LATE_DRAM),
    SWA_INERT_SECOND(SWA_LATE_MEM, SWA_LATE_DRAM),
    SWA_INERT_SECOND(10, 9),
    SWA_EARLY_MARK(0, 0, 1), SWA_EARLY_MARK(9, 0, 1), SWA_EARLY_MARK(12, 0, 1),
    SWA_EARLY_MARK(15, 0, 1), SWA_EARLY_MARK(0, 9, 1), SWA_EARLY_MARK(9, 10, 1),
    SWA_EARLY_MARK(10, 9, 1),
    SWA_EARLY_MARK(0, 0, 0), SWA_EARLY_MARK(9, 0, 0), SWA_EARLY_MARK(0, 9, 0),
    /* Finish with the usual BREAK as a check on the independent marker. */
    {0, 0, 0, 0, 1, 0, 0},
};
#undef SWA_LIVE
#undef SWA_INERT_SECOND
#undef SWA_EARLY_MARK

static const uint8_t swa_widths[] SWA_DATA = {128, 136, 176};
enum {
    SWA_ARMS = sizeof swa_arms / sizeof *swa_arms,
    SWA_PER_VISIT = SWA_ARMS * sizeof swa_widths,
    SWA_ROWS = VISITS * SWA_PER_VISIT,
};
struct swa_row {
    struct swt_row sample;
    uint32_t mem, dram, mem_rewrite, dram_rewrite, length, irq_slot;
};
struct swa_packet {
    uint32_t magic, version, count, complete, flags, stride, per_visit;
    uint32_t first_rdram, second_rdram, third_rdram, first_local, second_local, third_local;
    uint32_t second_bytes, third_bytes, sample_local, words;
    uint32_t scan, scan_hash, dpc, line, release_age;
    uint32_t rsp_start, first_offer, save_pc, break_pc, cpu, cpu_release, cpu_irq;
    uint32_t vi_control, vi_origin, vi_h, vi_v, vi_width, vi_x, vi_y;
    struct swa_row rows[SWA_ROWS];
};
#define swa_report (*(struct swa_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct swa_row) == 976 && offsetof(struct swa_packet, rows) == 144 &&
    sizeof swa_report + 64 <= ACCU_probe_packet_BYTES, "SWA1 packet fits the scope mailbox");
_Static_assert(SWA_LATE_MEM < (unsigned)SWT_SETTLED && SWA_LATE_DRAM < (unsigned)SWT_SETTLED &&
    SWT_SETTLED < SWD_WINDOW && 176 <= SWD_LOCAL_WORDS * 4,
    "SWA1 address and length slots and wide local source");

static inline bool swa_patch(volatile uint32_t *code, unsigned slot, uint32_t inst)
{
    if (!slot)
        return true;
    if (slot >= SWD_WINDOW || code[slot])
        return false;
    code[slot] = inst;
    return true;
}

static SWA_CODE bool swa_stage(struct swa_row *r)
{
    if (!swt_stage(&r->sample, SPA_EXACT))
        return false;
    volatile uint32_t *const code = (void *)(uintptr_t)(0xa4001000u + swd_pc(accu_sp_drain_rsp_offer));
    const uint32_t mem = 0x40870000u, dram = 0x408d0800u, length = 0x408e1800u;
    if (!swa_patch(code, r->mem, mem) || !swa_patch(code, r->dram, dram) ||
        !swa_patch(code, r->mem_rewrite, mem) || !swa_patch(code, r->dram_rewrite, dram) ||
        !swa_patch(code, r->length, length) || !swa_patch(code, r->irq_slot, *accu_sp_drain_phase_signal))
        return false;
    fence();
    return true;
}

static SWA_CODE void swa_trial(struct swa_row *r, const struct swa_packet *p)
{
    struct swt_row *const s = &r->sample;
    if (!swt_arm_sp() || !swa_stage(r)) {
        s->errors |= BAD_SETUP;
        return;
    }
    if (!swt_capture(s, p->break_pc))
        return;
    swt_payload(s, false);
    const bool no_stage = !r->mem && !r->dram;
    const bool settled = r->mem == SWA_LATE_MEM && r->dram == SWA_LATE_DRAM;
    if (no_stage || settled) {
        const unsigned bytes[] = {s->width, s->second_offer ? SWD_SECOND_BYTES : 0,
                                  r->length ? SWT_BYTES : 0};
        for (unsigned bank = 0; bank < 3; ++bank)
            for (unsigned i = 0; i < SWD_RAM_WORDS; ++i)
                if (s->ram[bank][i] != (i < bytes[bank] / 4 ? swt_word(bank, i) : SCA_UNWRITTEN))
                    s->errors |= SCA_BAD_PAYLOAD;
    }
}

static SWA_CODE void raster_sp_write_third_address(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct swa_packet *const p = &swa_report;
    struct swd_packet setup;
    swd_header(&setup, SWA_MAGIC, 0);
    *p = (struct swa_packet){
        .magic = SWA_MAGIC, .version = 1, .count = SWA_ROWS, .stride = sizeof(struct swa_row), .per_visit = SWA_PER_VISIT,
        .first_rdram = SWD_BASE, .second_rdram = SWD_SECOND, .third_rdram = SWT_THIRD,
        .first_local = SWD_LOCAL0, .second_local = SWD_LOCAL1, .third_local = SWT_LOCAL2,
        .second_bytes = SWD_SECOND_BYTES, .third_bytes = SWT_BYTES, .sample_local = SWT_SAMPLE, .words = SWD_RAM_WORDS,
        .scan = PRESS_SCAN, .dpc = PRESS_COMMAND, .line = SWD_LINE, .release_age = SWD_RELEASE_AGE,
        .rsp_start = SWD_RSP_PC, .first_offer = setup.rsp_offer,
        .save_pc = setup.rsp_break, .break_pc = setup.rsp_break + 4,
        .cpu = setup.cpu, .cpu_release = setup.cpu_release, .cpu_irq = setup.cpu_irq,
    };
    if (!swd_prepare(&setup)) {
        p->flags = BAD_SETUP;
        goto done;
    }
    p->scan_hash = setup.scan_hash;
    p->vi_control = vi[0];
    p->vi_origin = vi[1];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    p->vi_width = vi[2];
    p->vi_x = vi[12];
    p->vi_y = vi[13];
    if (p->vi_control != VI_CONTROL || p->vi_origin != PRESS_SCAN || p->vi_h ||
        p->vi_v != V_WINDOW || p->vi_width != PRESS_WIDTH || p->vi_x != 512 || p->vi_y != 1024) {
        p->flags = BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < SWA_PER_VISIT; ++i) {
            const unsigned arm = visit ? SWA_PER_VISIT - 1 - i : i;
            const struct swa_arm *const plan = &swa_arms[arm % SWA_ARMS];
            struct swa_row *const r = &p->rows[p->complete++];
            *r = (struct swa_row){
                .sample = {.visit = visit, .arm = arm, .width = swa_widths[arm / SWA_ARMS],
                           .gap = SWA_GAP, .second_addresses = SWT_ADDRESSES,
                           .second_offer = plan->successor, .observer = SWT_QUIET},
                .mem = plan->mem, .dram = plan->dram, .mem_rewrite = plan->mem_rewrite,
                .dram_rewrite = plan->dram_rewrite, .length = plan->third, .irq_slot = plan->mark,
            };
            swa_trial(r, p);
            p->flags |= r->sample.errors;
            if (r->sample.errors & (BAD_SETUP | SCA_BAD_SP | BAD_IRQ))
                goto done;
        }
    if (hash(sca_ram(PRESS_SCAN), PRESS_PIXELS / 2) != p->scan_hash)
        p->flags |= BAD_RENDER;
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct swa_packet, rows) + p->complete * sizeof(struct swa_row));
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
}

#undef SWA_DATA
#undef SWA_CODE
