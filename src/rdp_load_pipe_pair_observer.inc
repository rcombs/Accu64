struct pair_sample {
    uint32_t offset;
    struct sample value;
};

struct pair_work {
    struct offer final_offer;
    uint32_t data_complete;
    uint32_t reserved[5]; /* Align the observations to fixed cache lines. */
    struct pair_sample samples[HOLD / POLL];
};

enum {
#ifdef LOAD_PIPE_SIZE
    ACCU_pair_work_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x12000,
#else
    ACCU_pair_work_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x4000,
#endif
    ACCU_pair_work_BYTES = sizeof(struct pair_work),
};
ACCU_SCRATCH_CHECK(pair_work, sizeof(struct pair_work), 32);
_Static_assert(sizeof report <= ACCU_pair_work_OFFSET - ACCU_PROBE_PACKET_OFFSET,
               "Pair observer overlaps raw packet");
_Static_assert(offsetof(struct pair_work, samples) == 64 && sizeof(struct pair_sample) == 32
               && offsetof(struct offer, write) == 28 && offsetof(struct offer, end) == 36
               && offsetof(struct pair_work, data_complete) == 40,
               "Pair observer layout");
#define pair_work (*(struct pair_work *)ACCU_SCRATCH(pair_work))

/* Keep the final offer in registers while sampling. Each poll writes one
 * aligned scratch record. The timed loop uses neither the stack nor the
 * per-arm report. The same loop visits the fixed cuts and brackets CURRENT
 * at intermediate slots, leaving the slot before each fixed cut free. */
/* Inlining puts the aperture and its continuation within trial's
 * per-visit I-cache prefill. */
