enum {
    ZLA_ID = 2872, ZLA_MAGIC = 0x5a4c4131, /* ZLA1 */
    ZLA_SCRATCH = 0, ZLA_ZERO, ZLA_OMIT, ZLA_ARMS,
};

static const struct zla_load {
    uint8_t opcode, offset;
    uint64_t value;
} zla_loads[] = {
    {0x20, 0, UINT64_C(0xffffffffffffff81)}, /* LB */
    {0x24, 0, UINT64_C(0x81)},               /* LBU */
    {0x21, 0, UINT64_C(0xffffffffffff8123)}, /* LH */
    {0x25, 0, UINT64_C(0x8123)},             /* LHU */
    {0x23, 0, UINT64_C(0xffffffff81234567)}, /* LW */
    {0x27, 0, UINT64_C(0x81234567)},         /* LWU */
    {0x37, 0, UINT64_C(0x8123456789abcdef)}, /* LD */
    {0x22, 1, UINT64_C(0x234567e0)},         /* LWL */
    {0x26, 2, UINT64_C(0x24812345)},         /* LWR */
    {0x1a, 2, UINT64_C(0x456789abcdeface0)}, /* LDL */
    {0x1b, 5, UINT64_C(0x13578123456789ab)}, /* LDR */
};

enum { ZLA_CASES = sizeof zla_loads / sizeof zla_loads[0], ZLA_ROWS = ZLA_CASES * ZLA_ARMS };

struct zla_row {
    uint32_t operation, arm, word, before, after, zero, backing, evicted;
    uint64_t destination;
    uint32_t normal, traps;
};

struct zla_packet {
    uint32_t magic, version, id, stride, complete, expected, target, code;
    struct semantic_log log;
    struct zla_row row[ZLA_ROWS];
};

_Static_assert(offsetof(struct zla_packet, row) == 96 && sizeof(struct zla_row) == 48 &&
               sizeof(struct zla_packet) <= ACCU_probe_packet_BYTES && !(TARGET & 15),
               "GPR zero load packet and aligned target");

/* VR4300 UM ch. 16 defines the integer loads and CACHE operations.
 * Index Load Tag (Figure 5-18) sees residency without touching the
 * line's data, and reports 0xc0 for both valid states. Only after
 * sampling it, change backing through KSEG1 and write back the
 * indexed line. A clean refill must leave the new backing word intact. */
static void zla_measure(struct zla_row *a, const struct zla_load *load, struct semantic_log *log,
                        unsigned index, unsigned arm)
{
    enum { RT = 11 };
    const uint32_t replacement = 0x5ad30c96u;
    const uint64_t initial = load->opcode == 0x22 || load->opcode == 0x26
        ? (uint32_t)SEM_SENTINEL : SEM_SENTINEL;
    volatile uint32_t *const ram = UncachedAddr((void *)TARGET);
    prepare(false);
    ram[0] = 0x81234567u;
    ram[1] = 0x89abcdefu;
    __asm__ volatile("sync" ::: "memory");

    a->operation = load->opcode;
    a->arm = arm;
    a->word = arm == ZLA_OMIT ? 0 : SEM_I(load->opcode, 8, arm == ZLA_ZERO ? 0 : RT, load->offset);
    struct image c = {0};

    /* One identical cached address and instruction slot for all three
       arms. No operand cache accesses occur between the two tag reads
       except for the selected load. Other stores use uncached scratch. */
    cache(&c, 1, 0);
    w(&c, 15);
    tag(&c, true, offsetof(struct zla_row, before));
    w(&c, a->word);
    tag(&c, true, offsetof(struct zla_row, after));
    w(&c, SEM_I(0x2b, 10, 0, offsetof(struct zla_row, zero)));

    /* Complete the uncached store before testing clean writeback.
       This witness runs after the nonperturbing residency observation. */
    li(&c, 12, replacement);
    w(&c, SEM_I(0x2b, 9, 12, 0));
    w(&c, 15);
    w(&c, SEM_I(0x23, 9, 12, 0));
    w(&c, SEM_I(0x2b, 10, 12, offsetof(struct zla_row, backing)));
    cache(&c, 1, 0);
    w(&c, 15);
    w(&c, SEM_I(0x23, 9, 12, 0));
    w(&c, SEM_I(0x2b, 10, 12, offsetof(struct zla_row, evicted)));

    struct semantic_cpu s = semantic_cpu_init();
    s.gpr[0] = (int64_t)(int32_t)TARGET;
    s.gpr[1] = (int64_t)(int32_t)(TARGET | 0x20000000u);
    s.gpr[2] = (int64_t)(int32_t)(uintptr_t)a;
    s.gpr[3] = initial;
    semantic_cpu_run(&s, c.words, c.n);
    a->destination = s.gpr[3];
    a->normal = s.normal;
    a->traps = semantic_cpu_trap()->hits;

    semantic_frame(log, index, &s, 0, 0, SEM_CODE, false);
    semantic_check(log, index, 8, a->before & 0xc0u, 0);
    if (arm == ZLA_OMIT)
        semantic_check(log, index, 9, a->after & 0xc0u, 0);
    else
        semantic_check(log, index, 9, a->after & 0x0fffffc0u, ptag(TARGET, true));
    semantic_check(log, index, 10, a->destination, arm == ZLA_SCRATCH ? load->value : initial);
    semantic_check(log, index, 11, a->zero, 0);
    semantic_check(log, index, 12, a->backing, replacement);
    semantic_check(log, index, 13, a->evicted, replacement);
    semantic_check(log, index, 14, ram[-1], 0x789abcdeu);
    semantic_check(log, index, 15, ram[4], pattern(0, 4));
}

static void zero_load_allocation(struct accu_result *result)
{
    struct zla_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    if (!semantic_cpu_begin(result))
        return;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(saved_lo), "=r"(saved_hi));
    claimed = true;
    accu_on_cleanup(cleanup);

    memset(p, 0, sizeof *p);
    p->magic = ZLA_MAGIC;
    p->version = 1;
    p->id = ZLA_ID;
    p->stride = sizeof(struct zla_row);
    p->expected = ZLA_ROWS;
    p->target = PhysicalAddr((void *)TARGET);
    p->code = SEM_CODE;
    semantic_reset(&p->log, ZLA_ID);
    for (unsigned op = 0; op < ZLA_CASES; ++op)
        for (unsigned arm = 0; arm < ZLA_ARMS; ++arm) {
            const unsigned index = p->complete++;
            zla_measure(&p->row[index], &zla_loads[op], &p->log, index, arm);
        }
    cleanup();
    semantic_finish(result, &p->log);
    accu_probe_capture(ZLA_ID, p, offsetof(struct zla_packet, row) + p->complete * p->stride);
}
