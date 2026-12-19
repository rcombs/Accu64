enum { PSR_MAGIC = 0x50535231, PSR_SHORT = 8, PSR_LONG = 128, PSR_WIDE = 256, PSR_TAPS = 15 };
enum { PSR_WORDS, PSR_BUSY, PSR_MARKED };
enum { PSR_DRY_A, PSR_MI, PSR_STATUS, PSR_DRY_B, PSR_ARMS };
enum { PSR_BAD_SETUP = 1, PSR_BAD_CPU = 2, PSR_BAD_DATA = 4, PSR_BAD_LOCAL = 8,
       PSR_BAD_CLOCK = 16, PSR_BAD_RETURN = 32 };

struct psr_row {
    struct psp_plan cpu;
    uint32_t source_ptr;
    struct aperture prime;
    uint32_t prime_word, gate;
    uint32_t visit, length, observer, arm, cycles, flags, ri_after, status, cursor, mi;
    uint32_t samples[PSR_TAPS];
};

struct psr_packet {
    uint32_t magic, version, count, stride, flags, pc, source, vi_control, vi_h, vi_v;
    uint32_t offer_slots, marker, old_tag, head, short_tail, long_tail, wide_tail;
    struct psr_row rows[];
};

static const uint8_t psr_cuts[] = {0, 14, 18, 20, 23, 26, 29, 34, 48, 53, 57, 61, 66, 74, 88};
static const uint8_t psr_default_cuts[] = {0, 20, 26, 57, 88};
enum { PSR_DEFAULT_OFFSET = 0x10000 };
static const uint8_t psr_wide_cuts[] = {48, 58, 68, 76, 88, 106, 128};
static const uint8_t psr_slots[PSR_TAPS] = {12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 35, 43, 51, 84};
static const uint16_t psr_lengths[] = {0, PSR_SHORT, PSR_LONG, PSR_LONG, PSR_WIDE, PSR_WIDE};
static const uint8_t psr_observers[] = {PSR_WORDS, PSR_WORDS, PSR_WORDS, PSR_BUSY, PSR_WORDS, PSR_MARKED};
enum { PSR_DEFAULT_GROUPS = 4 };

extern const uint32_t accu_psr_image[], accu_psr_image_end[], accu_psr_access[], accu_psr_pad_end[];
extern const uint32_t accu_psr_worker[], accu_psr_descriptor[], accu_psr_offer[], accu_psr_worker_end[];

_Static_assert(offsetof(struct psr_row, source_ptr) == PSR_SOURCE &&
               offsetof(struct psr_row, prime) == PSR_PRIME_LO &&
               offsetof(struct psr_row, prime_word) == PSR_PRIME_WORD &&
               offsetof(struct psr_row, gate) == PSR_CPU_GATE,
               "SP return sampler layout");
_Static_assert(PSP_COUNT(psr_lengths) == PSP_COUNT(psr_observers) &&
               sizeof(struct psr_packet) + 2 * PSP_COUNT(psp_phases) *
               (PSR_DEFAULT_GROUPS * PSP_COUNT(psr_cuts) + 2 * PSP_COUNT(psr_wide_cuts)) * PSR_ARMS * sizeof(struct psr_row) <= ACCU_probe_packet_BYTES &&
               PSP_RESULT + PSR_TAPS * 4 <= PSP_REG_SAVE && PSP_LOCAL + PSR_WIDE + 4 < 4096,
               "SP return sample and staging capacity");
_Static_assert(PSR_DEFAULT_OFFSET + sizeof(struct psr_packet) + PSR_DEFAULT_GROUPS *
               PSP_COUNT(psp_phases) * PSP_COUNT(psr_default_cuts) * PSR_ARMS *
               sizeof(struct psr_row) <= ACCU_probe_packet_BYTES,
               "Keep the Default return visits beside their existing MBC packet");

static void psr_stage(const struct psr_row *row, uint32_t source)
{
    const unsigned descriptor = accu_psr_descriptor - accu_psr_worker;
    const unsigned offer = accu_psr_offer - accu_psr_worker;
    const unsigned words = accu_psr_worker_end - accu_psr_worker;
    volatile uint32_t *const work = imem + RSP_ENTRY / 4;
    for (unsigned i = 0; i < words; ++i)
        work[i] = accu_psr_worker[i];
    if (row->length) {
        work[descriptor] = accu_psr_worker[descriptor] | (row->length - 1);
        work[offer] = 0x40881000; /* MTC0 r8, SP_RD_LEN. */
    }
    if (row->observer == PSR_MARKED)
        work[offer + PSR_MARKER_SLOT] = 0x40892000; /* MTC0 r9, SP_STATUS. */
    for (unsigned i = 0; i < PSR_TAPS; ++i) {
        const unsigned reg = 10 + i;
        const unsigned address = PSP_LOCAL + (i >= 6 && row->length ? row->length - 4 : 0);
        work[offer + psr_slots[i]] = row->observer == PSR_BUSY ? (0x40003000 | (reg << 16)) :
                                                               (0x8c000000 | (reg << 16) | address);
        dmem[PSP_RESULT / 4 + i] = GUARD;
    }
    const unsigned guard = row->length == PSR_WIDE ? PSR_WIDE : PSR_LONG;
    for (unsigned i = 0; i < guard / 4; ++i)
        dmem[PSP_LOCAL / 4 + i] = NEW_TAG;
    dmem[PSP_LOCAL / 4 - 1] = GUARD;
    dmem[(PSP_LOCAL + guard) / 4] = GUARD;

    *sp_pc = RSP_ENTRY;
    sp[0] = PSP_LOCAL;
    sp[1] = source;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | (row->observer == PSR_MARKED ? SP_WSTATUS_CLEAR_INTR_BREAK :
                                                                   SP_WSTATUS_SET_INTR_BREAK);
    dma_barrier();
}

