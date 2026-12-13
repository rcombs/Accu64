/* Scoped read-only startup transactions. The unparameterized timing
 * and burst tests keep their existing poll loops and grading. */
#define STARTUP_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.1.si_startup." #name)))

enum {
    STARTUP_GAPS = 6, STARTUP_EEPROM_GAPS = 3, STARTUP_BLOCKS = 3,
    STARTUP_EEPROM_FIRST = 0x30, STARTUP_SAVE_WORDS = 128,
    STARTUP_RESET_ARMS = 2 * STARTUP_GAPS,
    STARTUP_EEPROM_PACED = 1, STARTUP_EEPROM_READ_PAD = 2,
    STARTUP_EEPROM_MODES = 4, STARTUP_EEPROM_ARMS = STARTUP_EEPROM_MODES * STARTUP_EEPROM_GAPS,
    STARTUP_ROWS = 2 * STARTUP_EEPROM_ARMS * STARTUP_BLOCKS * 2,
    STARTUP_PACE_US = 12000,
    STARTUP_WR = 1, STARTUP_RD = 2, STARTUP_TIMING = 4,
    STARTUP_REPLY = 8, STARTUP_GUARDS = 16, STARTUP_BURST = 32,
    STARTUP_SAVE = 64, STARTUP_PREFLIGHT = 128, STARTUP_PREPARATION = 256,
};
static const uint16_t startup_gaps[STARTUP_GAPS]
    __attribute__((section(".rodata.accu64.after_scopes.final.1.si_startup"))) =
    {0, 512, 8192, 16384, 30720, 49152};

struct startup_dma {
    uint32_t issue[2], irq[2], irq_mi;
    struct si_bus_sample drain;
    uint32_t ack[2];
    struct si_bus_sample cleared;
};

struct startup_row {
    uint32_t visit, gap, mode, command, block, origin, failed;
    struct startup_dma wr, rd;
    uint32_t pace[2], words[WORDS];
    int32_t old[2], first[2], first_end[2], split[2];
    uint32_t seen;
};

struct startup_pif_header {
    uint32_t before[2], before_word, after[2], after_word;
};

struct startup_capture {
    uint32_t magic, version, ready, id, completed, planned, failed, tv;
    uint32_t mask, present, tx, rx;
    union {
        struct {
            uint32_t before[STARTUP_SAVE_WORDS], after[STARTUP_SAVE_WORDS];
        };
        struct startup_pif_header headers[4];
    };
    struct startup_row rows[STARTUP_ROWS];
};

#define startup_report (*(struct startup_capture *)ACCU_SCRATCH(probe_packet))
#define startup_burst (*(struct si_burst_trial *)(ACCU_SCRATCH(probe_packet) + 0xb000))
_Static_assert(sizeof(struct startup_dma) == 68 && sizeof(struct startup_row) == 272 &&
               offsetof(struct startup_capture, rows) == 1072 &&
               sizeof(startup_report) <= 0xb000 &&
               0xb000 + sizeof(startup_burst) <= ACCU_probe_packet_BYTES,
               "Startup SI trace storage and wire layout");

static STARTUP_LATE(begin) void startup_begin(unsigned id, unsigned planned)
{
    memset(&startup_report, 0, sizeof(startup_report));
    startup_report.magic = 0x53495331; /* SIS1 */
    startup_report.version = 1;
    startup_report.id = id;
    startup_report.planned = planned;
    startup_report.tv = get_tv_type();
    startup_report.tx = physical(uncached_scratch()->packet);
    startup_report.rx = physical(visibility_packet);
    data_cache_hit_writeback_invalidate(visibility_packet, ZONE_WORDS * sizeof(uint32_t));
}

static STARTUP_LATE(publish) void startup_publish(struct accu_result *result)
{
    startup_report.ready = 1;
    data_cache_hit_writeback(&startup_report, sizeof(startup_report));
    accu_probe_capture(startup_report.id, &startup_report, sizeof(startup_report));
    accu_exact_scored(result, startup_report.failed, STARTUP_TIMING);
}

static STARTUP_LATE(delay) void startup_delay(uint32_t anchor, uint32_t gap)
{
    while (count_now() - anchor < gap) {}
}

