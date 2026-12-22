#define LA_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.21.rdram_dpc_start")))
#define LA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.21.rdram_dpc_start")))

enum {
    LA_STATUS = 2, LA_START, LA_END,
    LA_MAGIC = 0x444c4131, /* DLA1 */
    LA_SETTLED_GATE = 144, LA_PRE_START_GATE = 218,
    LA_SETTLED_CUT = 228,
    LA_BAD_OBSERVATION = 0x80,
};
static const uint8_t la_gates[] LA_DATA = {
    LA_SETTLED_GATE, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, LA_PRE_START_GATE,
};
enum { LA_OBSERVERS = LA_END - LA_STATUS + 1, LA_ROWS = VISITS * 2 * 2 * 2 * LA_OBSERVERS * sizeof la_gates };
_Static_assert((unsigned)LA_ROWS <= (unsigned)LX_ROWS, "DPC START address visits fit DLX1 scratch");

static LA_CODE void la_visit(unsigned visit, unsigned swap, unsigned background,
                             unsigned gate, unsigned mode, unsigned observer)
{
    const unsigned family = LX_DIP;
    const unsigned cut = gate == LA_SETTLED_GATE ? LA_SETTLED_CUT : 4;
#define LX_ADDRESS_SCOPE
#include "rdram_dpc_launch_visit.inc"
#undef LX_ADDRESS_SCOPE
}

static LA_CODE void la_matrix(void)
{
    /* Keep the complete sweep when an endpoint is wrong. Abort on setup or retirement failure. */
    for (unsigned v = 0; v < VISITS && !(lx.flags & ~LA_BAD_OBSERVATION); ++v)
        for (unsigned s = 0; s < 2 && !(lx.flags & ~LA_BAD_OBSERVATION); ++s)
            for (unsigned b = 0; b < 2 && !(lx.flags & ~LA_BAD_OBSERVATION); ++b)
                for (unsigned g = 0; g < sizeof la_gates && !(lx.flags & ~LA_BAD_OBSERVATION); ++g)
                    for (unsigned o = 0; o < LA_OBSERVERS && !(lx.flags & ~LA_BAD_OBSERVATION); ++o)
                        for (unsigned m = 0; m < 2 && !(lx.flags & ~LA_BAD_OBSERVATION); ++m)
                            la_visit(v, ordered(s, 2, v), ordered(b, 2, v),
                                     la_gates[ordered(g, sizeof la_gates, v)],
                                     2 + ordered(m, 2, v), LA_STATUS + ordered(o, LA_OBSERVERS, v));
}

LA_CODE void accu_rdram_dpc_start_address(struct accu_result *result)
{
#define LX_SCOPE_MAGIC LA_MAGIC
#define LX_SCOPE_ROWS LA_ROWS
#define LX_SCOPE_MATRIX la_matrix
#include "rdram_dpc_launch_scope.inc"
#undef LX_SCOPE_MATRIX
#undef LX_SCOPE_ROWS
#undef LX_SCOPE_MAGIC
}
