#include "si_serial_sp_fetch.h"
#include "si_serial_poll_turn.h"

enum {
    SFE_SCOPE = SFO_COMPACT, SFE_COMPACT = 0, SFE_MAGIC = 0x53464531, /* SFE1 */
    SFE_CACHED = 0, SFE_DMEM, SFE_IMEM, SFE_PLACES,
    SFE_POLL = 0, SFE_ARMS = 2, SFE_BODIES = 3,
    SFE_GROUP = SFE_PLACES * SFE_ARMS * SFE_BODIES,
    SFE_PHASES = 6, SFE_ROWS = SFE_GROUP * SFE_PHASES,
    SFE_BAD_SETUP = 1, SFE_BAD_PHASE = 2, SFE_BAD_RI = 4, SFE_BAD_SI = 8,
    SFE_BAD_BODY = 16, SFE_BAD_PACKET = 32, SFE_BAD_SP = 64,
    SFE_COMPACT_OFFSET = sizeof(struct ssf_packet),
};

static const uint32_t sfe_pc[SFE_PLACES] = {SSF_CODE + SFE_BODY_OFFSET, 0xa4000200, 0xa4001200};

struct sfe_sample {
    uint32_t pc, payload, origin, edge[2], ri[2], offer[2], pre[3], stamps[6], post[3], returned;
};
struct sfe_row {
    uint32_t phase, place, busy, length, flags, clocks;
    struct sfe_sample s;
    uint32_t completion[4], word, settled;
};
struct sfe_packet {
    uint32_t magic, version, profile, count, flags, initial_status, original, origin, vi[2];
    struct sfe_row rows[SFE_ROWS];
};

struct sfe_sp_save {
    uint32_t words[2][SPT_POLL_WORDS];
    unsigned count[2];
    bool active;
};

_Static_assert(offsetof(struct sfe_sample, edge) == SFE_EDGE &&
               offsetof(struct sfe_sample, pre) == SFE_PRE &&
               offsetof(struct sfe_sample, stamps) == SFE_STAMPS &&
               offsetof(struct sfe_sample, post) == SFE_POST &&
               offsetof(struct sfe_sample, returned) == SFE_RETURN &&
               offsetof(struct sfe_row, completion) - offsetof(struct sfe_row, s) == SFE_COMPLETION &&
               offsetof(struct sfe_packet, rows) == 40 && sizeof(struct sfe_row) == 136 &&
               SFE_COMPACT_OFFSET + sizeof(struct sfe_packet) + sizeof(struct sfe_sp_save) <= ACCU_probe_packet_BYTES &&
               SFE_BODY_OFFSET + SFE_BODY_WORDS * 4 <= SSF_OVERLAP_CODE_BYTES,
               "SFE1 scratch worker and packet layout");

extern const uint32_t sfe_image[], sfe_image_end[], sfe_offer_slot[];
extern const uint32_t sfe_long_body[SFE_BODY_WORDS], sfe_poll_body[SFE_SHORT];
/* This pair is inside the assembly image, outside the small-data area. */
extern const uint32_t sfe_body_return[];
enum { SFE_RETURN_WORDS = 2 };
typedef void sfe_worker(volatile struct sfe_sample *, unsigned);

static volatile struct sfe_sp_save *sfe_saved_sp(void)
{
    return UncachedAddr(ACCU_SCRATCH(probe_packet) +
                        ACCU_probe_packet_BYTES - sizeof(struct sfe_sp_save));
}

static void sfe_restore_sp(void)
{
    volatile struct sfe_sp_save *const save = sfe_saved_sp();
    if (!save->active)
        return;
    for (unsigned place = SFE_DMEM; place <= SFE_IMEM; ++place) {
        volatile uint32_t *const code = (volatile uint32_t *)(uintptr_t)sfe_pc[place];
        for (unsigned word = 0; word < save->count[place - SFE_DMEM]; ++word)
            code[word] = save->words[place - SFE_DMEM][word];
    }
    fence();
    save->active = false;
}

static void sfe_release(void)
{
    sfe_restore_sp();
    release_si_and_restore_video();
}