static inline __attribute__((always_inline)) const struct pair_sample *
capture_pair_window(uint32_t epoch, uint32_t final, uint32_t end)
{
    const struct pair_sample *next;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        "lui $t9, 0xa410\n\t"
        "addiu %[next], %[work], 64\n\t"
        "addiu $t7, %[final], %[lead]\n\t"
        "1:\n\t"
        "mfc0 $t0, $9\n\t"
        "subu $t0, $t0, %[epoch]\n\t"
        "sltu $t0, $t0, $t7\n\t"
        "bnez $t0, 1b\n\t"
        "nop\n\t"
        "mfc0 $s0, $9\n\t"
        "lw $s2, 8($t9)\n\t"
        "lw $s3, 4($t9)\n\t"
        "lw $s4, 12($t9)\n\t"
        "lui $t6, 0xa430\n\t"
        "lw $s5, 8($t6)\n\t"
        "lw $s6, 28($t9)\n\t"
        "mfc0 $s1, $9\n\t"
        "subu $s0, $s0, %[epoch]\n\t"
        "subu $s1, $s1, %[epoch]\n\t"
        "2:\n\t"
        "mfc0 $t0, $9\n\t"
        "subu $t0, $t0, %[epoch]\n\t"
        "sltu $t0, $t0, %[final]\n\t"
        "bnez $t0, 2b\n\t"
        "nop\n\t"
        "mfc0 $s7, $9\n\t"
        "sw %[end], 4($t9)\n\t"
        "sync\n\t"
        "mfc0 $t8, $9\n\t"
        "subu $s7, $s7, %[epoch]\n\t"
        "subu $t8, $t8, %[epoch]\n\t"
        "addiu $t7, $zero, %[poll]\n\t"
        "move $v1, $zero\n\t"
        "3:\n\t"
        "addu $t6, %[final], $t7\n\t"
        "4:\n\t"
        "mfc0 $t0, $9\n\t"
        "subu $t0, $t0, %[epoch]\n\t"
        "sltu $t0, $t0, $t6\n\t"
        "bnez $t0, 4b\n\t"
        "nop\n\t"
        "mfc0 $t0, $9\n\t"
        "lw $t2, 8($t9)\n\t"
        "subu $t0, $t0, %[epoch]\n\t"
        "mfc0 $t1, $9\n\t"
        "lw $t3, 4($t9)\n\t"
        "subu $t1, $t1, %[epoch]\n\t"
        "lw $t4, 12($t9)\n\t"
        "lui $t5, 0xa430\n\t"
        "lw $t5, 8($t5)\n\t"
        "lw $t6, 28($t9)\n\t"
        "sw $t7, 0(%[next])\n\t"
        "sw $t0, 4(%[next])\n\t"
        "sw $t1, 8(%[next])\n\t"
        "sw $t2, 12(%[next])\n\t"
        "sw $t3, 16(%[next])\n\t"
        "sw $t4, 20(%[next])\n\t"
        "sw $t5, 24(%[next])\n\t"
        "sw $t6, 28(%[next])\n\t"
        "addiu %[next], %[next], 32\n\t"
        "xor $t0, $t2, %[end]\n\t"
        "sltiu $t0, $t0, 1\n\t"
        "or $v1, $v1, $t0\n\t"
        "sltiu $t0, $t7, %[last_cut]\n\t"
        "bnez $t0, 5f\n\t"
        "nop\n\t"
        "bnez $v1, 7f\n\t"
        "nop\n\t"
        "5:\n\t"
        "addiu $t7, $t7, %[poll]\n\t"
        "addiu $t0, $zero, %[skip_first]\n\t"
        "beq $t7, $t0, 6f\n\t"
        "addiu $t0, $zero, %[skip_second]\n\t"
        "beq $t7, $t0, 6f\n\t"
        "addiu $t0, $zero, %[skip_third]\n\t"
        "bne $t7, $t0, 8f\n\t"
        "nop\n\t"
        "6:\n\t"
        "addiu $t7, $t7, %[poll]\n\t"
        "8:\n\t"
        "sltiu $t0, $t7, %[stop]\n\t"
        "bnez $t0, 3b\n\t"
        "nop\n\t"
        "7:\n\t"
        "sw $s0, 0(%[work])\n\t"
        "sw $s1, 4(%[work])\n\t"
        "sw $s2, 8(%[work])\n\t"
        "sw $s3, 12(%[work])\n\t"
        "sw $s4, 16(%[work])\n\t"
        "sw $s5, 20(%[work])\n\t"
        "sw $s6, 24(%[work])\n\t"
        "sw $s7, 28(%[work])\n\t"
        "sw $t8, 32(%[work])\n\t"
        "sw %[end], 36(%[work])\n\t"
        "sw $v1, 40(%[work])\n\t"
        ".set pop"
        : [next] "=&r"(next)
        : [epoch] "r"(epoch), [final] "r"(final), [end] "r"(end),
          [work] "r"(&pair_work), [lead] "i"(-LEAD), [poll] "i"(POLL),
          [last_cut] "i"(cut_offsets[CUTS - 1]), [skip_first] "i"(cut_offsets[1] - POLL),
          [skip_second] "i"(cut_offsets[2] - POLL), [skip_third] "i"(cut_offsets[3] - POLL),
          [stop] "i"(HOLD - POLL)
        : "$3", "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15", "$16", "$17",
          "$18", "$19", "$20", "$21", "$22", "$23", "$24", "$25", "memory");
    return next;
}

/* Run after the independently scheduled FullSync, including on error exits. */
static void record_pair_window(struct trial *r, uint32_t final,
                               const struct pair_sample *samples_end)
{
    const struct offer *offer = &pair_work.final_offer;
    r->offers[OFFERS - 1] = *offer;
    if (offer->write.hi > final + POLL)
        r->failed |= BAD_PACE;
    if (offer->before.mi & MI_DP)
        r->failed |= BAD_DP;
    r->data_current = (struct bracket){offer->write.lo, 0};
    unsigned cut = 0;
    for (const struct pair_sample *sample = pair_work.samples; sample != samples_end; ++sample) {
        const struct sample *value = &sample->value;
        const bool done = value->current == report.data_end;
        if (!r->data_current.hi) {
            if (done)
                r->first_data_done = *value;
            else
                r->last_data_pending = *value;
        }
        record_edge(&r->data_current, done, value->tick);
        if (value->mi & MI_DP)
            r->failed |= BAD_DP;
        if (cut < CUTS && sample->offset == cut_offsets[cut]) {
#ifndef LOAD_PIPE_SIZE
            if (value->tick.lo > final + cut_offsets[cut] + POLL)
                r->failed |= BAD_PACE;
#endif
            r->cuts[cut++] = *value;
        }
    }
}
