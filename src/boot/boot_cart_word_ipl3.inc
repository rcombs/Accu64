/* RDK's opt-in Mode 2 loader calls this while the CPU runs from the
   development IPL3. Measured instructions and stores stay in SP IMEM. */
#include "boot_cart_word.h"

#define BCW_STR_EXPAND(x) #x
#define BCW_STR(x) BCW_STR_EXPAND(x)

__asm__(
    ".pushsection .rodata.accu_boot_cart_word,\"a\",@progbits\n"
    ".balign 32\n"
    ".set push\n"
    ".set noreorder\n"
    "bcw_body:\n"
    " mfc0 $v1,$9\n"
    " mfc0 $t3,$9\n"
    " move $t1,$a0\n"
    " move $t2,$a1\n"
    " move $t6,$a2\n"
    " move $a1,$zero\n"
    " ori $t7,$zero," BCW_STR(BCW_TAG) "\n"
    " nop\n"
    /* Match SCS1's offset, seven slots and independent load-delay
       instruction (VR4300 UM §4.3). Keep all report stores after drain. */
    "bcw_load: or $t0,$t7,$zero\n"
    " addiu $t1,$t1,4\n"
    "bcw_store: or $t8,$t7,$t2\n"
    " addu $a1,$a1,$t0\n"
    " addiu $t6,$t6,-1\n"
    " bnez $t6,bcw_load\n"
    "  addiu $t2,$t2,4\n"
    " mfc0 $t4,$9\n"
    " mfc0 $t5,$9\n"
    " sync\n"
    " .rept 7\n"
    " nop\n"
    " .endr\n"
    " mfc0 $t6,$9\n"
    " mfc0 $t8,$9\n"
    " sw $v1,0($a3)\n"
    " sw $t3,4($a3)\n"
    " sw $t4,8($a3)\n"
    " sw $t5,12($a3)\n"
    " sw $t6,16($a3)\n"
    " sw $t8,20($a3)\n"
    " jr $ra\n"
    "  sw $a1,24($a3)\n"
    "bcw_end:\n"
    "bcw_ops:\n"
    " lw $t0,0($t1)\n"
    " sw $t7,0($t2)\n"
    " sw $t0,0($t2)\n"
    ".set pop\n"
    ".balign 512\n"
    "bcw_cart_words:\n"
    " .set word," BCW_STR(BCW_FIRST) "\n"
    " .rept 288\n" /* 96 words before the crossing start, plus 192 measured. */
    " .word word\n"
    " .set word, word+" BCW_STR(BCW_STEP) "\n"
    " .endr\n"
    ".popsection\n"
);

#undef BCW_STR
#undef BCW_STR_EXPAND

extern const uint32_t bcw_body[], bcw_end[], bcw_load[], bcw_store[], bcw_ops[], bcw_cart_words[];

static volatile struct boot_cart_word_packet *const bcw_raw = (void *)BCW_LIVE;
static volatile struct boot_cart_word_packet *const bcw_saved = (void *)BCW_SAVED;
static const uint32_t bcw_dom1[4] = {0x40, 0x12, 7, 3};
static const uint32_t bcw_guard = 0x7241bc05;

static inline __attribute__((always_inline)) int bcw_sp_idle(uint32_t status)
{
    return (status & 13) == 1; /* HALT with DMA BUSY and FULL clear. */
}