static void sfe_install(unsigned place, unsigned length, bool busy)
{
    ssf_patch((sfe_offer_slot - sfe_image) * 4, busy ? sfe_offer_slot[0] : 0);
    const unsigned instructions = length == SFE_POLL ? SFE_SHORT : length;
    uint32_t *const target = (void *)(uintptr_t)sfe_pc[place];
    uint32_t body[SFE_BODY_WORDS];
    memcpy(body, sfe_long_body, sizeof body);
    if (length == SFE_POLL)
        memcpy(body, sfe_poll_body, sizeof sfe_poll_body);
    memcpy(body + instructions, sfe_body_return, SFE_RETURN_WORDS * sizeof body[0]);
    if (place == SFE_CACHED)
        accu_install_code(target, body, sizeof body);
    else {
        volatile uint32_t *const code = target;
        for (unsigned word = 0; word < SFE_BODY_WORDS; ++word)
            code[word] = body[word];
        fence();
    }
}

static bool sfe_body_intact(unsigned place, unsigned length)
{
    const unsigned instructions = length == SFE_POLL ? SFE_SHORT : length;
    volatile const uint32_t *const code = UncachedAddr((void *)(uintptr_t)sfe_pc[place]);
    for (unsigned word = 0; word < SFE_BODY_WORDS; ++word) {
        uint32_t expected = sfe_long_body[word];
        if (word >= instructions && word < instructions + SFE_RETURN_WORDS)
            expected = sfe_body_return[word - instructions];
        else if (length == SFE_POLL && word < instructions)
            expected = sfe_poll_body[word];
        if (code[word] != expected)
            return false;
    }
    return true;
}

static void sfe_inspect(volatile struct sfe_row *row, uint32_t error)
{
    const volatile struct sfe_sample *const s = &row->s;
    const uint32_t half = s->stamps[1] - s->stamps[0];
    const uint32_t watched = SI_BUSY | SI_ERROR | SI_INTERRUPT;
    const uint32_t expected = (row->busy ? SI_BUSY : 0) | error;
    uint32_t clocks;
    if (!accu_count_phase_cycles(s->stamps, &clocks) ||
        2 * ((s->stamps[2] - s->origin) % 3) + half - 1 != row->phase)
        row->flags |= SFE_BAD_PHASE;
    else
        row->clocks = clocks;
    if (s->edge[1] - s->edge[0] > 128 ||
        s->offer[0] - s->edge[1] < 192 || s->post[2] - s->edge[0] > 1600 ||
        s->ri[0] != s->ri[1] || (s->ri[0] & (SSF_BANK | SSF_REFRESH)) != (SSF_BANK | SSF_REFRESH))
        row->flags |= SFE_BAD_RI;
    if ((s->pre[1] & watched) != expected || (s->post[1] & watched) != expected ||
        s->offer[1] - s->offer[0] < 32 || s->offer[1] - s->offer[0] > 128 ||
        s->stamps[2] - s->pre[2] > 64 || s->post[0] - s->stamps[3] > 8)
        row->flags |= SFE_BAD_SI;
    const bool signature = row->length == SFE_POLL
        ? ((s->returned ^ 0xa7u) & (SFE_SEED | SI_BUSY | SI_ERROR)) == (SFE_SEED | expected)
        : s->returned == ((SFE_SEED + row->length) ^ 0xa7u);
    if (!signature || !sfe_body_intact(row->place, row->length))
        row->flags |= SFE_BAD_BODY;
}

