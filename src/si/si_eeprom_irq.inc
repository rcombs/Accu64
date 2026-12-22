/* CPU interrupt delivery for the same read-only EEPROM packet shapes. */
#include "si_eeprom_irq_layout.h"

#define EIRQ_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.2.si_eeprom_irq." #name)))
#define EIRQ_DATA __attribute__((section(".rodata.accu64.after_scopes.final.2.si_eeprom_irq")))

enum {
    EIRQ_MAGIC = 0x53454431, MODES = 5, PHASES = 6, GAPS = 2, OPS = 2,
    EIRQ_ARMS = MODES * PHASES * GAPS * OPS, EIRQ_VISITS = EIRQ_ARMS * 2,
    EIRQ_BAD_SETUP = 1, EIRQ_BAD_WR = 2, EIRQ_BAD_RD = 4, EIRQ_BAD_PACKET = 8,
    EIRQ_BAD_SAVE = 16, EIRQ_BAD_DEVICE = 32,
    EIRQ_STATUS_MASK = 0xff07, EIRQ_IP2 = 0x400, EIRQ_SI_MASK = 0x101f,
    EIRQ_ALL_MI = 0x3f, EIRQ_CLEAR_MI_MASKS = 0x555,
};
static const uint8_t eirq_slides[PHASES] EIRQ_DATA = {0, 1, 2, 4, 8, 16};
static const uint16_t eirq_gaps[GAPS] EIRQ_DATA = {12288, 34816};

enum { EIRQ_CODE_OFFSET = 0x4800, EIRQ_CODE_BYTES = 0x400, EIRQ_WORK_OFFSET = 0x5000, EIRQ_REPORT_OFFSET = 0x10000 };
#define eirq_code (accu_scratch + EIRQ_CODE_OFFSET)
#define eirq_work (*(struct eirq_workspace *)(accu_scratch + EIRQ_WORK_OFFSET))

struct eirq_stamp {
    uint32_t mode, masked, slide, resume_pc, end_pc, direction, deadline, gate;
    uint32_t issue_lo, issue_hi, work, raw_lo, raw_hi, raw_mi;
    uint32_t entry, cause, epc, handler_status, ack_lo, ack_hi;
    uint32_t clear_lo, clear_hi, clear_mi, eret, resume, foreground, sum, exit_status;
};
struct eirq_workspace {
    struct eirq_stamp stamp;
    uint32_t saved_status, saved_mi, vector[2];
    bool installed;
};
struct eirq_dma { struct eirq_stamp stamp; struct si_bus_sample drained, cleared; };
struct eirq_row {
    uint32_t visit, delay, mode, gap, command, block, failed;
    struct eirq_dma wr, rd;
    uint32_t reply[WORDS];
};
struct eirq_capture {
    uint32_t magic, version, ready, id, completed, planned, failed, tv;
    uint32_t code, handler, resumed, tx, rx, initial_mi_mask, initial_status, reserved;
    uint32_t before[STARTUP_SAVE_WORDS], after[STARTUP_SAVE_WORDS];
    struct eirq_row rows[EIRQ_VISITS];
};
#define eirq_report (*(struct eirq_capture *)(ACCU_SCRATCH(probe_packet) + EIRQ_REPORT_OFFSET))
_Static_assert(sizeof(struct eirq_stamp) == EIRQ_BYTES && offsetof(struct eirq_stamp, entry) == EIRQ_ENTRY &&
               offsetof(struct eirq_stamp, foreground) == EIRQ_FOREGROUND &&
               sizeof(struct eirq_dma) == 152 && sizeof(struct eirq_row) == 396 &&
               offsetof(struct eirq_capture, rows) == 1088 && sizeof(eirq_report) + EIRQ_REPORT_OFFSET <= ACCU_probe_packet_BYTES &&
               EIRQ_REPORT_OFFSET >= sizeof(startup_report),
               "EEPROM IRQ scratch and wire layout");
_Static_assert(EIRQ_CODE_OFFSET % 32 == 0 && EIRQ_WORK_OFFSET % 16 == 0 &&
               EIRQ_CODE_OFFSET + EIRQ_CODE_BYTES <= EIRQ_WORK_OFFSET &&
               EIRQ_WORK_OFFSET + sizeof(struct eirq_workspace) <= ACCU_PROBE_PACKET_OFFSET &&
               (EIRQ_CODE_OFFSET & 0x3fff) > 0x19f &&
               (EIRQ_CODE_OFFSET & 0x3fff) + EIRQ_CODE_BYTES <= 0x4000,
               "The warmed body and the exception vector use disjoint I-cache indices");