static STARTUP_LATE(irq) bool startup_irq(struct startup_dma *d, uint32_t origin)
{
    d->irq[0] = d->issue[0];
    for (;;) {
        const uint32_t lo = count_now() - origin;
        const uint32_t mi = *mi_irq;
        const uint32_t hi = count_now() - origin;
        if (mi & MI_SI) {
            d->irq[1] = hi;
            d->irq_mi = mi;
            return true;
        }
        if (hi - d->issue[0] >= WINDOW_COUNT)
            return false;
        d->irq[0] = lo;
    }
}

static STARTUP_LATE(burst) bool startup_watch(struct startup_row *r, volatile const uint32_t *backing)
{
    struct si_burst_trial *const burst = &startup_burst;
    scan_si_endpoints(burst, backing, r->origin + r->rd.issue[0]);
    for (unsigned i = 0; i < burst->count; ++i) {
        const struct si_bus_edge *const edge = &burst->bus[i];
        if (edge->sample.mi & MI_SI) {
            r->rd.irq[0] = i ? r->rd.issue[0] + edge->preceding : r->rd.issue[0];
            r->rd.irq[1] = r->rd.issue[0] + edge->sample.end;
            r->rd.irq_mi = edge->sample.mi;
            return true;
        }
    }
    return false;
}

static STARTUP_LATE(dma) bool startup_dma(struct startup_row *r, unsigned direction, uint32_t address, bool watch)
{
    struct startup_dma *const d = direction == SI_WRITE ? &r->wr : &r->rd;
    si[SI_DRAM] = address;
    fence();
    d->issue[0] = count_now() - r->origin;
    si[direction] = PIF_DMA;
    fence();
    d->issue[1] = count_now() - r->origin;
    if (!(watch ? startup_watch(r, UncachedAddr(visibility_packet)) : startup_irq(d, r->origin)) ||
        !wait_idle())
        return false;
    d->drain = sample_si_bus(r->origin);
    d->ack[0] = count_now() - r->origin;
    acknowledge();
    d->ack[1] = count_now() - r->origin;
    d->cleared = sample_si_bus(r->origin);
    const unsigned mask = SI_BUSY | SI_READ_PENDING | SI_INTERRUPT | SI_ERROR;
    return d->drain.cursor == address + 56 && d->cleared.cursor == d->drain.cursor &&
           (d->drain.status & mask) == SI_INTERRUPT && (d->drain.mi & MI_SI) &&
           !(d->cleared.status & mask) && !(d->cleared.mi & MI_SI);
}

static STARTUP_LATE(exchange) void startup_exchange(struct startup_row *r, bool watch)
{
    volatile uint32_t *const backing = UncachedAddr(visibility_packet);
    if (watch)
        memset(&startup_burst, 0, sizeof(startup_burst));
    for (unsigned i = 0; i < ZONE_WORDS; ++i)
        backing[i] = i < WORDS ? burst_sentinel(i) : guard_word(0, i);

    if ((si[SI_STATUS] & (SI_BUSY | SI_READ_PENDING | SI_INTERRUPT | SI_ERROR)) || (*mi_irq & MI_SI)) {
        r->failed = STARTUP_PREFLIGHT;
        return;
    }
    r->origin = count_now();
    changed_packet = true;
    if (!startup_dma(r, SI_WRITE, startup_report.tx, false)) {
        r->failed = STARTUP_WR;
        return;
    }
    startup_delay(r->origin + r->wr.irq[1], r->gap);
    if (!startup_dma(r, SI_READ, startup_report.rx, watch)) {
        r->failed = STARTUP_RD;
        return;
    }

    if ((!accu_timing_at_least(r->rd.issue[0], r->wr.ack[1]) ||
         !accu_timing_at_least(r->rd.issue[0] - r->wr.irq[1], r->gap)))
        r->failed |= STARTUP_TIMING;
    for (unsigned i = 0; i < WORDS; ++i)
        r->words[i] = backing[i];
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        if (backing[i] != guard_word(0, i))
            r->failed |= STARTUP_GUARDS;
    if (watch) {
        const struct si_burst_trial *const b = &startup_burst;
        r->seen = b->seen;
        const unsigned beats[] = {0, BURSTS - 1};
        for (unsigned i = 0; i < 2; ++i) {
            const struct si_burst_edge *e = &b->beat[beats[i]];
            r->old[i] = e->old;
            r->first[i] = e->begin;
            r->first_end[i] = e->end;
            if (e->value != read_burst(backing, beats[i]))
                r->failed |= STARTUP_BURST;
        }
        if (b->split) {
            r->split[0] = b->split_begin;
            r->split[1] = b->split_end;
        }
        if (b->dropped || b->seen != 0x81 || !b->split)
            r->failed |= STARTUP_BURST;
    }
}