static void sfe_retire(volatile struct sfe_row *row, uint32_t original, uint32_t error)
{
    if (row->busy) {
        const uint32_t status = row->completion[2], mi = row->completion[3];
        if ((status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != (error | SI_INTERRUPT) ||
            !(mi & MI_SI)) {
            row->flags |= SFE_BAD_SI;
            return;
        }
        acknowledge();
    }

    row->word = pif_ram[0];
    if (row->word != (row->busy ? row->s.payload : original))
        row->flags |= SFE_BAD_PACKET;
    if (row->busy) {
        *(volatile uint32_t *)pif_ram = original;
        fence();
        if (!ssf_retire(error)) {
            row->flags |= SFE_BAD_SI;
            return;
        }
    }
    row->settled = si[SI_STATUS];
    if ((row->settled & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != error || (*mi_irq & MI_SI)) {
        row->flags |= SFE_BAD_SI;
        return;
    }
    for (unsigned word = 0; word < WORDS; ++word)
        if (pif_ram[word] != uncached_scratch()->saved[word]) {
            row->flags |= SFE_BAD_PACKET;
            return;
        }
    changed_packet = false;
}

static void sfe_score(struct accu_result *result, volatile const struct sfe_packet *p)
{
    if (p->flags) {
        accu_exact(result, p->flags, 0);
        return;
    }
    /* sfe_inspect checks the realized DPC-relative phase from the
       Count triplet. Exact opening costs repeat every three phases. */
    static const uint16_t sp_short[] __attribute__((section(".rodata.sfe_sp_short"))) = {302, 301, 303};
    static const uint8_t cached_poll_extra[] __attribute__((section(".rodata.sfe_cached_extra"))) = {88, 89, 88};
    for (unsigned i = 0; i < p->count; i += SFE_GROUP) {
        const unsigned phase = p->rows[i].phase;
        const bool reverse = phase & 1u;
        const volatile struct sfe_row *const group = &p->rows[i];
        uint32_t latest_lo = 0, earliest_hi = UINT32_MAX;
        for (unsigned j = 0; j < SFE_GROUP; ++j) {
            const volatile struct sfe_sample *const s = &group[j].s;
            const uint32_t lo = s->stamps[2] - s->edge[1];
            const uint32_t hi = s->stamps[2] - s->edge[0];
            latest_lo = lo > latest_lo ? lo : latest_lo;
            earliest_hi = hi < earliest_hi ? hi : earliest_hi;
        }
        if (latest_lo > earliest_hi) {
            accu_exact(result, SFE_BAD_RI, 0);
            return;
        }
        for (unsigned place = 0; place < SFE_PLACES; ++place) {
            const unsigned first = place * SFE_ARMS * SFE_BODIES;
            const int step = reverse ? -1 : 1;
            const volatile struct sfe_row *const idle =
                group + (reverse ? SFE_GROUP - 1 - first : first);
            const volatile struct sfe_row *const busy = idle + SFE_BODIES * step;
            const bool cached = place == SFE_CACHED;
            const int32_t short_clocks = cached ? 13 : sp_short[phase % 3];
            /* VR4300 UM §4.1.1 for cached issue. #1491 supplies the
               measured uncached SP fetch slope. */
            const int32_t slope = (SFE_LONG - SFE_SHORT) * (cached ? 1 : 30);
            const int32_t poll_extra = cached ? cached_poll_extra[phase % 3] : 84;
            const int32_t expected[SFE_BODIES] = {
                short_clocks, short_clocks + slope, short_clocks + poll_extra,
            };

            for (int body = 0; body < SFE_BODIES; ++body) {
                const int32_t a = idle[body * step].clocks;
                const int32_t b = busy[body * step].clocks;
                accu_timing_check(result, a, expected[body], expected[body]);
                accu_timing_check(result, b, expected[body], expected[body]);
                accu_timing_check(result, b - a, 0, 0);
            }
            accu_timing_check(result, (int32_t)idle[step].clocks - (int32_t)idle->clocks, slope, slope);
            accu_timing_check(result, (int32_t)busy[step].clocks - (int32_t)busy->clocks, slope, slope);
            accu_timing_check(result, (int32_t)idle[2 * step].clocks - (int32_t)idle->clocks,
                              poll_extra, poll_extra);
            accu_timing_check(result, (int32_t)busy[2 * step].clocks - (int32_t)busy->clocks,
                              poll_extra, poll_extra);
        }
    }
}

static void sfe_run(struct accu_result *result, volatile struct sfe_packet *p,
                    unsigned profile, uint32_t origin, uint32_t original, uint32_t initial_status)
{
    data_cache_hit_writeback_invalidate(CachedAddr((const void *)p), sizeof *p);
    memset((void *)p, 0, offsetof(struct sfe_packet, rows));
    p->magic = SFE_MAGIC;
    p->version = 3;
    p->profile = profile;
    p->origin = origin;
    p->original = original;
    p->initial_status = initial_status;
    p->vi[0] = refresh_read(0xa4400000);
    p->vi[1] = refresh_read(0xa4400024);
    if (accu_refresh_devices_busy() ||
        (sfe_image_end - sfe_image) * 4 > SFE_BODY_OFFSET) {
        p->flags = SFE_BAD_SETUP;
        sfe_score(result, p);
        return;
    }
    volatile struct sfe_sp_save *const save = sfe_saved_sp();
    const uint32_t sp_status = refresh_read(0xa4040010);
    const uint32_t sp_pc = refresh_read(0xa4080000);
    const uint32_t sp_irq = *mi_irq & 1u;
    for (unsigned place = SFE_DMEM; place <= SFE_IMEM; ++place) {
        volatile const uint32_t *const code = (volatile const uint32_t *)(uintptr_t)sfe_pc[place];
        save->count[place - SFE_DMEM] = SFE_BODY_WORDS;
        for (unsigned word = 0; word < SFE_BODY_WORDS; ++word)
            save->words[place - SFE_DMEM][word] = code[word];
    }
    save->active = true;
    accu_install_code(ACCU_SCRATCH(ssf_code), sfe_image, (sfe_image_end - sfe_image) * 4);

    const bool compact = profile == SFE_COMPACT;
    const unsigned phases = compact ? 2 : SFE_PHASES;
    const unsigned bodies[SFE_BODIES] = {SFE_SHORT, SFE_LONG, SFE_POLL};
    const uint32_t error = initial_status & SI_ERROR;
    for (unsigned phase = 0; phase < phases; ++phase) {
        for (unsigned visit = 0; visit < SFE_GROUP; ++visit) {
            const unsigned cell = phase & 1u ? SFE_GROUP - 1 - visit : visit;
            const unsigned place = cell / (SFE_ARMS * SFE_BODIES);
            const unsigned busy = cell / SFE_BODIES % SFE_ARMS;
            const unsigned length = bodies[cell % SFE_BODIES];
            volatile struct sfe_row *const row = &p->rows[p->count];
            *row = (struct sfe_row){.phase = phase, .place = place, .busy = busy, .length = length,
                .s = {.pc = sfe_pc[place], .payload = original ^ 0x572c903au, .origin = origin}};
            sfe_install(place, length, busy);
            changed_packet = busy;
            ((sfe_worker *)ACCU_SCRATCH(ssf_code))(&row->s, phase | (busy << 8));
            sfe_retire(row, original, error);
            sfe_inspect(row, error);
            if (refresh_read(0xa4040010) != sp_status || refresh_read(0xa4080000) != sp_pc ||
                (*mi_irq & 1u) != sp_irq || accu_refresh_devices_busy())
                row->flags |= SFE_BAD_SP;
            ++p->count;
            p->flags |= row->flags;
            if (changed_packet)
                goto restore;
        }
    }

restore:
    sfe_restore_sp();
    sfe_score(result, p);
}

static size_t sfe_packet_bytes(const volatile struct sfe_packet *p)
{
    return offsetof(struct sfe_packet, rows) + p->count * sizeof *p->rows;
}

static void sfe_capture_scope(struct accu_result *result)
{
    (void)result;
    const struct sfo_packet *const sfo = (void *)ACCU_SCRATCH(probe_packet);
    const size_t sfo_bytes = offsetof(struct sfo_packet, rows) + sfo->count * sizeof *sfo->rows;
    const struct sfe_packet *const sfe = (const void *)((const uint8_t *)sfo + sfo_bytes);
    accu_probe_capture(SSF_ID, sfo, sfo_bytes + sfe_packet_bytes(sfe));
}

static void sfe_capture_default(struct accu_result *result)
{
    (void)result;
    const struct sfe_packet *const p = (void *)(ACCU_SCRATCH(probe_packet) + SFE_COMPACT_OFFSET);
    accu_probe_capture(SSF_ID, ACCU_SCRATCH(probe_packet), SFE_COMPACT_OFFSET + sfe_packet_bytes(p));
}