extern const uint8_t si_eirq_body[], si_eirq_slide[], si_eirq_vector[], si_eirq_resume[], si_eirq_end[];
extern const uint8_t si_eirq_hot[], si_eirq_hot_end[], si_eirq_wait[], si_eirq_wait_end[];
extern void inthandler(void);

static EIRQ_LATE(pc) uint32_t eirq_pc(const uint8_t *label)
{
    return (uint32_t)(uintptr_t)eirq_code + (label - si_eirq_body);
}

static EIRQ_LATE(set_vector) void eirq_set_vector(uint32_t jump, uint32_t slot)
{
    volatile uint32_t *const vector = (void *)0x80000180u;
    vector[0] = jump;
    vector[1] = slot;
    data_cache_hit_writeback((void *)vector, 8);
    inst_cache_hit_invalidate((void *)vector, 8);
}

static EIRQ_LATE(status) uint32_t eirq_status(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$12" : "=r"(value));
    return value;
}

static EIRQ_LATE(set_status) void eirq_set_status(uint32_t value)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(value) : "memory");
}

static EIRQ_LATE(restore) void eirq_restore(void)
{
    if (!eirq_work.installed)
        return;
    /* Leave SI masked until the ordinary SI owner drains and restores it. */
    eirq_set_vector(eirq_work.vector[0], eirq_work.vector[1]);
    unsigned command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= ((eirq_work.saved_mi & (1u << i)) ? 2u : 1u) << (i * 2);
    *mi_mask = command;
    fence();
    eirq_work.installed = false;
    eirq_set_status(eirq_work.saved_status);
}

static EIRQ_LATE(release) void eirq_release(void)
{
    eirq_restore();
    release_si();
}

static EIRQ_LATE(install) bool eirq_install(void)
{
    volatile const uint32_t *const vector = (void *)0x80000180u;
    const unsigned bytes = si_eirq_end - si_eirq_body;
    const uint32_t original = 0x08000000 | ((uint32_t)(uintptr_t)inthandler >> 2 & 0x03ffffff);
    const uint32_t status = eirq_status();
    if (bytes > EIRQ_CODE_BYTES || bytes % 32 || vector[0] != original || vector[1] ||
        (status & 0x0040001e) || (*mi_mask & MI_SI))
        return false;
    memset(&eirq_work, 0, sizeof eirq_work);
    eirq_work.saved_status = status;
    eirq_work.saved_mi = *mi_mask & EIRQ_ALL_MI;
    eirq_work.vector[0] = vector[0];
    eirq_work.vector[1] = vector[1];
    memcpy(eirq_code, si_eirq_body, bytes);
    data_cache_hit_writeback(eirq_code, bytes);
    inst_cache_hit_invalidate(eirq_code, bytes);
    accu_on_cleanup(eirq_release);
    eirq_set_status((status & ~EIRQ_STATUS_MASK) | EIRQ_IP2);
    eirq_work.installed = true;
    /* The only allowed CPU interrupt is IP2 from MI.SI. The CP0 timer
       remains free-running, with its delivery masked along with VI. */
    *mi_mask = (EIRQ_CLEAR_MI_MASKS & ~MI_MASK_CLEAR_SI) | MI_MASK_SET_SI;
    fence();
    eirq_set_vector(0x08000000 | (eirq_pc(si_eirq_vector) >> 2 & 0x03ffffff), 0x401b4800);
    return (*mi_mask & EIRQ_ALL_MI) == MI_SI;
}

