#define AAC_CODE(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.120.ai_address_carry." #name)))
#define AAC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.120.ai_address_carry")))

enum {
    AAC_MAGIC = 0x41414331, AAC_ROWS = 16, AAC_BYTES = 0x1000, AAC_RAMP = 128,
    AAC_PAGE = 0x2000, AAC_BASE = 0x2000, AAC_NEXT = 0x8000, AAC_SYNC = 0x10000,
    AAC_SCREEN = 0x14000, AAC_SCREEN_BYTES = 320 * 240 * 2,
    AAC_EXTENT = AAC_BASE + AAC_SCREEN + AAC_SCREEN_BYTES,
};
enum { AAC_DIRECT, AAC_SHIFTED, AAC_QUEUED, AAC_IDLE };
enum { AAC_MARKER, AAC_PREVIOUS, AAC_SUCCESSOR, AAC_OFFERS };
enum { AAC_MARKER_ON, AAC_MARKER_OFF, AAC_HANDOFF, AAC_SUCCESSOR_ON, AAC_DRAIN, AAC_EDGES };
enum { AAC_ACK_MARKER, AAC_ACK_PREVIOUS, AAC_ACK_SUCCESSOR, AAC_ACKS };
#define AAC_CANARY UINT32_C(0x0001ffff)
#define aac_pcm ((uint32_t *)ACCU_SCRATCH(ai_pcm))

struct aac_edge {
    struct reading before, after;
};
struct aac_ack {
    struct bracket count;
    uint32_t before, after;
};
struct aac_row {
    uint32_t mode, exclusive_end, flags;
    struct offer offers[AAC_OFFERS];
    struct aac_edge edges[AAC_EDGES];
    struct aac_ack acks[AAC_ACKS];
};
struct aac_packet {
    uint32_t magic, version, count, flags, stride, tv, dacrate, precision, bytes, base, next, shifted, marker;
    uint32_t vi[VI_REGS], before[DEVICES], after[DEVICES], guards[4], pcm_errors;
    struct reading final;
    struct aac_row rows[AAC_ROWS];
};
_Static_assert(sizeof(struct aac_row) == 568 && offsetof(struct aac_packet, rows) == 188 &&
               sizeof(struct aac_packet) <= ACCU_probe_packet_BYTES &&
               (unsigned)AAC_EXTENT <= ACCU_ai_pcm_BYTES &&
               ((ACCU_SCRATCH_BASE + ACCU_ai_pcm_OFFSET + AAC_BASE) & 0x3fff) == 0,
               "AAC1 packet and guarded PCM layout");

static const int16_t aac_wave[] AAC_DATA = {
       0,   75,  150,  223,  294,  362,  427,  487,
     543,  594,  639,  677,  710,  735,  753,  764,
     768,  764,  753,  735,  710,  677,  639,  594,
     543,  487,  427,  362,  294,  223,  150,   75,
       0,  -75, -150, -223, -294, -362, -427, -487,
    -543, -594, -639, -677, -710, -735, -753, -764,
    -768, -764, -753, -735, -710, -677, -639, -594,
    -543, -487, -427, -362, -294, -223, -150,  -75,
};

static AAC_CODE(pcm_word) uint32_t aac_pcm_word(unsigned sample_index, unsigned stride)
{
    const unsigned last = AAC_BYTES / 4 - 1;
    const unsigned edge = sample_index < last - sample_index ? sample_index : last - sample_index;
    const int scale = edge < AAC_RAMP ? edge : AAC_RAMP;
    const uint16_t sample_value = (int32_t)aac_wave[(sample_index * stride) & 63] * scale / AAC_RAMP;
    return (uint32_t)sample_value << 16 | sample_value;
}

static AAC_CODE(pcm) unsigned aac_prepare_pcm(bool verify, uint32_t guards[4])
{
    static const unsigned offsets[] AAC_DATA = {AAC_NEXT, AAC_NEXT + AAC_PAGE, AAC_SYNC, AAC_SYNC + AAC_PAGE};
    static const unsigned strides[] AAC_DATA = {2, 4, 1, 1};
    unsigned errors = 0;
    if (!verify)
        memset(aac_pcm, 0, AAC_EXTENT);
    for (unsigned variant = 0; variant < 4; ++variant) {
        uint32_t *const words = aac_pcm + (AAC_BASE + offsets[variant]) / 4;
        const volatile uint32_t *const raw = UncachedAddr(words);
        for (unsigned i = 0; i < AAC_BYTES / 4; ++i) {
            const uint32_t expected = aac_pcm_word(i, strides[variant]);
            if (verify)
                errors += raw[i] != expected;
            else
                words[i] = expected;
        }
        if (variant < 2) {
            if (verify) {
                guards[variant * 2] = raw[-1];
                guards[variant * 2 + 1] = raw[AAC_BYTES / 4];
                errors += (raw[-1] != AAC_CANARY) + (raw[AAC_BYTES / 4] != ~AAC_CANARY);
            } else {
                words[-1] = AAC_CANARY;
                words[AAC_BYTES / 4] = ~AAC_CANARY;
            }
        }
    }
    if (!verify) {
        data_cache_hit_writeback(aac_pcm, AAC_EXTENT);
        sync_bus();
    }
    return errors;
}

