#include "rdp_medium_mixed_layout.h"

#define MIX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.63.medium_mixed")))
#define MIX_DATA __attribute__((section(".rodata.accu64.after_scopes.final.63.medium_mixed")))

enum { MIX_FIRST_MARK, MIX_SECOND_MARK, MIX_FULL, MIX_BUSY, MIX_READ_TAIL, MIX_WRITE_WORD, MIX_CURRENT };
enum {
    MIX_MAGIC = 0x4d525731, /* MRW1 */
    MIX_READ_BYTES = 320, MIX_WRITE_BYTES = 8, MIX_WRITE_SOURCE = QUEUE_SOURCE,
    MIX_READ_LOCAL = MEDIUM_LOCAL, MIX_WRITE_LOCAL = MEDIUM_QUEUE_LOCAL,
    MIX_FIRST_ON = 1, MIX_SECOND_ON = 2, MIX_TIGHT_GAP = 3,
};
struct mixed_cut { uint16_t kind, age; };
static const struct mixed_cut mixed_cuts[] MIX_DATA = {
    {MIX_FIRST_MARK, 0}, {MIX_SECOND_MARK, 0},
    {MIX_FULL, 1}, {MIX_FULL, 8},
    {MIX_BUSY, 1}, {MIX_BUSY, 12}, {MIX_BUSY, 60}, {MIX_BUSY, 120},
    {MIX_READ_TAIL, 1}, {MIX_READ_TAIL, 28}, {MIX_READ_TAIL, 72}, {MIX_READ_TAIL, 88}, {MIX_READ_TAIL, 120},
    {MIX_WRITE_WORD, 48}, {MIX_WRITE_WORD, 80}, {MIX_WRITE_WORD, 128},
    {MIX_WRITE_WORD, 192}, {MIX_WRITE_WORD, 240},
    {MIX_CURRENT, 48}, {MIX_CURRENT, 80}, {MIX_CURRENT, 128}, {MIX_CURRENT, 192}, {MIX_CURRENT, 240},
};
enum { MIX_CUTS = sizeof mixed_cuts / sizeof *mixed_cuts, MIX_ARMS = 2 * 2 * 2 * 4 * MIX_CUTS };

struct mixed_row {
    uint32_t sequence, flags, visit, mapped, write_first, gap, enabled, observer, cut;
    uint32_t before_status, before_mem, before_dram, before_rd, before_wr, ri_before, ri_after;
    struct medium_clock clock;
    struct span dp_drain;
    uint32_t sample, at_second_busy, worker_left, sp_status, sp_pc, sp_mem, sp_dram, sp_rd, sp_wr;
    uint32_t raw_mi, current, dpc_status, ack;
    uint32_t read_ram_hash, read_dmem_hash, write_ram_hash, write_dmem_hash;
};
struct mixed_report {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t read_source, write_dest, read_local, write_local;
    uint32_t first_pc, second_pc, probe_pc, cpu_pc, cpu_read, cpu_dpc, commands, command_end;
    uint32_t vi_control, vi_h, vi_v, vi_beam, mi_mask;
    struct mixed_row row[VISITS * MIX_ARMS];
};
#define mixed (*(struct mixed_report *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct mixed_row) == 176 && offsetof(struct mixed_report, row) == 92 &&
               sizeof mixed <= ACCU_probe_packet_BYTES, "Mixed SP DMA wire format and capacity");
_Static_assert(SEAM + MIX_READ_BYTES + 4 < MIX_WRITE_SOURCE &&
               MIX_WRITE_SOURCE + MIX_WRITE_BYTES + 4 < ACCU_medium_rows_BYTES &&
               MIX_READ_LOCAL + MIX_READ_BYTES + 4 < MIX_WRITE_LOCAL &&
               MIX_WRITE_LOCAL + MIX_WRITE_BYTES + 4 <= 4096,
               "Read and write payloads and guards do not overlap");

extern const uint32_t accu_mixed_rsp[], accu_mixed_rsp_end[], accu_mixed_first_addr[], accu_mixed_first_marker[];
extern const uint32_t accu_mixed_first[], accu_mixed_second_addr[], accu_mixed_second[], accu_mixed_immediate[];
extern const uint32_t accu_mixed_short_marker[], accu_mixed_probe[], accu_mixed_signal[];