static STARTUP_LATE(preparation) bool startup_preparation(void)
{
    for (unsigned visit = 0; visit < 2; ++visit) {
        /* Compare the IRQ-only immediate and 8,192-Count visits. The
           strongest possible RD service at the later cut must still be
           shorter than the shortest possible service at the first. */
        const unsigned origin = visit ? 2 * STARTUP_RESET_ARMS - 1 : 0;
        const struct startup_row *early = &startup_report.rows[origin];
        const struct startup_row *later = &startup_report.rows[visit ? origin - 4 : origin + 4];
        if (later->rd.irq[1] - later->rd.issue[0] >= early->rd.irq[0] - early->rd.issue[1])
            return false;
    }
    return true;
}

static STARTUP_LATE(reset) void si_reset_startup(struct accu_result *result, unsigned id, unsigned slots)
{
    if (!claim_si(result))
        return;
    startup_begin(id, 2 * STARTUP_RESET_ARMS);
    struct joybus_info info;
    struct accu_si_poll_window info_window;
    if (detect_controllers(ALL_PORTS, &info, &info_window)) {
        startup_report.failed = STARTUP_PREFLIGHT;
        startup_publish(result);
        return;
    }
    startup_report.present = info.connected;
    for (unsigned port = 0; port < PORTS && slots; ++port) {
        const unsigned lane = 1u << port;
        if (info.connected & ~info.unsupported & lane) {
            startup_report.mask |= lane;
            --slots;
        }
    }
    if (slots) {
        accu_skip(result, ACCU_SKIP_CONTROLLER_FIXTURE | info.connected);
        return;
    }

    volatile uint8_t *const command = (void *)uncached_scratch()->packet;
    disable_interrupts();
    for (unsigned i = 0; i < startup_report.planned; ++i) {
        const unsigned arm = i < STARTUP_RESET_ARMS ? i : 2 * STARTUP_RESET_ARMS - 1 - i;
        struct startup_row *const r = &startup_report.rows[i];
        r->visit = i / STARTUP_RESET_ARMS;
        r->gap = startup_gaps[arm / 2];
        r->mode = arm & 1u;
        r->command = JOYBUS_RESET;
        startup_delay(count_now(), RESET_SETTLE_COUNT);
        for (unsigned n = 0; n < PACKET_BYTES; ++n)
            command[n] = controller_packet_byte(n, startup_report.mask, JOYBUS_RESET);
        startup_exchange(r, r->mode);
        if (!(r->failed & (STARTUP_PREFLIGHT | STARTUP_WR | STARTUP_RD))) {
            struct joybus_info reply;
            if (check_identify(UncachedAddr(visibility_packet), startup_report.mask, JOYBUS_RESET, &reply) ||
                reply.connected != startup_report.mask || reply.unsupported)
                r->failed |= STARTUP_REPLY;
        }
        startup_report.failed |= r->failed;
        ++startup_report.completed;
        if (r->failed & (STARTUP_PREFLIGHT | STARTUP_WR | STARTUP_RD))
            break;
    }
    enable_interrupts();
    if (startup_report.completed == startup_report.planned &&
        !(startup_report.failed & (STARTUP_PREFLIGHT | STARTUP_WR | STARTUP_RD)) &&
        !startup_preparation())
        startup_report.failed |= STARTUP_PREPARATION;
    startup_publish(result);
}

