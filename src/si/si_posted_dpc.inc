#define SDT_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.311.si_posted_dpc")))
#define SDT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.311.si_posted_dpc")))

enum {
    SDT_MAGIC = 0x53445431, /* SDT1 */
    SDT_IDLE = 0, SDT_POSTED, SDT_DRAINED, SDT_MODES,
};
enum {
    SDT_COPY, SDT_STATUS, SDT_CLOCK, SDT_MI, SDT_READERS,
    SDT_CACHED = 0, SDT_IMEM, SDT_PLACES,
};
/* Three immediate placements and the reciprocal phase rotation cover
   both Count halves at each CPU/RCP residue before the longer sweep. */
static const uint8_t sdt_gaps[] SDT_DATA = {0, 0, 0, 1, 4, 16, 40, 50, 55, 75, SDT_GAP_WORDS};
static const uint32_t sdt_ports[] SDT_DATA = {0, 0xa410000c, 0xa4100010, 0xa4300004};
enum {
    SDT_GAPS = sizeof sdt_gaps / sizeof sdt_gaps[0],
    SDT_ROWS = SDT_GAPS * SDT_PLACES * SDT_MODES * SDT_READERS * 2,
    SDT_PERIOD = SOW_GUARD_BANK_PERIOD / 6,
    SDT_INACTIVE = 0x34ad91c7,
    SDT_BAD_TIMING = 128, SDT_BAD_OVERLAP = 256,
};

struct sdt_row {
    uint32_t place, mode, reader, gap, store, flags, clocks;
    struct spt_sample sample;
    uint32_t terminal[6], sink;
};

struct sdt_packet {
    uint32_t magic, version, parameter, stride, count, flags;
    uint32_t origin, word, error, status, mi_version, htotal;
    struct sdt_row rows[SDT_ROWS];
};

extern const uint32_t sdt_reader_setup[], sdt_tail[], sdt_end[];
extern const uint32_t sdt_head[], sdt_probe[], sdt_probe_end[], sdt_ops[];

_Static_assert(sizeof(struct sdt_row) == 216 && offsetof(struct sdt_packet, rows) == 48 &&
               sizeof(struct sdt_packet) <= 0x1e000 && SDT_WORKER_WORDS <= SPT_POLL_WORDS &&
               (SDT_WORKER_HEAD + 2 + SDT_WORKER_TAIL) * 4 <= SSF_OVERLAP_CODE_BYTES - SFE_BODY_OFFSET,
               "SDT1 packet and complete worker reservations");

static SDT_TEXT bool sdt_drain(volatile uint32_t terminal[6], bool posted, uint32_t error)
{
    const uint32_t watched = SI_BUSY | SI_ERROR | SI_INTERRUPT;
    uint32_t status, mi;
    const uint32_t start = count_now();
    terminal[0] = start;
    do {
        const uint32_t before = count_now();
        status = si[SI_STATUS];
        mi = *mi_irq;
        const uint32_t after = count_now();
        if ((status & watched) == (error | (posted ? SI_INTERRUPT : 0)) && !!(mi & MI_SI) == posted) {
            terminal[2] = before;
            terminal[3] = after;
            terminal[4] = status;
            terminal[5] = mi;
            if (posted)
                acknowledge();
            return true;
        }
        if (!posted || (status & SI_ERROR) != error)
            break;
        terminal[1] = before;
    } while (count_now() - start < 8192);
    terminal[4] = status;
    terminal[5] = mi;
    return false;
}

static SDT_TEXT unsigned sdt_install(const volatile struct sdt_row *r, uint32_t body[SDT_WORKER_WORDS])
{
    const bool cached = r->place == SDT_CACHED;
    const unsigned gap_words = cached && r->gap ? 2 : r->gap;
    const unsigned probe = SDT_WORKER_HEAD + gap_words;
    const unsigned words = probe + SDT_WORKER_TAIL;
    memcpy(body, sdt_head, SDT_WORKER_HEAD * 4);
    memset(body + SDT_WORKER_HEAD, 0, gap_words * 4);
    memcpy(body + probe, sdt_probe, SDT_WORKER_TAIL * 4);
    if (cached && r->gap) {
        body[SDT_WORKER_HEAD] = sdt_ops[2];
        body[SDT_WORKER_HEAD + 1] = sdt_ops[3];
    }
    if (r->mode != SDT_POSTED)
        body[1] = 0;
    if (r->reader == SDT_COPY)
        body[probe + 1] = sdt_ops[1];
    if (!r->store)
        body[probe + 4] = 0;
    if (cached) {
        accu_install_code((void *)r->sample.pc, body, words * 4);
    } else {
        volatile uint32_t *const imem = (void *)r->sample.pc;
        for (unsigned i = 0; i < words; ++i)
            imem[i] = body[i];
        fence();
    }
    return words;
}

