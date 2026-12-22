#define SEM_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.119.rsp_semaphore." #name)))

enum { SEM_MAGIC = 0x53454d31, SEM_ROWS = 22, SEM_DMEM = 0x100, SEM_WORKER_WORDS = 16 };
enum { SEM_PAIR, SEM_HANDOFF, SEM_DISCARD, SEM_WRITE };
enum { SEM_CPU, SEM_RSP };
enum { SEM_READ_ONE, SEM_READ_PAIR, SEM_DROP_ONE, SEM_DROP_READ, SEM_STORE };
enum { SEM_BAD_VALUE = 0x100 };
#define SEM_UNUSED UINT32_MAX
#define SEM_ADDR 0xa404001cu
#define SEM_MFC0(rt) (0x40003800u | ((rt) << 16))

struct sem_phase {
    uint32_t status, pc, mi;
};
struct sem_row {
    uint32_t kind, first, second, held, operand, seed, flags, value[2];
    struct sem_phase phase[2];
};
struct sem_report {
    uint32_t magic, version, count, flags, stride, reg, imem, dmem, final_clear;
    uint32_t before[4], after[4];
    struct sem_row rows[SEM_ROWS];
};
_Static_assert(sizeof(struct sem_row) == 60 && offsetof(struct sem_report, rows) == 68 &&
               sizeof(struct sem_report) <= ACCU_probe_packet_BYTES, "SEM1 raw packet layout");

static volatile uint32_t *const semaphore = (void *)SEM_ADDR;

static SEM_TEXT(clear) void sem_clear(void)
{
    *semaphore = 0;
    sync_bus();
}

static SEM_TEXT(cleanup) void sem_cleanup(void)
{
    sp[4] = STOP_SP;
    sem_clear();
    accu_probe_restore_sp_video();
}

static SEM_TEXT(phase) uint32_t sem_run_phase(unsigned agent, unsigned op, uint32_t operand,
                                             struct sem_phase *phase, uint32_t *values)
{
    uint32_t a = 0, b = 0;
    bool completed = true;
    if (agent == SEM_RSP) {
        uint32_t first = 0, second = 0;
        if (op == SEM_STORE)
            first = 0x40813800; /* MTC0 r1, c7 */
        else {
            first = SEM_MFC0(op == SEM_DROP_ONE || op == SEM_DROP_READ ? 0u : 1u);
            if (op == SEM_READ_PAIR || op == SEM_DROP_READ)
                second = SEM_MFC0(2u);
        }
        const uint32_t worker[SEM_WORKER_WORDS] = {
            0xac010108, 0xac02010c,       /* Preserve the scalar registers. */
            0x34010000u | operand, 0x34020000,
            first, second, 0, 0,
            0xac010100, 0xac020104,       /* Export after both semaphore slots. */
            0x8c010108, 0x8c02010c, 0, 0,
            0x0000000d, 0,
        };
        dmem[SEM_DMEM / 4 - 1] = GUARD;
        dmem[SEM_DMEM / 4] = dmem[SEM_DMEM / 4 + 1] = SEM_UNUSED;
        dmem[SEM_DMEM / 4 + 4] = ~GUARD;
        completed = auxiliary(worker, worker + SEM_WORKER_WORDS);
        a = dmem[SEM_DMEM / 4];
        b = dmem[SEM_DMEM / 4 + 1];
    } else if (op == SEM_STORE) {
        *semaphore = operand;
        sync_bus();
    } else if (op == SEM_READ_PAIR) {
        __asm__ volatile("lw %0,0(%2)\n\tlw %1,0(%2)"
                         : "=&r"(a), "=&r"(b) : "r"(semaphore) : "memory");
    } else {
        a = *semaphore;
        sync_bus();
    }