static STARTUP_LATE(reset_one) void si_reset_one_scope(struct accu_result *result)
{
    if (accu_memory_map_argument())
        si_reset_startup(result, SI_BURST_RESET_1, 1);
    else
        si_burst_reset_1(result);
}

static STARTUP_LATE(reset_four) void si_reset_four_scope(struct accu_result *result)
{
    if (accu_memory_map_argument())
        si_reset_startup(result, SI_BURST_RESET_4, 4);
    else
        si_burst_reset_4(result);
}

__attribute__((always_inline)) static inline unsigned eeprom_header(const struct startup_row *r)
{
    return !r->command || (r->mode & STARTUP_EEPROM_READ_PAD) ? 5 : 4;
}

static STARTUP_LATE(ee_command) void startup_eeprom_command(struct startup_row *r)
{
    /* Four skipped channels precede the channel-4 header. STATUS
       includes its FF pad. The read pair varies only that leading pad. */
    volatile uint8_t *const command = (void *)uncached_scratch()->packet;
    const bool read = r->command == 4;
    const unsigned header = eeprom_header(r);
    const unsigned first_reply = header + (read ? 4 : 3);
    const unsigned reply_bytes = read ? 8 : 3;
    for (unsigned n = 0; n < PACKET_BYTES; ++n)
        command[n] = n < 4 ? 0 : 0xff;
    command[header] = read ? 2 : 1;
    command[header + 1] = reply_bytes;
    command[header + 2] = read ? 4 : 0;
    if (read) {
        command[header + 3] = r->block;
        for (unsigned n = 0; n < reply_bytes; ++n)
            command[first_reply + n] = 0;
    }
    command[first_reply + reply_bytes + !read] = 0xfe;
    command[PACKET_BYTES - 1] = 1;
    startup_exchange(r, false);
    const uint8_t *const reply = (const void *)r->words;
    if (r->failed)
        return;
    for (unsigned n = 0; n < PACKET_BYTES; ++n) {
        if (n == header + 1 || (n >= first_reply && n < first_reply + reply_bytes))
            continue;
        if (reply[n] != (n == PACKET_BYTES - 1 ? 0 : command[n]))
            r->failed |= STARTUP_GUARDS;
    }
    if (reply[header + 1] != reply_bytes)
        r->failed |= STARTUP_REPLY;
}

static STARTUP_LATE(ee_image) bool startup_eeprom_image(uint32_t *image)
{
    for (unsigned n = 0; n < STARTUP_SAVE_WORDS / 2; ++n) {
        struct startup_row r = {.command = 4, .block = n};
        startup_eeprom_command(&r);
        if (r.failed)
            return false;
        memcpy(image + 2 * n, (const uint8_t *)r.words + eeprom_header(&r) + 4, 8);
    }
    return true;
}