static SDT_TEXT unsigned sdt_check(volatile struct sdt_row *r, const volatile struct sdt_packet *p, unsigned phase)
{
    const volatile struct spt_sample *const s = &r->sample;
    unsigned flags = 0;
    uint32_t clocks;
    if (!s->done || !accu_count_phase_cycles(s->stamps, &clocks) ||
        2 * ((s->stamps[2] - s->origin) % 3) + s->stamps[1] - s->stamps[0] - 1 != phase ||
        s->offer[0] - s->guard[0] != SPT_RECENT_AGE ||
        s->offer[2] - s->offer[0] != 3 || s->guard[2] - s->guard[0] != 3 ||
        s->offer[1] - s->offer[0] != s->guard[1] - s->guard[0])
        return SFE_BAD_PHASE;
    r->clocks = clocks;
    if (!s->edge_seen || s->edge[1] - s->edge[0] > 128 ||
        s->guard[0] - s->edge[1] < 192 || s->mi[2] - s->edge[0] > SDT_PERIOD - 112 ||
        s->ri[0] != s->ri[1] || (s->ri[0] & (SSF_BANK | SSF_REFRESH)) != (SSF_BANK | SSF_REFRESH))
        flags |= SFE_BAD_RI;
    const uint32_t first = s->values[2] - s->stamps[0];
    const uint32_t post = s->store_close - s->stamps[0];
    const uint32_t issue = s->poll_stamps[0] - s->stamps[0];
    const uint32_t read = s->poll_stamps[1] - s->stamps[0];
    const uint32_t next = s->poll_stamps[2] - s->stamps[0];
    if (first < s->stamps[2] - s->stamps[0] || first > post || post > issue ||
        issue >= read || read >= next || next >= s->stamps[3] - s->stamps[0] ||
        s->post[0] - s->stamps[3] > 10 || s->guard_value != p->word || s->values[0] != s->values[1])
        flags |= SFE_BAD_BODY;
    if ((r->reader == SDT_STATUS && s->values[0] != p->status) ||
        (r->reader == SDT_MI && s->values[0] != p->mi_version) ||
        (r->reader == SDT_COPY && s->values[0] != p->word))
        flags |= SFE_BAD_BODY;
    if ((s->post[1] & SI_ERROR) != p->error || (r->mode != SDT_POSTED &&
        ((s->post[1] & (SI_BUSY | SI_INTERRUPT)) || (s->mi[1] & MI_SI))))
        flags |= SFE_BAD_SI;
    return flags;
}

static SDT_TEXT bool sdt_span(uint32_t begin, uint32_t end, int clocks)
{
    /* The two independent Count reads leave one CPU clock of uncertainty
       in either direction (VR4300 UM §6.3.3). */
    const int delta = 2 * (int32_t)(end - begin) - clocks;
    return delta >= -1 && delta <= 1;
}