static EIRQ_LATE(score) bool eirq_score(const struct eirq_stamp *s)
{
    if (s->gate - s->deadline >= 64 || s->issue_lo - s->gate >= 64 ||
        s->issue_hi - s->issue_lo >= 256 || s->work - s->issue_hi >= 64)
        return false;
    if (s->mode == EIRQ_RAW)
        return (s->raw_mi & MI_SI) && s->raw_hi - s->issue_lo < WINDOW_COUNT &&
               s->raw_lo - s->issue_lo <= s->raw_hi - s->issue_lo && !s->entry;

    const bool wait = s->mode >= EIRQ_WAIT;
    const uint32_t first = eirq_pc(wait ? si_eirq_wait : si_eirq_hot);
    const uint32_t end = eirq_pc(wait ? si_eirq_wait_end : si_eirq_hot_end);
    if ((s->cause & 0x47c) != EIRQ_IP2 || (s->handler_status & EIRQ_STATUS_MASK) != 0x403 ||
        (s->exit_status & EIRQ_STATUS_MASK) != EIRQ_IP2 ||
        s->epc < first || s->epc >= end || (s->epc & 3) ||
        s->entry - s->work >= WINDOW_COUNT || s->ack_lo - s->entry >= 256 ||
        s->ack_hi - s->ack_lo >= 256 || s->eret - s->ack_hi >= 4096 ||
        s->resume - s->eret >= 256 || s->foreground - s->resume >= 256 ||
        (wait ? s->sum != 0 : !s->sum || s->sum % 31))
        return false;
    if (s->mode == EIRQ_ACK || s->mode == EIRQ_ACK_WAIT)
        return !(s->clear_mi & MI_SI) && s->clear_hi - s->ack_lo <= s->eret - s->ack_lo &&
               s->clear_lo - s->ack_lo <= s->clear_hi - s->ack_lo;
    return !s->clear_lo && !s->clear_hi && !s->clear_mi;
}

static EIRQ_LATE(transfer) bool eirq_transfer(struct eirq_dma *dma, unsigned mode, unsigned delay,
                                             unsigned direction, uint32_t address, uint32_t deadline)
{
    if ((si[SI_STATUS] & EIRQ_SI_MASK) || (*mi_irq & MI_SI))
        return false;
    struct eirq_stamp *const sample = &eirq_work.stamp;
    *sample = (struct eirq_stamp){
        .mode = mode, .masked = (eirq_work.saved_status & ~EIRQ_STATUS_MASK) | EIRQ_IP2,
        .slide = eirq_pc(si_eirq_slide) - delay * 4, .resume_pc = eirq_pc(si_eirq_resume),
        .end_pc = eirq_pc(si_eirq_end), .direction = (uint32_t)(uintptr_t)(si + direction),
        .deadline = deadline,
    };
    si[SI_DRAM] = address;
    fence();
    ((void (*)(struct eirq_stamp *))eirq_code)(sample);
    dma->stamp = *sample;
    if (!wait_idle())
        return false;
    dma->drained = sample_si_bus(0);
    /* The raw arm still owns a pending IRQ. A delivery arm must have
       cleared it before this cleanup ACK, even with no observer in EXL. */
    const unsigned pending = mode == EIRQ_RAW ? SI_INTERRUPT : 0;
    acknowledge();
    dma->cleared = sample_si_bus(0);
    return eirq_score(sample) && dma->drained.cursor == address + 56 &&
           dma->cleared.cursor == dma->drained.cursor &&
           (dma->drained.status & EIRQ_SI_MASK) == pending &&
           !!(dma->drained.mi & MI_SI) == !!pending &&
           !(dma->cleared.status & EIRQ_SI_MASK) && !(dma->cleared.mi & MI_SI);
}

static EIRQ_LATE(row) void eirq_row(struct eirq_row *r)
{
    volatile uint32_t *const backing = UncachedAddr(visibility_packet);
    const struct startup_row command = {.command = r->command, .block = r->block};
    /* Match the existing padded STATUS and block-0x30 unpadded READ. */
    volatile uint32_t *const tx = uncached_scratch()->packet;
    for (unsigned i = 0; i < WORDS; ++i)
        tx[i] = UINT32_MAX;
    tx[0] = 0;
    tx[1] = r->command ? 0x02080400 | r->block : 0xff010300;
    if (r->command) {
        tx[2] = tx[3] = 0;
        tx[4] = 0xfeffffff;
    } else {
        tx[3] = 0xfeffffff;
    }
    tx[WORDS - 1] = 0xffffff01;
    for (unsigned i = 0; i < ZONE_WORDS; ++i)
        backing[i] = i < WORDS ? burst_sentinel(i) : guard_word(0, i);
    changed_packet = true;
    const uint32_t launch = (count_now() + 4096) & ~63u;
    if (!eirq_transfer(&r->wr, r->mode, r->delay, SI_WRITE, eirq_report.tx, launch)) {
        r->failed = EIRQ_BAD_WR;
        return;
    }
    const uint32_t read_launch = r->wr.stamp.issue_hi + r->gap;
    if (!eirq_transfer(&r->rd, r->mode, r->delay, SI_READ, eirq_report.rx, read_launch)) {
        r->failed = EIRQ_BAD_RD;
        return;
    }

    for (unsigned i = 0; i < WORDS; ++i)
        r->reply[i] = backing[i];
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        if (backing[i] != guard_word(0, i))
            r->failed |= EIRQ_BAD_PACKET;
    volatile const uint8_t *const packet = (const void *)uncached_scratch()->packet;
    const uint8_t *const reply = (const void *)r->reply;
    const unsigned header = eeprom_header(&command);
    const unsigned first = header + (r->command ? 4 : 3);
    const unsigned len = r->command ? 8 : 3;
    for (unsigned i = 0; i < PACKET_BYTES; ++i) {
        if (i == header + 1 || (i >= first && i < first + len))
            continue;
        if (reply[i] != (i == PACKET_BYTES - 1 ? 0 : packet[i]))
            r->failed |= EIRQ_BAD_PACKET;
    }
    if (reply[header + 1] != len ||
        (r->command ? memcmp(reply + first, eirq_report.before + 2 * r->block, len) != 0 :
                      reply[first] || reply[first + 1] != 0x80 || (reply[first + 2] & 0x80)))
        r->failed |= EIRQ_BAD_PACKET;
}

