#include "semantic_cases.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include <string.h>

/* Thar0 fca9f406 numeric final memory was generated on original hardware.
 * We import those answers unchanged; neither this ROM nor its importer
 * calculates them from an arithmetic model. Original code chunks stay opaque.
 * VR4300 UM ch. 16 covers these ALU, shift, MD and merge-load operations;
 * Appendix D has no applicable restriction. Noncanonical word operands
 * deliberately test N64 silicon behavior beyond portable MIPS assumptions.
 * The shared semantic image owns each instruction and its optional branch
 * slot. Caller code and cache timing cannot decide a functional verdict. */
enum { ALU, LUI, VARIABLE, MD, FIXED, MERGE_W, MERGE_D };
struct hardware_family { const char *name; uint32_t mode, operation; };
struct hardware_vector { uint64_t a,b,expected,extra; uint32_t family,operand,source_index,reserved; };
struct hardware_group { const struct hardware_vector *vectors; unsigned count; };
#include "hardware_integer_vectors.inc"
enum { FIRST = 1675, ROWS = 6, MAX_SAMPLES = 1152,
       ACCU_hgc_memory_OFFSET = 0x8000, ACCU_hgc_memory_BYTES = 32 };
ACCU_SCRATCH_CHECK(hgc_memory, 32, 32);
ACCU_SCRATCH_BEFORE(semantic_trap, hgc_memory);
ACCU_SCRATCH_BEFORE(hgc_memory, probe_packet);
static struct semantic_log logs[ROWS];
static const unsigned expected_counts[ROWS] = {1024,512,1152,1152,1152,384};
struct sample {
    uint32_t family, source_index, operand, form, delay, instruction, mode, normal;
    uint64_t a,b,expected,extra,gpr[4],hi,lo;
    uint32_t memory[8];
    struct semantic_trap trap;
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,code,data;
    struct semantic_log log;
    struct sample samples[MAX_SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
#define MARKER UINT64_C(0x0123456789abcdef)
#define GUARD UINT64_C(0xfedcba9876543210)
_Static_assert(sizeof(struct sample) == 208 && offsetof(struct packet, samples) == 96 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES &&
               sizeof hardware_groups/sizeof *hardware_groups == ROWS,
               "HGC1 capture ABI, capacity and groups");

static unsigned forms(unsigned mode) { return mode <= VARIABLE ? 4 : mode == FIXED ? 3 : 1; }
static uint32_t instruction(const struct hardware_family *f, const struct hardware_vector *v, unsigned rd)
{
    switch (f->mode) {
    case ALU: return SEM_R(8,9,rd,0,f->operation);
    case LUI: return SEM_I(15,0,rd,v->a);
    case VARIABLE: return SEM_R(9,8,rd,0,f->operation);
    case MD: return SEM_R(8,9,0,0,f->operation);
    case FIXED: return SEM_R(0,8,rd,v->operand & 31,f->operation);
    default: return SEM_I(f->operation,8,9,v->operand);
    }
}

/* Mirror the reference's first two doublewords. Word payloads occupy the
 * low half of the second doubleword; doubleword payloads occupy all of it.
 * The remaining words catch unintended stores or out-of-range effects. */
static void memory_input(const struct hardware_vector *v, unsigned mode,
                         struct semantic_cpu *s, uint32_t expected[8])
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(hgc_memory), 32);
    volatile uint32_t *ram = UncachedAddr(ACCU_SCRATCH(hgc_memory));
    expected[0] = v->a >> 32; expected[1] = v->a;
    expected[2] = v->b >> 32; expected[3] = v->b;
    for (unsigned i = 4; i < 8; ++i) expected[i] = 0x89abcdefu ^ i;
    for (unsigned i = 0; i < 8; ++i) ram[i] = expected[i];
    __asm__ volatile("sync" ::: "memory");
    s->gpr[0] = (uint64_t)(int64_t)(int32_t)(uintptr_t)
        (ACCU_SCRATCH(hgc_memory) + (mode == MERGE_W ? 12 : 8));
    s->gpr[1] = v->a;
}

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    memset(PACKET, 0, sizeof *PACKET);
    PACKET->magic = 0x48474331; PACKET->version = 1;
    PACKET->id = FIRST + row; PACKET->stride = sizeof(struct sample);
    PACKET->code = SEM_CODE; PACKET->data = (uintptr_t)ACCU_SCRATCH(hgc_memory);
    const struct hardware_group *group = &hardware_groups[row];
    for (unsigned i = 0; i < group->count; ++i) {
        const struct hardware_vector *v = &group->vectors[i];
        const struct hardware_family *f = &hardware_families[v->family];
        for (unsigned form = 0; form < forms(f->mode); ++form) {
            const unsigned arm = PACKET->count;
            assert(arm < MAX_SAMPLES);
            const bool merge = f->mode >= MERGE_W;
            const bool zero = f->mode <= VARIABLE ? form == 3 : f->mode == FIXED && form == 2;
            unsigned rd = f->mode == FIXED ? (form == 0 ? 10 : form == 1 ? 8 : 0)
                                          : (form == 0 ? 10 : form == 1 ? 8 : form == 2 ? 9 : 0);
            if (merge) rd = 9;
            struct semantic_cpu s = semantic_cpu_init();
            s.gpr[0] = v->a; s.gpr[1] = f->mode == FIXED ? GUARD : v->b;
            s.gpr[2] = SEM_SENTINEL; s.gpr[3] = GUARD; s.hi = MARKER; s.lo = GUARD;
            uint32_t expected_memory[8] = {0};
            if (merge) memory_input(v,f->mode,&s,expected_memory);
            uint64_t expected_gpr[4];
            memcpy(expected_gpr,s.gpr,sizeof expected_gpr);
            if (zero) expected_gpr[3] = 0;
            else if (f->mode != MD) expected_gpr[rd-8] = v->expected;
            const uint32_t op = instruction(f,v,rd);
            const bool delay = (v->source_index ^ v->operand ^ form) & 1;
            const uint32_t code[] = {delay ? SEM_I(4,0,0,1) : op, delay ? op : 0,
                                     zero ? SEM_R(0,0,11,0,0x25) : 0, 0};
            semantic_cpu_run(&s,code,4);
            const struct semantic_trap trap = *semantic_cpu_trap();
            unsigned before = l->failures;
            semantic_frame(l,arm,&s,0,0,SEM_CODE,delay);
            for (unsigned reg = 0; reg < 4; ++reg)
                semantic_check(l,arm,8+reg,s.gpr[reg],expected_gpr[reg]);
            semantic_check(l,arm,12,s.hi,f->mode == MD ? v->expected : MARKER);
            semantic_check(l,arm,13,s.lo,f->mode == MD ? v->extra : GUARD);
            struct sample *a = &PACKET->samples[PACKET->count++];
            *a = (struct sample){.family=v->family,.source_index=v->source_index,
                .operand=v->operand,.form=form,.delay=delay,.instruction=op,.mode=f->mode,
                .normal=s.normal,.a=v->a,.b=v->b,.expected=v->expected,.extra=v->extra,
                .hi=s.hi,.lo=s.lo,.trap=trap};
            memcpy(a->gpr,s.gpr,sizeof a->gpr);
            if (merge) {
                volatile const uint32_t *ram = UncachedAddr(ACCU_SCRATCH(hgc_memory));
                for (unsigned word = 0; word < 8; ++word) {
                    a->memory[word] = ram[word];
                    semantic_check(l,arm,20+word,a->memory[word],expected_memory[word]);
                }
            }
            if (!before && l->failures) {
                l->cause=trap.cause; l->epc=trap.epc; l->status=trap.status; l->fcsr=trap.fcsr;
            }
        }
    }
    semantic_check(l,0xffff,0xffff,PACKET->count,expected_counts[row]);
    semantic_cpu_end(); semantic_finish(r,l);
    PACKET->log=*l; PACKET->complete=1;
    accu_probe_capture(FIRST+row,PACKET,
                       offsetof(struct packet,samples)+PACKET->count*sizeof(struct sample));
}
#define WRAP(n) static void test##n(struct accu_result *r) { test(r,n); }
WRAP(0) WRAP(1) WRAP(2) WRAP(3) WRAP(4) WRAP(5)
void accu_hardware_integer_emit(unsigned id,const struct accu_result *r,struct text_chunk *c,
                                 accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST+ROWS)
        semantic_emit(id,&logs[id-FIRST],c,emit);
}
#define ROW(n,name) {FIRST+n,"cpu.hardware." name,test##n,.emit=accu_hardware_integer_emit,.flags=ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_hardware_integer_tests) = {
    ROW(0,"register-corpus"), ROW(1,"muldiv-corpus"),
    ROW(2,"fixed-word-corpus"), ROW(3,"fixed-double-corpus"),
    ROW(4,"fixed-upper-corpus"), ROW(5,"merge-load-corpus"),
    {0},
};