    *phase = (struct sem_phase){ .status = sp[4], .pc = *pc, .mi = *mi };
    uint32_t flags = 0;
    if (!completed || (phase->status & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED ||
        (phase->mi & SP_IRQ))
        flags |= BAD_RSP;
    if (agent == SEM_RSP &&
        (dmem[SEM_DMEM / 4 - 1] != GUARD || dmem[SEM_DMEM / 4 + 4] != ~GUARD ||
         a == SEM_UNUSED || b == SEM_UNUSED))
        flags |= BAD_DATA;

    if (op == SEM_READ_ONE || op == SEM_READ_PAIR)
        values[0] = a;
    if (op == SEM_READ_PAIR)
        values[1] = b;
    if (op == SEM_DROP_READ)
        values[1] = b;
    return flags;
}

static SEM_TEXT(visit) void sem_visit(struct sem_row *row)
{
    sem_clear();
    row->seed = row->value[0] = row->value[1] = SEM_UNUSED;
    if (row->held)
        row->seed = *semaphore;
    sync_bus();

    if (row->kind == SEM_PAIR) {
        row->flags = sem_run_phase(row->first, SEM_READ_PAIR, 0, &row->phase[0], row->value);
    } else if (row->kind == SEM_HANDOFF) {
        row->flags = sem_run_phase(row->first, SEM_READ_ONE, 0, &row->phase[0], row->value);
        row->flags |= sem_run_phase(row->second, SEM_READ_ONE, 0, &row->phase[1], &row->value[1]);
    } else if (row->kind == SEM_DISCARD) {
        if (row->second == SEM_RSP) {
            row->flags = sem_run_phase(SEM_RSP, SEM_DROP_READ, 0, &row->phase[0], row->value);
        } else {
            row->flags = sem_run_phase(SEM_RSP, SEM_DROP_ONE, 0, &row->phase[0], row->value);
            row->flags |= sem_run_phase(SEM_CPU, SEM_READ_ONE, 0, &row->phase[1], &row->value[1]);
        }
    } else {
        row->flags = sem_run_phase(row->first, SEM_STORE, row->operand, &row->phase[0], row->value);
        row->flags |= sem_run_phase(row->second, SEM_READ_PAIR, 0, &row->phase[1], row->value);
    }

    if ((row->held && row->seed != 0) || row->value[1] != 1 ||
        (row->kind != SEM_DISCARD && (row->operand ? row->value[0] > 1 : row->value[0] != 0)))
        row->flags |= SEM_BAD_VALUE;
}

static SEM_TEXT(run) void sem_run(struct accu_result *result)
{
    if (!accu_probe_claim_sp_video(result))
        return;
    accu_on_cleanup(sem_cleanup);
    accu_vi_stop_scanout();

    struct sem_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct sem_report){
        .magic = SEM_MAGIC, .version = 1, .stride = sizeof(struct sem_row),
        .reg = SEM_ADDR, .imem = RVI_IMEM, .dmem = SEM_DMEM, .final_clear = SEM_UNUSED,
    };
    for (unsigned i = 0; i < 4; ++i)
        p->before[i] = sp[i];

    /* The claim rejects a running or DMA-active SP. Keep other DMA
       engines idle and leave SP DMA length registers untouched. */
    if ((*dpc & 0x742) || ai[2] || ai[1] || (ai[3] & 0xc0000000u) || ((*pi | *si) & 3)) {
        p->flags = BAD_SETUP;
    } else {
        for (unsigned first = SEM_CPU; first <= SEM_RSP; ++first)
            for (unsigned second = SEM_CPU; second <= SEM_RSP; ++second) {
                struct sem_row *row = &p->rows[p->count++];
                *row = (struct sem_row){ .kind = first == second ? SEM_PAIR : SEM_HANDOFF,
                                         .first = first, .second = second };
                sem_visit(row);
            }
        for (unsigned reader = SEM_CPU; reader <= SEM_RSP; ++reader) {
            struct sem_row *row = &p->rows[p->count++];
            *row = (struct sem_row){ .kind = SEM_DISCARD, .first = SEM_RSP, .second = reader };
            sem_visit(row);
        }
        for (unsigned writer = SEM_CPU; writer <= SEM_RSP; ++writer)
            for (unsigned reader = SEM_CPU; reader <= SEM_RSP; ++reader)
                for (unsigned held = 0; held <= 1; ++held)
                    for (unsigned value = 0; value <= 1; ++value) {
                        struct sem_row *row = &p->rows[p->count++];
                        *row = (struct sem_row){ .kind = SEM_WRITE, .first = writer, .second = reader,
                                                 .held = held, .operand = value };
                        sem_visit(row);
                    }
    }
    for (unsigned i = 0; i < p->count; ++i)
        p->flags |= p->rows[i].flags;
    for (unsigned i = 0; i < 4; ++i)
        p->after[i] = sp[i];
    if (memcmp(p->before, p->after, sizeof p->before))
        p->flags |= BAD_RSP;
    sem_clear();
    p->final_clear = *semaphore;
    sem_clear();
    if (p->final_clear)
        p->flags |= SEM_BAD_VALUE;

    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct sem_report, rows) + p->count * p->stride);
    accu_exact(result, p->flags, 0);
}

#undef SEM_UNUSED
#undef SEM_ADDR
#undef SEM_MFC0
#undef SEM_TEXT