static EIRQ_LATE(publish) void eirq_publish(struct accu_result *r)
{
    eirq_report.ready = 1;
    data_cache_hit_writeback(&eirq_report, sizeof eirq_report);
    accu_probe_capture(eirq_report.id, &eirq_report, sizeof eirq_report);
    accu_exact(r, eirq_report.failed, 0);
}

EIRQ_LATE(scope) void accu_si_eeprom_irq_scope(struct accu_result *result)
{
    if (!claim_si(result))
        return;
    startup_begin(EEPROM_READ_TIMING_ID, STARTUP_ROWS);
    memset(&eirq_report, 0, sizeof eirq_report);
    eirq_report.magic = EIRQ_MAGIC;
    eirq_report.version = 1;
    eirq_report.id = EEPROM_READ_TIMING_ID;
    eirq_report.planned = EIRQ_VISITS;
    eirq_report.tv = get_tv_type();
    eirq_report.code = eirq_pc(si_eirq_body);
    eirq_report.handler = eirq_pc(si_eirq_vector);
    eirq_report.resumed = eirq_pc(si_eirq_resume);
    eirq_report.tx = physical(uncached_scratch()->packet);
    eirq_report.rx = physical(visibility_packet);
    eirq_report.initial_status = eirq_status();
    eirq_report.initial_mi_mask = *mi_mask;

    /* Keep the original read-only packet, EEPROM identity and full-save
       snapshots. Their normal transfers run outside the custom vector. */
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
        !startup_eeprom_image(eirq_report.before)) {
        eirq_report.failed = EIRQ_BAD_DEVICE;
        eirq_publish(result);
        return;
    }
    if (eirq_install()) {
        for (unsigned i = 0; i < EIRQ_VISITS; ++i) {
            unsigned arm = i < EIRQ_ARMS ? i : EIRQ_VISITS - 1 - i;
            struct eirq_row *const r = &eirq_report.rows[i];
            r->visit = i / EIRQ_ARMS;
            r->mode = arm % MODES;
            arm /= MODES;
            r->delay = eirq_slides[arm % PHASES];
            arm /= PHASES;
            r->gap = eirq_gaps[arm % GAPS];
            r->command = arm / GAPS ? 4 : 0;
            r->block = STARTUP_EEPROM_FIRST;
            eirq_row(r);
            eirq_report.failed |= r->failed;
            ++eirq_report.completed;
            if (r->failed & (EIRQ_BAD_WR | EIRQ_BAD_RD))
                break;
        }
    } else {
        eirq_report.failed = EIRQ_BAD_SETUP;
    }
    eirq_restore();
    if (wait_idle()) {
        acknowledge();
        if (!startup_eeprom_image(eirq_report.after) ||
            memcmp(eirq_report.before, eirq_report.after, sizeof eirq_report.before))
            eirq_report.failed |= EIRQ_BAD_SAVE;
    } else {
        eirq_report.failed |= EIRQ_BAD_SAVE;
    }
    eirq_publish(result);
}

#undef EIRQ_LATE
#undef EIRQ_DATA
