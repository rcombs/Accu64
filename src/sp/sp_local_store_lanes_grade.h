#ifndef ACCU64_SP_LOCAL_STORE_LANES_GRADE_H
#define ACCU64_SP_LOCAL_STORE_LANES_GRADE_H

static unsigned sll_width(unsigned op)
{
    if (op == SLL_SB)
        return 1;
    if (op == SLL_SH)
        return 2;
    return op == SLL_SW || op == SLL_SWL || op == SLL_SWR ? 4 : 8;
}

static void sll_ram_expected(const struct sll_row *r, uint32_t words[SLL_WORDS], uint64_t value)
{
    const unsigned width = sll_width(r->op);
    uint8_t bytes[8];
    for (unsigned i = 0; i < sizeof bytes; ++i)
        bytes[i] = words[SLL_PAIR + i / 4] >> (8 * (3 - i % 4));
    /* VR4300 User's Manual, Chapter 16, big-endian store and merge
       operations. RAM observes the byte enables on the transfer. */
    if (r->op >= SLL_SWL && r->op <= SLL_SDR)
        semantic_merge_store(bytes, r->offset, width,
                             r->op == SLL_SWR || r->op == SLL_SDR, value, false);
    else
        for (unsigned i = 0; i < width; ++i)
            bytes[r->offset + i] = value >> (8 * (width - 1 - i));
    words[SLL_PAIR] = semantic_read_be(bytes, 4);
    words[SLL_PAIR + 1] = semantic_read_be(bytes + 4, 4);
}

static void sll_sp_expected(const struct sll_row *r, uint32_t words[SLL_WORDS], uint64_t value)
{
    const unsigned lane = r->offset & 3;
    const unsigned word = SLL_PAIR + r->offset / 4;
    const uint32_t low = value;
    /* #1262 and SNF1 establish that narrow stores drive a shifted
       full word on the local CPU port. SWL shifts the full source
       before selecting a word. Partial doubleword masks write both
       selected words when they straddle the word boundary. The full
       mask takes the same leading-word path as SD and SDC1. */
    switch (r->op) {
    case SLL_SB: words[word] = low << (8 * (3 - lane)); break;
    case SLL_SH: words[word] = low << (8 * (2 - lane)); break;
    case SLL_SW: words[word] = low; break;
    case SLL_SD:
    case SLL_SDC1: words[SLL_PAIR] = value >> 32; break;
    case SLL_SWL: words[word] = value >> (8 * lane); break;
    case SLL_SWR: words[word] = low << (8 * (3 - lane)); break;
    case SLL_SDL: {
        const uint64_t shifted = value >> (8 * r->offset);
        if (r->offset < 4)
            words[SLL_PAIR] = shifted >> 32;
        if (r->offset)
            words[SLL_PAIR + 1] = shifted;
        break;
    }
    case SLL_SDR: {
        const uint64_t shifted = value << (8 * (7 - r->offset));
        words[SLL_PAIR] = shifted >> 32;
        if (r->offset >= 4 && r->offset < 7)
            words[SLL_PAIR + 1] = shifted;
        break;
    }
    }
}

static unsigned sll_grade(const struct sll_row *r)
{
    unsigned flags = 0;
    for (unsigned bank = 0; bank < SLL_TARGETS; ++bank) {
        uint32_t words[SLL_WORDS];
        for (unsigned i = 0; i < SLL_WORDS; ++i) {
            words[i] = sll_seed_word(bank, r->seed, i);
            if (words[i] != r->before[bank][i])
                flags |= SLL_BAD_SEED;
        }
        if (bank == r->target && r->op != SLL_NOP) {
            if (bank == SLL_RDRAM)
                sll_ram_expected(r, words, sll_payloads[r->seed]);
            else
                sll_sp_expected(r, words, sll_payloads[r->seed]);
        }
        for (unsigned i = 0; i < SLL_WORDS; ++i) {
            if (words[i] != r->after[bank][i])
                flags |= SLL_BAD_DATA;
            if (r->settled[bank][i] != r->after[bank][i])
                flags |= SLL_BAD_SETTLE;
        }
    }
    return flags;
}

#endif