STARTUP_LATE(ee_read) void accu_si_eeprom_read_scope(struct accu_result *result)
{
    if (!claim_si(result))
        return;
    startup_begin(EEPROM_READ_TIMING_ID, STARTUP_ROWS);
    struct startup_row info = {0};
    startup_eeprom_command(&info);
    const uint8_t *const reply = (const void *)info.words;
    if (info.failed == STARTUP_REPLY && reply[6] == 0x83) {
        accu_skip(result, ACCU_SKIP_NO_EEPROM);
        return;
    }
    if (!info.failed && !reply[8] && reply[9] == 0xc0) {
        accu_skip(result, ACCU_SKIP_RUNTIME_CONFIG | 0xc0);
        return;
    }
    if (info.failed || reply[8] || reply[9] != 0x80 || (reply[10] & 0x80) ||
        !startup_eeprom_image(startup_report.before)) {
        startup_report.failed = STARTUP_PREFLIGHT | info.failed;
        startup_publish(result);
        return;
    }

    const unsigned gaps[STARTUP_EEPROM_GAPS] = {0, 8192, 30720};
    const unsigned per_arm = STARTUP_BLOCKS * 2;
    disable_interrupts();
    for (unsigned i = 0; i < startup_report.planned; ++i) {
        const unsigned group = i / per_arm;
        const unsigned arm = group < STARTUP_EEPROM_ARMS ? group : 2 * STARTUP_EEPROM_ARMS - 1 - group;
        struct startup_row *const r = &startup_report.rows[i];
        r->visit = group / STARTUP_EEPROM_ARMS;
        r->gap = gaps[arm / STARTUP_EEPROM_MODES];
        r->mode = arm % STARTUP_EEPROM_MODES;
        r->block = STARTUP_EEPROM_FIRST + (i % per_arm) / 2;
        r->command = i & 1u ? 4 : 0;
        startup_eeprom_command(r);
        const uint8_t *const bytes = (const void *)r->words;
        if (!r->failed && r->command) {
            if (memcmp(bytes + eeprom_header(r) + 4, startup_report.before + 2 * r->block, 8))
                r->failed |= STARTUP_REPLY;
            /* Wait between blocks from the recorded RD64B ACK. */
            r->pace[0] = r->rd.ack[1];
            const uint32_t pacing = r->mode & STARTUP_EEPROM_PACED ? TICKS_FROM_US(STARTUP_PACE_US) : 0;
            startup_delay(r->origin + r->pace[0], pacing);
            r->pace[1] = count_now() - r->origin;
            if (!accu_timing_at_least(r->pace[1] - r->pace[0], pacing))
                r->failed |= STARTUP_TIMING;
        } else if (!r->failed && (bytes[8] || bytes[9] != 0x80 || (bytes[10] & 0x80))) {
            r->failed |= STARTUP_REPLY;
        }
        startup_report.failed |= r->failed;
        ++startup_report.completed;
        if (r->failed & (STARTUP_PREFLIGHT | STARTUP_WR | STARTUP_RD))
            break;
    }
    enable_interrupts();
    if (!startup_eeprom_image(startup_report.after) ||
        memcmp(startup_report.before, startup_report.after, sizeof(startup_report.before)))
        startup_report.failed |= STARTUP_SAVE;
    startup_publish(result);
}

#undef STARTUP_LATE

/* Keep this profile after the qualified startup and EEPROM IRQ paths. */
#define ABSENT_LATE(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.3.si_reset_absent." #name)))

enum {
    ABSENT_PORT = PORTS - 1, ABSENT_WORD = ABSENT_PORT * PORT_BYTES / 4,
    ABSENT_EXPECTED_MASK = ALL_PORTS ^ (1u << ABSENT_PORT),
    ABSENT_LATE_GAPS = 2, ABSENT_ARMS = STARTUP_RESET_ARMS + ABSENT_LATE_GAPS,
    ABSENT_HEADER_LEAD = 4096, ABSENT_HEADER = 512,
};

static ABSENT_LATE(header) void startup_reset_header(struct startup_row *r,
                                                    struct startup_pif_header *h)
{
    volatile uint32_t *const backing = UncachedAddr(visibility_packet);
    for (unsigned i = 0; i < ZONE_WORDS; ++i)
        backing[i] = i < WORDS ? burst_sentinel(i) : guard_word(0, i);

    if ((si[SI_STATUS] & (SI_BUSY | SI_READ_PENDING | SI_INTERRUPT | SI_ERROR)) || (*mi_irq & MI_SI)) {
        r->failed = STARTUP_PREFLIGHT;
        return;
    }
    r->origin = count_now();
    changed_packet = true;
    if (!startup_dma(r, SI_WRITE, startup_report.tx, false)) {
        r->failed = STARTUP_WR;
        return;
    }

    const uint32_t anchor = r->origin + r->wr.irq[1];
    startup_delay(anchor, r->gap - ABSENT_HEADER_LEAD);
    h->before[0] = count_now() - r->origin;
    h->before_word = pif_ram[ABSENT_WORD];
    h->before[1] = count_now() - r->origin;
    startup_delay(anchor, r->gap);
    if (!startup_dma(r, SI_READ, startup_report.rx, false)) {
        r->failed = STARTUP_RD;
        return;
    }
    h->after[0] = count_now() - r->origin;
    h->after_word = pif_ram[ABSENT_WORD];
    h->after[1] = count_now() - r->origin;