static SDT_TEXT unsigned sdt_timing(const volatile struct sdt_row *r, unsigned phase)
{
    static const uint16_t imem_sham[3] SDT_DATA = {392, 391, 393};
    static const uint8_t imem_read[SDT_READERS] SDT_DATA = {0, 21, 21, 12};
    static const uint8_t cached_read[SDT_READERS][3] SDT_DATA = {
        {0, 0, 0}, {23, 22, 22}, {23, 22, 22}, {12, 11, 12},
    };
    static const uint8_t cached_post[3] SDT_DATA = {3, 4, 3};
    const unsigned residue = phase % 3;
    const unsigned gap = r->gap * 30;
    const bool posted = r->mode == SDT_POSTED;
    const volatile struct spt_sample *const s = &r->sample;
    if (r->place == SDT_IMEM) {
        /* Same-PC register controls remove the three SP fetches from
           the first dependent aperture. The quiet BANK window leaves
           the 30-clock supply and the #2429 DPC increment separable. */
        const unsigned prefix = posted ? 3 : 0, follower = r->store ? 3 : 0;
        const unsigned read = imem_read[r->reader];
        const unsigned total = imem_sham[residue] + gap + prefix + read + follower;
        unsigned flags = 0;
        if (r->clocks != total || !sdt_span(s->values[2], s->poll_stamps[0], 90 + gap + prefix) ||
            !sdt_span(s->poll_stamps[0], s->poll_stamps[1], 90 + read) ||
            !sdt_span(s->poll_stamps[1], s->poll_stamps[2], 120 + follower))
            flags |= SDT_BAD_TIMING;
        if (posted && r->gap <= 16 && ((s->post[1] & SI_BUSY) != SI_BUSY || (s->mi[1] & MI_SI)))
            flags |= SDT_BAD_OVERLAP;
        return flags;
    }

    unsigned expected = 16 + gap + cached_read[r->reader][residue];
    /* The immediate cached successor sees the outstanding CPU-side
       post. The independently sampled wire retirement comes later. */
    if (posted && !r->gap && r->reader != SDT_COPY)
        expected += cached_post[residue] * (r->reader == SDT_MI ? 2 : 1);
    return r->clocks == expected ? 0 : SDT_BAD_TIMING;
}

static SDT_TEXT void sdt_visit(volatile struct sdt_packet *p, unsigned cell)
{
    const unsigned reader = cell / 2 % SDT_READERS;
    const unsigned mode = cell / (2 * SDT_READERS) % SDT_MODES;
    const unsigned place = cell / (2 * SDT_READERS * SDT_MODES) % SDT_PLACES;
    const unsigned slot = cell / (2 * SDT_READERS * SDT_MODES * SDT_PLACES);
    const unsigned gap = sdt_gaps[slot];
    const unsigned phase = (slot + (p->parameter == SDT_REVERSE ? 3 : 0)) % 6;
    const uintptr_t pc = place == SDT_IMEM ? SPT_IMEM : sfe_pc[SFE_CACHED];
    volatile struct sdt_row *const r = &p->rows[p->count++];
    *r = (struct sdt_row){.reader = reader, .mode = mode, .place = place, .gap = gap, .store = cell & 1,
                        .sample = {.pc = pc, .origin = p->origin, .payload = p->word}};
    r->sample.pre[0] = sdt_ports[reader];

    if (mode == SDT_DRAINED) {
        uint32_t drain[6] = {0};
        changed_packet = true;
        ((volatile uint32_t *)pif_ram)[1] = p->word;
        fence();
        if (!sdt_drain(drain, true, p->error)) {
            r->flags = SFE_BAD_SI;
            return;
        }
        r->sample.pre[1] = drain[3];
        r->sample.pre[2] = drain[5];
        r->sample.returned = drain[4];
        changed_packet = false;
    }

    uint32_t image[SDT_WORKER_WORDS];
    const unsigned words = sdt_install(r, image);
    volatile uint32_t *const sink = (void *)sfe_pc[SFE_DMEM];
    *sink = p->word ^ SDT_INACTIVE;
    fence();
    changed_packet = mode == SDT_POSTED;
    const unsigned loops = place == SDT_CACHED && gap ? 15 * gap - 1 : 0;
    ((spt_worker *)ACCU_SCRATCH(ssf_code))(&r->sample, phase | SPT_LOOP | SPT_RECENT | loops << SDT_LOOP_SHIFT);
    if (!sdt_drain(r->terminal, mode == SDT_POSTED && r->sample.done, p->error)) {
        r->flags = SFE_BAD_SI;
        return;
    }
    r->flags = sdt_check(r, p, phase);
    r->sink = *sink;
    if (r->sink != (r->store ? p->word : p->word ^ SDT_INACTIVE) || sink[1] != sfe_saved_sp()->words[0][1])
        r->flags |= SFE_BAD_SP;
    volatile const uint32_t *const backing = UncachedAddr((const void *)pc);
    for (unsigned i = 0; i < words; ++i)
        if (backing[i] != image[i])
            r->flags |= SFE_BAD_BODY;
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif_ram[i] != uncached_scratch()->saved[i]) {
            r->flags |= SFE_BAD_PACKET;
            return;
        }
    changed_packet = false;
}