__attribute__((noipa, far, section(".accu_boot_refresh")))
static void bcw_collect(volatile struct boot_cart_word_epoch *epoch, unsigned profile)
{
    volatile uint32_t *const pi = (void *)0xa4600014u;
    const volatile uint32_t *const vi_control = (void *)0xa4400000u;
    volatile uint32_t *const code = (void *)BCW_CODE;
    volatile uint32_t *const dest = (void *)BCW_DEST;
    const unsigned body_words = bcw_end - bcw_body;
    const unsigned load_slot = bcw_load - bcw_body;
    const unsigned store_slot = bcw_store - bcw_body;

    epoch->enter = C0_COUNT();
    epoch->ri_select = *RI_SELECT;
    epoch->ri_refresh = *RI_REFRESH;
    epoch->vi_control = *vi_control;
    epoch->sp[0] = *SP_STATUS;
    epoch->pi[0] = *PI_STATUS;
    if (!bcw_sp_idle(epoch->sp[0]) || (epoch->pi[0] & 7) || (epoch->vi_control & 3) ||
        ((uintptr_t)bcw_cart_words & (BCW_PAGE - 1))) {
        epoch->flags = BCW_SETUP;
        return;
    }

    /* N64 Programming Manual Ch. 27, PI domain timing registers. Use
       SCS1's ordinary Domain 1 tuple and restore the incoming tuple. */
    for (unsigned i = 0; i < 4; ++i) {
        epoch->saved[i] = pi[i];
        pi[i] = bcw_dom1[i];
    }
    asm volatile ("sync" ::: "memory");
    for (unsigned i = 0; i < 4; ++i) {
        epoch->live[i] = pi[i];
        if (epoch->live[i] != bcw_dom1[i])
            epoch->flags |= BCW_PI;
    }

    for (unsigned step = 0; !epoch->flags && step < BCW_ROWS; ++step) {
        const unsigned cell = profile == BCW_REVERSE ? BCW_ROWS - 1 - step : step;
        const unsigned shape = cell / BCW_ARMS;
        const unsigned arm = cell % BCW_ARMS;
        const unsigned count = boot_cart_word_trips(shape);
        const unsigned first = shape >= 3 ? BCW_CROSS / 4 : 0;
        if (!count || count > BCW_MAX_WORDS) {
            epoch->flags |= BCW_SETUP;
            break;
        }
        volatile struct boot_cart_word_row *const row = &epoch->rows[cell];
        const uint32_t load = (arm & BCW_LOAD) ? bcw_ops[0] : bcw_body[load_slot];
        const uint32_t store = (arm & BCW_STORE) ? bcw_ops[arm == BCW_COPY ? 2 : 1] : bcw_body[store_slot];
        for (unsigned i = 0; i < body_words; ++i)
            code[i] = bcw_body[i];
        code[load_slot] = load;
        code[store_slot] = store;
        dest[-1] = bcw_guard;
        for (unsigned i = 0; i <= BCW_MAX_WORDS; ++i)
            dest[i] = bcw_guard ^ i;
        asm volatile ("sync" ::: "memory");

        row->pi[0] = *PI_STATUS;
        if (row->pi[0] & 7) {
            epoch->flags |= BCW_PI;
            break;
        }
        ((void (*)(const uint32_t *, volatile uint32_t *, unsigned, volatile struct boot_cart_word_row *))BCW_CODE)(
            bcw_cart_words + first, dest, count, row);
        row->pi[1] = *PI_STATUS;
        row->last = dest[count - 1];
        if (row->pi[1] & 7)
            row->flags |= BCW_PI;
        uint32_t sum = 0;
        for (unsigned i = 0; i <= BCW_MAX_WORDS; ++i) {
            const uint32_t source = BCW_FIRST + (first + i) * BCW_STEP;
            const uint32_t value = (arm & BCW_LOAD) ? source : BCW_TAG;
            if (i < count)
                sum += value;
            const uint32_t expected = i < count && (arm & BCW_STORE) ? value : bcw_guard ^ i;
            if (dest[i] != expected)
                row->flags |= BCW_PAYLOAD;
        }
        if (sum != row->sum || dest[-1] != bcw_guard)
            row->flags |= BCW_PAYLOAD;
        for (unsigned i = 0; i < body_words; ++i) {
            const uint32_t expected = i == load_slot ? load : i == store_slot ? store : bcw_body[i];
            if (code[i] != expected)
                row->flags |= BCW_CODE_DATA;
        }
        ++epoch->complete;
        epoch->flags |= row->flags;
    }

    for (unsigned i = 0; i < 4; ++i)
        pi[i] = epoch->saved[i];
    asm volatile ("sync" ::: "memory");
    for (unsigned i = 0; i < 4; ++i) {
        epoch->restored[i] = pi[i];
        if (epoch->restored[i] != epoch->saved[i])
            epoch->flags |= BCW_PI;
    }
    epoch->sp[1] = *SP_STATUS;
    epoch->pi[1] = *PI_STATUS;
    epoch->leave = C0_COUNT();
    if (epoch->sp[1] != epoch->sp[0] || (epoch->pi[1] & 7))
        epoch->flags |= BCW_SETUP;
}

__attribute__((noipa, far, section(".accu_boot_refresh")))
static void boot_cart_word_before(unsigned profile)
{
    if (!bcw_sp_idle(*SP_STATUS))
        return;
    volatile uint32_t *const words = (void *)BCW_LIVE;
    for (unsigned i = 0; i < sizeof(*bcw_raw) / sizeof *words; ++i)
        words[i] = 0;
    const volatile struct accu_ipl3_count *const count = (void *)ACCU_IPL3_COUNT_ADDRESS;
    bcw_raw->version = 1;
    bcw_raw->profile = profile;
    bcw_raw->first = count->first;
    bcw_raw->code = BCW_CODE;
    bcw_raw->dest = BCW_DEST;
    bcw_raw->source = (uintptr_t)bcw_cart_words;
    bcw_collect(&bcw_raw->epoch[0], profile);
    bcw_raw->magic = BCW_MAGIC;
}

__attribute__((noipa, far, section(".accu_boot_refresh")))
static void boot_cart_word_after(unsigned profile, unsigned memory)
{
    bcw_saved->magic = 0;
    if (!bcw_sp_idle(*SP_STATUS) || bcw_raw->magic != BCW_MAGIC || bcw_raw->profile != profile)
        return;
    const volatile struct accu_ipl3_count *const count = (void *)ACCU_IPL3_COUNT_ADDRESS;
    bcw_raw->before_reset = count->before_reset;
    bcw_raw->after_reset = count->after_reset;
    bcw_raw->memory = memory;
    bcw_collect(&bcw_raw->epoch[1], profile);
    const volatile uint32_t *const from = (void *)BCW_LIVE;
    volatile uint32_t *const to = (void *)BCW_SAVED;
    for (unsigned i = 1; i < sizeof(*bcw_raw) / sizeof *from; ++i)
        to[i] = from[i];
    asm volatile ("sync" ::: "memory");
    bcw_saved->magic = BCW_MAGIC;
}
