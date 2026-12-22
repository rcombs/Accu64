#include "mult_stress_layout.h"
#include "semantic.h"
#include "probe_capture.h"
#include "scratch_code.h"
#include "rdram_fixtures.h"
#include "test_policy.h"
#include <string.h>

/* Does signed word MULT retain the full first operand and signed low 35 bits
 * of the second? Thar0 N64-IntegerMulDiv-Test ba98a31f runs one million
 * deterministic pairs. Its documented model motivates this independent
 * shift/add oracle. No multiply instruction computes an expected product.
 * VR4300 UM ch.16 MULT/DMULTU/MFHI/MFLO and ch.5 Status.KX; noncanonical
 * inputs probe silicon beyond the portable word-input contract. Appendix D
 * has no applicable restriction. This is functional, not a latency test.
 * The copied assembly owns the complete loop and warms itself after entry.
 * Code, seeds, final RNG states, every comparison and bounded loop are local. */
enum { ID = 1681, BLOCKS = 24,
       ACCU_mst_code_OFFSET = MST_CODE_OFFSET, ACCU_mst_code_BYTES = MST_CODE_BYTES };
ACCU_SCRATCH_CHECK(mst_code, MST_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(mst_code, probe_packet);
struct seed { uint32_t start, count; uint64_t a,b,end_a,end_b; };
#include "mult_stress_seeds.inc"
struct outcome {
    uint64_t a,b,end_a,end_b;
    uint32_t requested,executed,checks,failures;
    uint64_t first_a,first_b,hi,lo,expected_hi,expected_lo;
    uint32_t first_index,done;
};
struct block { uint32_t start,kx,kind,reserved; struct outcome outcome; };
struct packet {
    uint32_t magic,version,id,profile,count,stride,complete,flags,code,status,elapsed,reserved;
    struct semantic_log log;
    struct block blocks[BLOCKS];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct outcome) == 104 && offsetof(struct outcome, requested) == 32 &&
               offsetof(struct outcome, first_a) == 48 && offsetof(struct outcome, done) == 100 &&
               sizeof(struct block) == 120 && offsetof(struct packet, blocks) == 112 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "MST1 image and export ABI");
extern const uint32_t mst_image[];
static struct semantic_log verdict __attribute__((section(".accu64_trace_state.mult_stress")));
static uint32_t saved_status;
static bool claimed;

static void cleanup(void)
{
    if (claimed) { C0_WRITE_STATUS(saved_status); claimed = false; }
}

static void run_block(const struct seed *seed, unsigned kx, unsigned kind)
{
    const unsigned arm = PACKET->count++;
    struct block *b = &PACKET->blocks[arm];
    b->start=seed->start; b->kx=kx; b->kind=kind;
    struct outcome *o=&b->outcome;
    o->a=seed->a; o->b=seed->b; o->requested=seed->count;
    void (*worker)(struct outcome *) = (void *)((uintptr_t)ACCU_SCRATCH(mst_code) | 0x20000000u);
    worker(o);

    /* Every HI and LO comparison contributes, even after a mismatch. Retain
     * its first exact values; final-state/count controls cannot mask it. */
    if (o->failures && !verdict.failures) {
        verdict.arm=arm; verdict.field=o->hi != o->expected_hi ? 0 : 1;
        verdict.actual=verdict.field ? o->lo : o->hi;
        verdict.expected=verdict.field ? o->expected_lo : o->expected_hi;
    }
    verdict.checks += o->checks; verdict.failures += o->failures;
    semantic_check(&verdict,arm,2,o->executed,seed->count);
    semantic_check(&verdict,arm,3,o->checks,2*seed->count);
    semantic_check(&verdict,arm,4,o->end_a,seed->end_a);
    semantic_check(&verdict,arm,5,o->end_b,seed->end_b);
    semantic_check(&verdict,arm,6,o->done,MST_DONE);
    semantic_check(&verdict,arm,7,(C0_STATUS() >> 7) & 1,kx);
}

static void test(struct accu_result *r)
{
    semantic_reset(&verdict,ID);
    memset(PACKET,0,sizeof *PACKET);
    const unsigned full = accu_test_argument() == 1;
    PACKET->magic=0x4d535431; PACKET->version=1; PACKET->id=ID;
    PACKET->profile=full; PACKET->stride=sizeof(struct block);
    PACKET->code=(uintptr_t)ACCU_SCRATCH(mst_code);
    saved_status=C0_STATUS(); PACKET->status=saved_status;
    claimed=true; accu_on_cleanup(cleanup);
    accu_install_code(ACCU_SCRATCH(mst_code),mst_image,MST_CODE_BYTES);

    /* Replay identical input streams under both address-width modes. Default
     * covers four disjoint 256-pair windows spread over the million-pair
     * stream; full selects every pair. Eight boundaries accompany each mode. */
    for (unsigned kx=0; kx<2; ++kx) {
        C0_WRITE_STATUS((saved_status & ~0x80u) | (kx << 7));
        for (unsigned i=0; i<sizeof mst_edges/sizeof *mst_edges; ++i)
            run_block(&mst_edges[i],kx,0);
        const struct seed *seeds=full ? mst_full : mst_compact;
        for (unsigned i=0; i<(full ? 1u : 4u); ++i)
            run_block(&seeds[i],kx,1);
    }
    cleanup();
    semantic_check(&verdict,0xffff,8,C0_STATUS(),saved_status);
    semantic_check(&verdict,0xffff,9,PACKET->count,full ? 18 : BLOCKS);
    semantic_finish(r,&verdict);
    PACKET->log=verdict; PACKET->elapsed=verdict.elapsed; PACKET->complete=1;
    accu_probe_capture(ID,PACKET,offsetof(struct packet,blocks)+PACKET->count*sizeof(struct block));
}

static void emit(unsigned id,const struct accu_result *r,struct text_chunk *c,accu_text_line line)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING) semantic_emit(id,&verdict,c,line);
}
static const struct accu_parameter_range profiles[] = {
    {1,1,1,"Full million pairs in both KX modes"},
};
static const struct accu_parameters parameters = {.ranges=profiles,.range_count=1};
const struct accu_test_meta accu_mult_stress_meta = {.parameters=&parameters};
ACCU_TEST_TABLE(accu_mult_stress_tests) = {
    {ID,"cpu.mult.seeded-full-width",test,.emit=emit,.flags=ACCU_TEST_QUIET,.meta=&accu_mult_stress_meta},
    {0},
};