static AAC_CODE(video) bool aac_video(uint32_t registers[VI_REGS], uint32_t address)
{
    const uint32_t mode[VI_REGS] = {
        VI_MODE, address, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x03ff0000, 0x000e0204, 0x200, 0x400,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != VI_CURRENT)
            vi[i] = mode[i];
    sync_bus();
    if (!accu_vi_start_scanout(VI_MODE, 0x006c02ec, 0x002501ff))
        return false;
    for (unsigned i = 0; i < VI_REGS; ++i)
        registers[i] = vi[i];
    return true;
}

static AAC_CODE(delay) void aac_delay(uint32_t start, uint32_t duration)
{
    while (TICKS_READ() - start < duration) {}
}

static AAC_CODE(offer) void aac_offer(struct offer *o, uint32_t address, uint32_t due)
{
    o->before = sample(0);
    o->address = address;
    o->length = AAC_BYTES;
    o->due = due;
    o->count.lo = TICKS_READ();
    ai[AI_ADDR] = address;
    ai[AI_LEN] = AAC_BYTES;
    sync_bus();
    o->count.hi = TICKS_READ();
    o->after = sample(0);
}

static AAC_CODE(edge) bool aac_edge(struct aac_edge *edge, uint32_t state, bool length, bool irq)
{
    const uint32_t start = TICKS_READ();
    struct reading current = sample(0);
    do {
        if ((current.status & (BUSY | FULL)) == state &&
            (current.confirmed & (BUSY | FULL)) == state &&
            !!current.length == length && (!irq || (current.mi & MI_AI))) {
            edge->after = current;
            return true;
        }
        edge->before = current;
        current = sample(0);
    } while (current.count.hi - start < TICKS_FROM_MS(120));
    edge->after = current;
    return false;
}

static AAC_CODE(ack) bool aac_ack(struct aac_ack *a)
{
    a->before = *mi;
    a->count = ack(&ai[AI_STATUS], 0);
    a->after = *mi;
    return (a->before & MI_AI) && !(a->after & MI_AI);
}

static bool aac_fifo(const struct reading *reading, uint32_t state)
{
    return (reading->status & (BUSY | FULL)) == state &&
           (reading->confirmed & (BUSY | FULL)) == state &&
           reading->length && reading->length <= AAC_BYTES && !(reading->length & 7);
}