static inline unsigned mixed_pc(const uint32_t *slot)
{
    return MEDIUM_RSP_ENTRY + 4 * (slot - accu_mixed_rsp);
}

static inline uint32_t mixed_ram_addr(bool write)
{
    return write ? mixed.write_dest : mixed.read_source;
}

static inline unsigned mixed_bytes(bool write)
{
    return write ? MIX_WRITE_BYTES : MIX_READ_BYTES;
}

static inline unsigned mixed_local(bool write)
{
    return write ? MIX_WRITE_LOCAL : MIX_READ_LOCAL;
}

static inline bool mixed_has(const struct mixed_row *r, bool write)
{
    return (r->enabled & (r->write_first == write ? MIX_FIRST_ON : MIX_SECOND_ON)) != 0;
}

static MIX_CODE bool mixed_data(struct mixed_row *r, bool write, bool prepare)
{
    const unsigned words = mixed_bytes(write) / 4;
    const uint32_t ram_seed = write ? QUEUE_SEED_RAM : SEED_RAM;
    const uint32_t local_seed = write ? QUEUE_SEED_LOCAL : SEED_LOCAL;
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | mixed_ram_addr(write));
    volatile uint32_t *const local = dmem + mixed_local(write) / 4;
    uint32_t hram = 2166136261u, hlocal = hram;
    unsigned errors = 0;
    for (int i = -1; i <= (int)words; ++i) {
        if (prepare) {
            ram[i] = tag(ram_seed, i);
            local[i] = tag(local_seed, i);
        } else {
            const bool copied = i >= 0 && i < (int)words && mixed_has(r, write);
            const uint32_t ram_word = ram[i], local_word = local[i];
            errors += ram_word != tag(copied && write ? local_seed : ram_seed, i);
            errors += local_word != tag(copied && !write ? ram_seed : local_seed, i);
            hram = (hram ^ ram_word) * 16777619u;
            hlocal = (hlocal ^ local_word) * 16777619u;
        }
    }
    if (!prepare) {
        if (write) {
            r->write_ram_hash = hram;
            r->write_dmem_hash = hlocal;
        } else {
            r->read_ram_hash = hram;
            r->read_dmem_hash = hlocal;
        }
    }
    return !errors;
}

static MIX_CODE void mixed_stage(const struct mixed_row *r)
{
    const bool first = r->enabled & MIX_FIRST_ON, second = r->enabled & MIX_SECOND_ON;
    const bool write_first = r->write_first;
    const bool late = r->observer >= MIX_FULL && r->observer <= MIX_READ_TAIL && r->cut >= MIXED_LATE_SLOT;
    const bool immediate = r->observer >= MIX_FULL && r->observer <= MIX_READ_TAIL && r->cut == 1;
    uint32_t tap = 0;
    if (r->observer == MIX_FULL)
        tap = QUEUE_READ_FULL;
    if (r->observer == MIX_BUSY)
        tap = QUEUE_READ_BUSY;
    if (r->observer == MIX_READ_TAIL)
        tap = QUEUE_READ_WORD | (MIX_READ_LOCAL + MIX_READ_BYTES - 4);
    dmem[MIXED_INPUT / 4] = mixed_ram_addr(write_first);
    dmem[MIXED_INPUT / 4 + 1] = mixed_bytes(write_first) - 1;
    dmem[MIXED_INPUT / 4 + 2] = mixed_local(write_first);
    dmem[MIXED_INPUT / 4 + 3] = mixed_pc(accu_mixed_second_addr) - 4 * (r->gap - MIX_TIGHT_GAP);
    dmem[MIXED_INPUT / 4 + 4] = mixed_ram_addr(!write_first);
    dmem[MIXED_INPUT / 4 + 5] = mixed_bytes(!write_first) - 1;
    dmem[MIXED_INPUT / 4 + 6] = mixed_local(!write_first);
    dmem[MIXED_INPUT / 4 + 7] = mixed_pc(accu_mixed_probe) - 4 * (late ? r->cut - MIXED_LATE_SLOT : 0);
    dmem[MIXED_RESULT / 4] = dmem[MIXED_RESULT / 4 + 1] = dmem[MIXED_RESULT / 4 + 2] = UINT32_MAX;
    const unsigned fa = accu_mixed_first_addr - accu_mixed_rsp;
    const unsigned sa = accu_mixed_second_addr - accu_mixed_rsp;
    imem[fa] = first ? accu_mixed_first_addr[0] : 0;
    imem[fa + 1] = first ? accu_mixed_first_addr[1] : 0;
    imem[sa] = second ? accu_mixed_second_addr[0] : 0;
    imem[sa + 1] = second ? accu_mixed_second_addr[1] : 0;
    imem[accu_mixed_first_marker - accu_mixed_rsp] = r->observer == MIX_FIRST_MARK ? QUEUE_MARKER : 0;
    imem[accu_mixed_first - accu_mixed_rsp] = first ? *accu_mixed_first | (write_first ? 0x800 : 0) : 0;
    /* A separate marker visit can sample the predecessor at the offer PC
       in its isolated arm. It never replaces an enabled second offer. */
    imem[accu_mixed_second - accu_mixed_rsp] = second ? *accu_mixed_second ^ (write_first ? 0x800 : 0) :
        r->observer == MIX_FIRST_MARK ? (QUEUE_READ_BUSY | 0x10000u) : 0;
    imem[accu_mixed_immediate - accu_mixed_rsp] = r->observer == MIX_SECOND_MARK ? QUEUE_MARKER :
                                                immediate ? tap : 0;
    imem[accu_mixed_short_marker - accu_mixed_rsp] = immediate ? QUEUE_MARKER : 0;
    imem[accu_mixed_probe - accu_mixed_rsp] = late ? tap : 0;
    imem[accu_mixed_signal - accu_mixed_rsp] = late ? QUEUE_MARKER : 0;
    *sp_pc = MEDIUM_RSP_ENTRY;
    fence();
}