static unsigned psr_trial(struct psr_row *row, const struct psr_packet *packet)
{
    typedef unsigned (*sampler)(struct psr_row *, void *);
    void *const scratch = ACCU_SCRATCH(dcr_code);
    psr_stage(row, packet->source);
    if (((sampler)scratch)(row, scratch))
        return PSR_BAD_SETUP;

    row->status = sp[4];
    row->cursor = sp[1];
    row->mi = *mi_interrupt;
    if ((row->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY)) !=
        (SP_STATUS_HALTED | SP_STATUS_BROKE))
        return PSR_BAD_SETUP;
    row->ri_after = ri[4];
    unsigned flags = 0;
    if ((row->cpu.ri_lo & PSP_BANK) || !(row->cpu.ri_hi & PSP_BANK) || !(row->mi & 1) ||
        row->prime_word != packet->head)
        flags |= PSR_BAD_SETUP;

    /* The three-instruction stamp separation recovers the Count half.
       VR4300 User's Manual §6.3.3. A dry slot is four CPU clocks. */
    const unsigned open_stamps = row->cpu.access.lo - row->cpu.cause.lo;
    const unsigned close_stamps = row->cpu.cause.hi - row->cpu.access.hi;
    if (open_stamps < 1 || open_stamps > 2 || close_stamps < 1 || close_stamps > 2)
        flags |= PSR_BAD_CPU;
    if ((row->arm == PSR_DRY_A || row->arm == PSR_DRY_B) &&
        (row->cpu.value || row->cpu.access.hi - row->cpu.access.lo != 2))
        flags |= PSR_BAD_CPU;
    if (row->arm == PSR_MI && ((row->cpu.value ^ row->mi) & ~1u))
        flags |= PSR_BAD_CPU;

    const unsigned guard = row->length == PSR_WIDE ? PSR_WIDE : PSR_LONG;
    /* A parked descriptor leaves the last public DMA cursor visible. */
    if ((row->length && row->cursor != packet->source + row->length) ||
        dmem[PSP_LOCAL / 4 - 1] != GUARD ||
        dmem[(PSP_LOCAL + guard) / 4] != GUARD)
        flags |= PSR_BAD_DATA;
    for (unsigned i = 0; i < guard / 4; ++i)
        if (dmem[PSP_LOCAL / 4 + i] != (i < row->length / 4 ? source_word(i) : NEW_TAG))
            flags |= PSR_BAD_DATA;
    for (unsigned i = 0; i < PSR_TAPS; ++i) {
        row->samples[i] = dmem[PSP_RESULT / 4 + i];
        if (row->observer == PSR_BUSY) {
            if (row->samples[i] > 1)
                flags |= PSR_BAD_LOCAL;
        } else {
            const unsigned word = i < 6 || !row->length ? 0 : row->length / 4 - 1;
            if (row->samples[i] != NEW_TAG && (!row->length || row->samples[i] != source_word(word)))
                flags |= PSR_BAD_LOCAL;
        }
    }
    if (row->samples[PSR_TAPS - 1] != (row->observer == PSR_BUSY ? 0 :
                                      row->length ? source_word(row->length / 4 - 1) : NEW_TAG))
        flags |= PSR_BAD_LOCAL;
    if (!(flags & PSR_BAD_CPU)) {
        const unsigned clocks = 2 * (row->cpu.access.hi - row->cpu.access.lo) +
                                close_stamps + open_stamps - 3;
        if (row->arm == PSR_MI && (clocks < 15 || clocks > 16))
            flags |= PSR_BAD_CLOCK;
        if (row->arm == PSR_STATUS) {
            const unsigned opening = row->cpu.access.lo - row->cpu.release.lo;
            if (!row->length || row->cycles == 0 || row->cycles == 88) {
                if (clocks < 26 || clocks > 27)
                    flags |= PSR_BAD_CLOCK;
            } else if (row->cycles == 20 || row->cycles == 26) {
                if (opening < 114 || opening > 118)
                    flags |= PSR_BAD_SETUP;
                if (clocks < 29 || clocks > 30)
                    flags |= PSR_BAD_CLOCK;
            }
        }
    }

    /* The marked visits keep raw observations. Score publication against the
       independent word-only and BUSY-only controls. */
    if (row->length && row->length <= PSR_LONG && row->observer == PSR_WORDS &&
        (row->samples[2] != NEW_TAG || row->samples[4] != packet->head ||
         (row->length == PSR_LONG && (row->samples[9] != NEW_TAG || row->samples[11] != packet->long_tail))))
        flags |= PSR_BAD_RETURN;
    if (row->observer == PSR_BUSY && (row->samples[5] != 1 || row->samples[7] != 0))
        flags |= PSR_BAD_RETURN;
    return flags;
}