static SDT_TEXT void sdt_scope(struct accu_result *result, unsigned parameter)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    sfe_saved_sp()->active = false;
    accu_probe_save_video();
    if (!claim_si_at(result, uncached_scratch(), sfe_release))
        return;
    /* This is the unchanged word after the neutral packet's terminator.
       Claiming SI also requires a zero PIF control byte. */
    if (uncached_scratch()->saved[0] >> 24 != 0xfe) {
        accu_skip(result, 0x200u | uncached_scratch()->saved[0] >> 24);
        return;
    }
    volatile struct sdt_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(CachedAddr((const void *)p), sizeof *p);
    memset((void *)p, 0, offsetof(struct sdt_packet, rows));
    p->magic = SDT_MAGIC;
    p->version = 3;
    p->parameter = parameter;
    p->stride = sizeof p->rows[0];
    p->word = uncached_scratch()->saved[1];
    p->error = si[SI_STATUS] & SI_ERROR;
    const uint32_t sp = refresh_read(0xa4040010), pc = refresh_read(0xa4080000), irq = *mi_irq & 1u;
    uint32_t origin;
    const unsigned caller_bytes = 4 * (sdt_end - spt_image);
    if (!(sp & 1) || accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video() ||
        !accu_rdp_entry_phase(&origin) || caller_bytes > SFE_BODY_OFFSET ||
        sdt_probe - sdt_head != SDT_WORKER_HEAD || sdt_probe_end - sdt_probe != SDT_WORKER_TAIL) {
        p->flags = SFE_BAD_SETUP;
        goto finish;
    }
    p->origin = origin;
    p->status = refresh_read(sdt_ports[SDT_STATUS]);
    p->mi_version = refresh_read(sdt_ports[SDT_MI]);
    struct refresh_vi_horizontal saved;
    refresh_vi_match_ntsc(&saved, SOW_GUARD_TOTAL);
    p->htotal = refresh_read(0xa440001cu);
    if (p->htotal != SOW_GUARD_TOTAL || refresh_read(0xa4400020u) != (SOW_GUARD_TOTAL << 16 | SOW_GUARD_TOTAL)) {
        p->flags = SFE_BAD_SETUP;
        goto finish;
    }
    const unsigned dwell = count_now();
    while (count_now() - dwell < TICKS_FROM_US(180)) {}

    volatile struct sfe_sp_save *const save = sfe_saved_sp();
    save->count[0] = 2;
    save->count[1] = SDT_WORKER_WORDS;
    for (unsigned bank = 0; bank < 2; ++bank) {
        const volatile uint32_t *const code = (const void *)sfe_pc[bank + SFE_DMEM];
        for (unsigned i = 0; i < save->count[bank]; ++i)
            save->words[bank][i] = code[i];
    }
    save->active = true;
    accu_install_code(ACCU_SCRATCH(ssf_code), spt_image, caller_bytes);
    ssf_patch(4 * (sdt_reader_setup - spt_image), sdt_ops[0]);
    ssf_patch(4 * (spt_store - spt_image), 0);
    unsigned publish = 4 * (spt_store_publish - spt_image);
    ssf_patch(publish, ssf_branch(publish, 4 * (sdt_tail - spt_image)));
    ssf_patch(publish + 4, 0);
    for (unsigned i = 0; i < SDT_ROWS; ++i) {
        sdt_visit(p, parameter == SDT_REVERSE ? SDT_ROWS - 1 - i : i);
        volatile struct sdt_row *const r = &p->rows[i];
        if (refresh_read(0xa4040010) != sp || refresh_read(0xa4080000) != pc ||
            (*mi_irq & 1u) != irq || accu_refresh_devices_busy())
            r->flags |= SFE_BAD_SP;
        p->flags |= r->flags;
        if (changed_packet)
            break;
    }
    sfe_restore_sp();
    if (p->count != SDT_ROWS)
        p->flags |= SFE_BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        volatile struct sdt_row *const r = &p->rows[i];
        const volatile struct spt_sample *const s = &r->sample;
        if (!r->flags) {
            const unsigned phase = 2 * ((s->stamps[2] - s->origin) % 3) + s->stamps[1] - s->stamps[0] - 1;
            r->flags = sdt_timing(r, phase);
        }
        p->flags |= r->flags;
    }
finish:
    accu_exact(result, p->flags, 0);
    accu_probe_capture(SI_COMPLETION_OWNER, (const void *)p,
                       offsetof(struct sdt_packet, rows) + p->count * sizeof p->rows[0]);
}

#undef SDT_DATA
#undef SDT_TEXT