static AAC_CODE(visit) unsigned aac_visit(struct aac_row *row, const struct aac_packet *p)
{
    unsigned flags = 0;
    const bool matrix = row->mode >= AAC_QUEUED;
    const bool queued = row->mode == AAC_QUEUED;
    const uint32_t successor = row->mode == AAC_SHIFTED ? p->shifted : p->next;
    const uint32_t now = TICKS_READ();
    aac_offer(&row->offers[AAC_MARKER], p->marker, now);
    if (!aac_edge(&row->edges[AAC_MARKER_ON], BUSY, true, true))
        return BAD_TIMEOUT;
    if (!aac_ack(&row->acks[AAC_ACK_MARKER]))
        flags |= BAD_IRQ;
    if (!aac_edge(&row->edges[AAC_MARKER_OFF], 0, false, false))
        return flags | BAD_TIMEOUT;
    aac_delay(row->edges[AAC_MARKER_OFF].after.count.hi, TICKS_FROM_MS(8));

    if (matrix) {
        struct offer *const previous = &row->offers[AAC_PREVIOUS];
        aac_offer(previous, row->exclusive_end - AAC_BYTES, TICKS_READ());
        if (!aac_fifo(&previous->after, BUSY))
            flags |= BAD_QUEUE;
        if (!aac_ack(&row->acks[AAC_ACK_PREVIOUS]))
            flags |= BAD_IRQ;
        if (!queued) {
            if (!aac_edge(&row->edges[AAC_HANDOFF], 0, false, false))
                return flags | BAD_TIMEOUT;
            aac_delay(row->edges[AAC_HANDOFF].after.count.hi, TICKS_FROM_MS(1));
        } else {
            aac_delay(previous->count.hi, 4096);
        }
    }

    struct offer *const next = &row->offers[AAC_SUCCESSOR];
    aac_offer(next, successor, TICKS_READ());
    const uint32_t expected = queued ? BUSY | FULL : BUSY;
    if (!aac_fifo(&next->after, expected))
        flags |= BAD_QUEUE;
    if (queued) {
        if (!aac_edge(&row->edges[AAC_HANDOFF], BUSY, true, true))
            return flags | BAD_TIMEOUT;
        row->edges[AAC_SUCCESSOR_ON] = row->edges[AAC_HANDOFF];
    } else if (!aac_edge(&row->edges[AAC_SUCCESSOR_ON], BUSY, true, true)) {
        return flags | BAD_TIMEOUT;
    }
    if (!aac_ack(&row->acks[AAC_ACK_SUCCESSOR]))
        flags |= BAD_IRQ;
    if (!aac_edge(&row->edges[AAC_DRAIN], 0, false, false))
        return flags | BAD_TIMEOUT;
    if (row->edges[AAC_DRAIN].after.mi & MI_AI)
        flags |= BAD_IRQ;
    aac_delay(row->edges[AAC_DRAIN].after.count.hi, TICKS_FROM_MS(24));
    return flags;
}

static AAC_CODE(run) void ai_address_carry(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    struct aac_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct aac_packet){
        .magic = AAC_MAGIC, .version = 1, .stride = sizeof(struct aac_row),
        .tv = get_tv_type(), .dacrate = DACRATE, .precision = 15, .bytes = AAC_BYTES,
        .base = PhysicalAddr(aac_pcm) + AAC_BASE,
        .next = PhysicalAddr(aac_pcm) + AAC_BASE + AAC_NEXT,
        .shifted = PhysicalAddr(aac_pcm) + AAC_BASE + AAC_NEXT + AAC_PAGE,
        .marker = PhysicalAddr(aac_pcm) + AAC_BASE + AAC_SYNC,
    };
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    devices(p->before);
    if (!quiet(p->before)) {
        p->flags = BAD_DEVICE;
    } else {
        aac_prepare_pcm(false, p->guards);
        if (!aac_video(p->vi, p->base + AAC_SCREEN)) {
            p->flags = BAD_BEAM;
        } else {
            ai[AI_RATE] = p->dacrate;
            ai[AI_BITRATE] = p->precision;
            ai[AI_CONTROL] = 1;
            (void)ack(&ai[AI_STATUS], 0);
            if (!drain_audio()) {
                p->flags = BAD_AUDIO;
            } else {
                /* Let a direct video/audio capture acquire the NTSC signal. */
                aac_delay(TICKS_READ(), TICKS_FROM_MS(7500));
                static const unsigned ends[] AAC_DATA = {0x1ff8, 0x2000, 0x4000};
                for (unsigned i = 0; i < AAC_ROWS; ++i) {
                    struct aac_row *const row = &p->rows[p->count++];
                    const unsigned order = i < AAC_ROWS / 2 ? i : AAC_ROWS - 1 - i;
                    row->mode = order < 2 ? order : AAC_QUEUED + ((order - 2) & 1);
                    if (row->mode >= AAC_QUEUED)
                        row->exclusive_end = p->base + ends[(order - 2) / 2];
                    row->flags = aac_visit(row, p);
                    p->flags |= row->flags;
                    if (row->flags & BAD_TIMEOUT)
                        break;
                }
            }
        }
        p->pcm_errors = aac_prepare_pcm(true, p->guards);
        if (p->pcm_errors)
            p->flags |= BAD_GUARD;
    }
    if (!drain_audio())
        p->flags |= BAD_AUDIO;
    ai[AI_CONTROL] = 0;
    (void)ack(&ai[AI_STATUS], 0);
    devices(p->after);
    if (!quiet(p->after))
        p->flags |= BAD_DEVICE;
    p->final = sample(0);
    accu_probe_capture(ACCU_AI_FIFO_PHASE, p, offsetof(struct aac_packet, rows) + p->count * p->stride);
    accu_exact(result, p->flags, 0);
}

#undef aac_pcm
#undef AAC_CANARY
#undef AAC_CODE
#undef AAC_DATA