static void sp_return(struct accu_result *result, uint32_t source, bool compact)
{
    uint8_t *const scratch = ACCU_SCRATCH(dcr_code);
    struct psr_packet *const packet = (void *)(ACCU_SCRATCH(probe_packet) + (compact ? PSR_DEFAULT_OFFSET : 0));
    *packet = (struct psr_packet){.magic = PSR_MAGIC, .version = 2, .stride = sizeof(struct psr_row),
        .source = source, .pc = (uintptr_t)scratch + (accu_psr_access - accu_psr_image) * 4,
        .offer_slots = accu_psr_offer - accu_psr_worker, .marker = PSR_MARKER_SLOT,
        .old_tag = NEW_TAG, .head = source_word(0), .short_tail = source_word(PSR_SHORT / 4 - 1),
        .long_tail = source_word(PSR_LONG / 4 - 1), .wide_tail = source_word(PSR_WIDE / 4 - 1)};
    if (!accu_probe_quiet_ntsc_video() ||
        (accu_psr_image_end - accu_psr_image) * 4 > ACCU_dcr_code_BYTES ||
        (accu_psr_worker_end - accu_psr_worker) * 4 > 4096 - RSP_ENTRY) {
        packet->flags = PSR_BAD_SETUP;
        goto export;
    }
    packet->vi_control = vi[0];
    packet->vi_h = vi[9];
    packet->vi_v = vi[10];
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    for (unsigned i = 0; i < PSR_WIDE / 4; ++i)
        BUFFER[i] = source_word(i);
    *(volatile uint32_t *)0xa430000cu = 0x556; /* Only SP contributes to Cause.IP2. */
    accu_install_code(scratch, accu_psr_image, (accu_psr_image_end - accu_psr_image) * 4);
    const uintptr_t pad_end = (uintptr_t)scratch + (accu_psr_pad_end - accu_psr_image) * 4;
    const unsigned visits = compact ? 1 : 2;
    const unsigned groups = compact ? PSR_DEFAULT_GROUPS : PSP_COUNT(psr_lengths);
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned p = 0; p < PSP_COUNT(psp_phases); ++p)
            for (unsigned g = 0; g < groups; ++g) {
                const unsigned group = visit ? groups - 1 - g : g;
                const bool wide = psr_lengths[group] == PSR_WIDE;
                const unsigned cuts = compact ? PSP_COUNT(psr_default_cuts) :
                                      wide ? PSP_COUNT(psr_wide_cuts) : PSP_COUNT(psr_cuts);
                const uint8_t *const programmed = compact ? psr_default_cuts : wide ? psr_wide_cuts : psr_cuts;
                for (unsigned i = 0; i < cuts; ++i)
                    for (unsigned a = 0; a < PSR_ARMS; ++a) {
                        const unsigned cycles = programmed[visit ? cuts - 1 - i : i];
                        const unsigned runway = cycles > PSR_RUNWAY ? PSR_RUNWAY : cycles;
                        const unsigned arm = visit ? PSR_ARMS - 1 - a : a;
                        struct psr_row *const row = &packet->rows[packet->count++];
                        *row = (struct psr_row){
                            .cpu.target = arm == PSR_MI ? addresses[MI] :
                                          arm == PSR_STATUS ? addresses[T_SP_STATUS] : 0,
                            .cpu.phase = psp_phases[visit ? PSP_COUNT(psp_phases) - 1 - p : p],
                            .cpu.si_target = pad_end - runway * 4, .gate = PSR_GATE + (cycles - runway) / 2,
                            .source_ptr = (uintptr_t)BUFFER, .visit = visit, .length = psr_lengths[group],
                            .observer = psr_observers[group], .arm = arm, .cycles = cycles};
                        row->flags = psr_trial(row, packet);
                        packet->flags |= row->flags;
                        if (row->flags & PSR_BAD_SETUP)
                            goto export;
                    }
            }
export:
    if (!compact || packet->flags) {
        const size_t bytes = sizeof *packet + packet->count * sizeof(struct psr_row);
        data_cache_hit_writeback(packet, bytes);
        accu_probe_capture(ID, packet, bytes);
        accu_exact(result, packet->flags, 0);
    }
}