static MIX_CODE bool mixed_prime(struct mixed_row *r)
{
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK |
            SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    sp[0] = mixed_local(r->write_first);
    sp[1] = mixed_ram_addr(r->write_first);
    dpc[3] = 0x15;
    dpc[0] = mixed.commands;
    dpc[1] = mixed.commands;
    fence();
    r->before_status = sp[4];
    struct span empty;
    if ((r->before_status & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED ||
        !wait_current(mixed.commands, false, &empty) || (*mi & (MI_SP | MI_DP)))
        return false;
    if (r->mapped) {
        dpc[0] = mixed.commands;
        fence();
    }
    return true;
}

static MIX_CODE unsigned mixed_visit(struct mixed_row *r)
{
    if (!mixed_prime(r))
        return BAD_SETUP;
    r->before_mem = sp[0];
    r->before_dram = sp[1];
    r->before_rd = sp[2];
    r->before_wr = sp[3];
    mixed_data(r, false, true);
    mixed_data(r, true, true);
    mixed_stage(r);
    r->ri_before = reg(RI_REFRESH);
    const bool cpu = r->observer >= MIX_WRITE_WORD;
    work.plan = (struct medium_plan){
        .dpc_end = r->mapped ? mixed.command_end : 0, .cpu_age = r->cut, .cause = !cpu,
        .address = r->observer == MIX_WRITE_WORD ? (0xa0000000u | (mixed.write_dest + MIX_WRITE_BYTES - 4)) :
                   r->observer == MIX_CURRENT ? (uintptr_t)&dpc[2] : 0,
    };
    typedef void (*run_fn)(const struct medium_plan *, struct medium_clock *, const void *);
    const void *const code = ACCU_SCRATCH(medium_code);
    ((run_fn)(uintptr_t)code)(&work.plan, &work.clock, code);
    r->clock = work.clock;
    r->sp_status = sp[4];
    r->sp_pc = *sp_pc;
    r->sp_mem = sp[0];
    r->sp_dram = sp[1];
    r->sp_rd = sp[2];
    r->sp_wr = sp[3];
    r->sample = cpu ? r->clock.value : dmem[MIXED_RESULT / 4];
    r->at_second_busy = dmem[MIXED_RESULT / 4 + 1];
    r->worker_left = dmem[MIXED_RESULT / 4 + 2];

    unsigned flags = 0;
    if (r->clock.release.hi - r->clock.release.lo >= 128 || r->clock.tap.hi - r->clock.tap.lo >= 128 ||
        (cpu && r->clock.tap.lo - r->clock.release.lo < r->cut))
        flags |= BAD_APERTURE;
    if ((r->sp_status & 15u) != 3 || r->sp_pc != mixed_pc(accu_mixed_rsp_end) || r->worker_left)
        flags |= BAD_SP;
    if (r->enabled) {
        const bool last_write = (r->enabled & MIX_SECOND_ON) ? !r->write_first : r->write_first;
        if (r->sp_mem != mixed_local(last_write) + mixed_bytes(last_write) ||
            r->sp_dram != mixed_ram_addr(last_write) + mixed_bytes(last_write) ||
            r->sp_rd != 0xff8 || r->sp_wr != 0xff8)
            flags |= BAD_SP;
    } else if (r->sp_mem != r->before_mem || r->sp_dram != r->before_dram ||
               r->sp_rd != r->before_rd || r->sp_wr != r->before_wr) {
        flags |= BAD_SP;
    }
    const bool received = mixed_data(r, false, false);
    const bool written = mixed_data(r, true, false);
    if (!received || !written)
        flags |= BAD_PAYLOAD;
    if ((r->observer == MIX_FULL || r->observer == MIX_BUSY) && r->sample > 1)
        flags |= BAD_WORD;
    if (r->observer == MIX_READ_TAIL || r->observer == MIX_WRITE_WORD) {
        const bool write = r->observer == MIX_WRITE_WORD;
        const unsigned word = mixed_bytes(write) / 4 - 1;
        const uint32_t old = tag(write ? QUEUE_SEED_RAM : SEED_LOCAL, word);
        const uint32_t new = tag(write ? QUEUE_SEED_LOCAL : SEED_RAM, word);
        if (r->sample != old && (!mixed_has(r, write) || r->sample != new))
            flags |= BAD_WORD;
    }
    if (r->observer == MIX_CURRENT &&
        (r->sample < mixed.commands || r->sample > (r->mapped ? mixed.command_end : mixed.commands) ||
         (r->sample & 7)))
        flags |= BAD_DP;
    if (r->mapped && !wait_current(mixed.command_end, true, &r->dp_drain))
        flags |= BAD_DP;
    r->raw_mi = *mi;
    r->current = dpc[2];
    r->dpc_status = dpc[3];
    if ((r->raw_mi & (MI_SP | MI_DP)) != (MI_SP | (r->mapped ? MI_DP : 0)) ||
        r->current != (r->mapped ? mixed.command_end : mixed.commands) || (r->dpc_status & DPC_ACTIVE))
        flags |= BAD_DP;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    *(volatile uint32_t *)0xa4300000u = 0x800;
    fence();
    r->ack = *mi;
    r->ri_after = reg(RI_REFRESH);
    if (r->ack & (MI_SP | MI_DP))
        flags |= BAD_ACK;
    return flags;
}

static MIX_CODE void mixed_score(void)
{
    /* Data and cursor probes retain the raw transitions. Allow one poll
       on either side of the independently observed offer markers. */
    accu_timing_relative();
    for (unsigned i = 0; i < mixed.complete; ++i) {
        const struct mixed_row *const r = &mixed.row[i];
        const bool tight = r->gap == MIX_TIGHT_GAP;
        if (r->observer == MIX_FIRST_MARK && r->enabled == MIX_FIRST_ON)
            accu_timing_in_range(r->at_second_busy, tight, tight);
        if (r->observer == MIX_FULL && r->cut == 1) {
            const bool second = r->enabled & MIX_SECOND_ON;
            accu_timing_in_range(r->sample, second, second);
        }
        if (r->observer <= MIX_SECOND_MARK) {
            const unsigned lo = r->observer == MIX_FIRST_MARK ? 34 : tight ? 39 : 159;
            const unsigned hi = r->observer == MIX_FIRST_MARK ? 59 : tight ? 64 : 184;
            const struct medium_clock *const t = &r->clock;
            if (t->value & CPU_SP_IP2) {
                const uint32_t open = t->negative.hi ? t->negative.lo : t->release.lo;
                accu_timing_overlaps(open - t->release.hi, t->tap.hi - t->release.lo, lo, hi);
            } else {
                accu_timing_at_most(t->tap.lo - t->release.hi, hi);
            }
        }
    }
}

MIX_CODE void accu_rdp_medium_mixed(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    memset(&mixed, 0, sizeof mixed);
    mixed.magic = MIX_MAGIC;
    mixed.version = 1;
    mixed.count = VISITS * MIX_ARMS;
    mixed.stride = sizeof(struct mixed_row);
    const uint32_t base = PhysicalAddr(ACCU_SCRATCH(medium_rows));
    mixed.read_source = base + SEAM;
    mixed.write_dest = base + MIX_WRITE_SOURCE;
    mixed.read_local = MIX_READ_LOCAL;
    mixed.write_local = MIX_WRITE_LOCAL;
    mixed.first_pc = mixed_pc(accu_mixed_first);
    mixed.second_pc = mixed_pc(accu_mixed_second);
    mixed.probe_pc = mixed_pc(accu_mixed_probe);
    mixed.cpu_pc = (uintptr_t)ACCU_SCRATCH(medium_code);
    mixed.cpu_read = mixed.cpu_pc + 4 * (accu_medium_cpu_read - accu_medium_cpu);
    mixed.cpu_dpc = mixed.cpu_pc + 4 * (accu_medium_cpu_dpc - accu_medium_cpu);
    mixed.commands = PhysicalAddr(ACCU_SCRATCH(medium_commands));
    mixed.command_end = mixed.commands + ACCU_medium_commands_BYTES;
    *mask = 0x556;
    fence();
    const size_t code_bytes = 4 * (accu_medium_cpu_end - accu_medium_cpu);
    const size_t rsp_words = accu_mixed_rsp_end - accu_mixed_rsp;
    if (!accu_probe_quiet_ntsc_video() || code_bytes > MEDIUM_CODE_BYTES ||
        MEDIUM_RSP_ENTRY + 4 * rsp_words > 4096 || reg(0xa4500004u) ||
        (reg(0xa450000cu) & 0xc0000000u) || ((reg(0xa4600010u) | reg(0xa4800018u)) & 3)) {
        mixed.flags = BAD_SETUP;
        goto finish;
    }
    vi[4] = 0;
    mixed.vi_control = vi[0];
    mixed.vi_h = vi[9];
    mixed.vi_v = vi[10];
    mixed.vi_beam = vi[4];
    mixed.mi_mask = *mask;
    if ((mixed.vi_control & 3) || mixed.vi_h || mixed.vi_v != 0x03ff0000u || mixed.mi_mask != MI_SP) {
        mixed.flags = BAD_SETUP;
        goto finish;
    }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(medium_rows), ACCU_medium_rows_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(medium_commands), ACCU_medium_commands_BYTES);
    accu_install_code(ACCU_SCRATCH(medium_code), accu_medium_cpu, code_bytes);
    volatile uint32_t *const commands = UncachedAddr(ACCU_SCRATCH(medium_commands));
    for (unsigned i = 0; i < ACCU_medium_commands_BYTES / 4; ++i)
        commands[i] = 0;
    commands[ACCU_medium_commands_BYTES / 4 - 2] = 0xe9000000u;
    for (unsigned i = 0; i < rsp_words; ++i)
        imem[i] = accu_mixed_rsp[i];
    fence();

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned step = 0; step < MIX_ARMS; ++step) {
            const unsigned cell = v ? MIX_ARMS - step - 1 : step;
            const unsigned group = cell / MIX_CUTS;
            const struct mixed_cut cut = mixed_cuts[cell % MIX_CUTS];
            struct mixed_row *const r = &mixed.row[mixed.complete++];
            r->sequence = mixed.complete;
            r->visit = v;
            r->mapped = group / 16;
            r->write_first = group / 8 % 2;
            r->gap = MIX_TIGHT_GAP + (group / 4 % 2 ? MIXED_DRAIN_GAP : 0);
            r->enabled = group % 4;
            r->observer = cut.kind;
            r->cut = cut.age;
            r->flags = mixed_visit(r);
            mixed.flags |= r->flags;
            if (r->flags & BAD_SETUP)
                goto finish;
        }
    for (unsigned i = 0; i < ACCU_medium_commands_BYTES / 4; ++i)
        if (commands[i] != (i == ACCU_medium_commands_BYTES / 4 - 2 ? 0xe9000000u : 0))
            mixed.flags |= BAD_PAYLOAD;
finish:
    const size_t bytes = offsetof(struct mixed_report, row) + mixed.complete * sizeof(struct mixed_row);
    data_cache_hit_writeback(&mixed, bytes);
    accu_probe_capture(RDP_SHORT_ROWS_ID, &mixed, bytes);
    accu_exact(result, mixed.flags, 0);
    if (!mixed.flags)
        mixed_score();
    C0_WRITE_STATUS(status);
}
