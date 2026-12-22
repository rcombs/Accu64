#include "accu64.h"

/* Store the wide results in assembly and score their big-endian words
 * separately, so reporting does not depend on another wide ALU operation. */
static void check_words(struct accu_result *r, const uint32_t *actual,
                        const uint32_t *expected, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        if (actual[i] != expected[i]) {
            accu_exact(r, actual[i], expected[i]);
            return;
        }
    }

    accu_exact(r, actual[0], expected[0]);
}

#define WIDE_CASE(name, ...) \
    extern void accu_integer_##name(uint32_t *, const uint64_t *); \
    static void name(struct accu_result *r) \
    { \
        static const uint32_t expected[] = {__VA_ARGS__}; \
        _Alignas(8) uint32_t actual[sizeof expected / sizeof *expected] = {0}; \
        accu_integer_##name(actual, operands); \
        check_words(r, actual, expected, sizeof expected / sizeof *expected); \
    }

static const uint64_t operands[] = {
    UINT64_C(0x12345678ffffffff), UINT64_C(0x1234567900000000),
    UINT64_C(0x8000000000000001), UINT64_C(0x0000000000000001),
    UINT64_C(0x123456789abcdef0), UINT64_C(0xcccccccccccccccd),
    UINT64_C(0xfffffffeffffffff), UINT64_C(0x0000000100000003),
    UINT64_C(0x123456789abcdef7), UINT64_C(0xedcba98765432109),
};

WIDE_CASE(ld_sd, 0x12345678, 0xffffffff)
WIDE_CASE(daddiu, 0x12345679, 0, 0x12345678, 0xffffffff)
WIDE_CASE(daddu, 0x12345679, 0)
WIDE_CASE(dsubu, 0x12345678, 0xffffffff)
WIDE_CASE(shifts, 0x9abcdef0, 0, 0, 0x12345678, 0xffffffff, 0x80000000)
WIDE_CASE(dmultu, 0x0e90452d, 0x489718c0, 0x03a4114b, 0x5225c630)
WIDE_CASE(dmult, 0xffffffff, 0xfffffffe, 0xfffffffb, 0xfffffffd)
WIDE_CASE(ddivu, 0x01d208a5, 0xa912e318, 0, 7)
WIDE_CASE(ddiv, 0xfe2df75a, 0x56ed1ce8, 0xffffffff, 0xfffffff9)

extern uint32_t accu_integer_compare(const uint64_t *);
extern uint32_t accu_integer_strlen32(const unsigned char *);
extern uint32_t accu_integer_strlen64(const unsigned char *);
extern uint32_t accu_integer_direct_tail(uint32_t);
extern uint32_t accu_integer_indirect_tail(uint32_t, uint32_t (*)(uint32_t));
extern uint32_t accu_integer_target(uint32_t);
extern uint32_t accu_integer_past_return(uint32_t);
extern uint32_t accu_integer_tail_spill(uint32_t);
extern uint32_t accu_integer_cold_behind_return(uint32_t);

static const unsigned char string[] = {0x81, 'a', 'b', 'c', 'd', 'e', 'f', 'g', 0};

static void compare(struct accu_result *r)
{
    accu_exact(r, accu_integer_compare(operands), 0x39);
}

static void strlen32(struct accu_result *r)
{
    accu_exact(r, accu_integer_strlen32(string), sizeof string - 1);
}

static void strlen64(struct accu_result *r)
{
    accu_exact(r, accu_integer_strlen64(string), sizeof string - 1);
}

static void direct_tail(struct accu_result *r)
{
    accu_exact(r, accu_integer_direct_tail(40), 42);
}

static void indirect_tail(struct accu_result *r)
{
    accu_exact(r, accu_integer_indirect_tail(40, accu_integer_target), 42);
}

static void past_return(struct accu_result *r)
{
    uint32_t early = accu_integer_past_return(1);
    if (early != 41) {
        accu_exact(r, early, 41);
        return;
    }
    accu_exact(r, accu_integer_past_return(0), 42);
}

static void tail_spill(struct accu_result *r)
{
    accu_exact(r, accu_integer_tail_spill(39), 42);
}

/* A return redirects execution away from the bytes following its delay slot. Vary
 * the cache state there to see whether the unused path still costs a fetch. */
static void cold_behind_return(struct accu_result *r)
{
    accu_exact(r, accu_integer_cold_behind_return(0), 42);
}

ACCU_TEST_TABLE(accu_cpu_integer_tests) = {
    {40, "CPU LD/SD doubleword control", ld_sd},
    {41, "CPU DADDIU carry and borrow", daddiu},
    {42, "CPU DADDU carry", daddu},
    {43, "CPU DSUBU borrow", dsubu},
    {44, "CPU doubleword shifts by 32", shifts},
    {45, "CPU full-width SLT and SLTU", compare},
    {46, "CPU DMULTU HI and LO", dmultu},
    {47, "CPU DMULT HI and LO", dmult},
    {48, "CPU DDIVU quotient and remainder", ddivu},
    {49, "CPU DDIV signed quotient and remainder", ddiv},
    {50, "CPU byte walk with ADDIU/SUBU", strlen32},
    {51, "CPU byte walk with DADDIU/DSUBU", strlen64},
    {52, "CPU direct tail jump", direct_tail},
    {53, "CPU indirect tail jump", indirect_tail},
    {54, "CPU branch past an early return", past_return},
    {55, "CPU tail jump after restoring RA", tail_spill},
    {56, "CPU cold block behind return", cold_behind_return},
    {0},
};