    for (unsigned i = 0; i < WORDS; ++i)
        r->words[i] = backing[i];
    if ((!accu_timing_at_most(h->before[1], (r->rd.issue[0]) - 1) ||
         !accu_timing_at_least(r->rd.issue[0] - r->wr.irq[1], r->gap) ||
         !accu_timing_at_least(h->after[0], r->rd.ack[1])))
        r->failed |= STARTUP_TIMING;
    /* The upper RX bit may already be visible before the offered RD64B.
       Check the other header bits and compare settled PIF against RDRAM. */
    if ((h->before_word & ~(NO_RESPONSE << 8)) != 0xff0103ffu ||
        h->after_word != r->words[ABSENT_WORD])
        r->failed |= ABSENT_HEADER;
}

static ABSENT_LATE(sweep) void si_reset_absent(struct accu_result *result)
{
    if (!claim_si(result))
        return;
    startup_begin(SI_BURST_RESET_4, 2 * ABSENT_ARMS);
    struct joybus_info info;
    struct accu_si_poll_window info_window;
    if (detect_controllers(ALL_PORTS, &info, &info_window)) {
        startup_report.failed = STARTUP_PREFLIGHT;
        startup_publish(result);
        return;
    }
    startup_report.present = info.connected;
    if (info.connected != ABSENT_EXPECTED_MASK || info.unsupported) {
        accu_skip(result, ACCU_SKIP_CONTROLLER_FIXTURE | info.connected);
        return;
    }
    startup_report.mask = ALL_PORTS;

    volatile uint8_t *const command = (void *)uncached_scratch()->packet;
    disable_interrupts();
    for (unsigned i = 0; i < startup_report.planned; ++i) {
        const unsigned visit = i / ABSENT_ARMS;
        const unsigned arm = visit ? 2 * ABSENT_ARMS - 1 - i : i;
        struct startup_row *const r = &startup_report.rows[i];
        r->visit = visit;
        r->command = JOYBUS_RESET;
        startup_delay(count_now(), RESET_SETTLE_COUNT);
        for (unsigned n = 0; n < PACKET_BYTES; ++n)
            command[n] = controller_packet_byte(n, ALL_PORTS, JOYBUS_RESET);

        if (arm >= STARTUP_RESET_ARMS) {
            const unsigned late = arm - STARTUP_RESET_ARMS;
            r->gap = startup_gaps[STARTUP_GAPS - ABSENT_LATE_GAPS + late];
            r->mode = 2;
            startup_reset_header(r, &startup_report.headers[visit * ABSENT_LATE_GAPS + late]);
        } else {
            r->gap = startup_gaps[arm / 2];
            r->mode = arm & 1u;
            startup_exchange(r, r->mode);
        }
        if (!(r->failed & (STARTUP_PREFLIGHT | STARTUP_WR | STARTUP_RD))) {
            struct joybus_info reply;
            if (check_identify(UncachedAddr(visibility_packet), ALL_PORTS, JOYBUS_RESET, &reply) ||
                reply.connected != ABSENT_EXPECTED_MASK || reply.unsupported)
                r->failed |= STARTUP_REPLY;
        }
        startup_report.failed |= r->failed;
        ++startup_report.completed;
        if (r->failed & (STARTUP_PREFLIGHT | STARTUP_WR | STARTUP_RD))
            break;
    }
    enable_interrupts();
    if (startup_report.completed == startup_report.planned) {
        for (unsigned visit = 0; visit < 2; ++visit) {
            const unsigned origin = visit ? 2 * ABSENT_ARMS - 1 : 0;
            const struct startup_row *const early = &startup_report.rows[origin];
            const struct startup_row *const later = &startup_report.rows[visit ? origin - 4 : origin + 4];
            if (later->rd.irq[1] - later->rd.issue[0] >= early->rd.irq[0] - early->rd.issue[1])
                startup_report.failed |= STARTUP_PREPARATION;
        }
    }
    startup_publish(result);
}

static ABSENT_LATE(profile) void si_reset_four_profile(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_SI_RESET_ABSENT_SCOPE)
        si_reset_absent(result);
    else
        si_reset_four_scope(result);
}
