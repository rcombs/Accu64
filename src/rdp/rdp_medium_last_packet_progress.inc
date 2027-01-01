/* The samples bracket the third length instruction in the unchanged RSP
 * image. Each plateau specifies the public register values at the sampled
 * PCs. It does not assign a private command or transfer cycle. */
enum {
    SHORT_MINUS_32 = 1u << PACKET_MINUS_32,
    SHORT_MINUS_16 = 1u << PACKET_MINUS_16,
    SHORT_MINUS_48 = 1u << PACKET_MINUS_48,
    SHORT_SAME_PAGE = 1u << PACKET_SAME_PAGE,
    SHORT_LONGER = 1u << PACKET_LONGER,
    LONG_MINUS_32 = SHORT_MINUS_32 << PACKET_PLACEMENTS,
    LONG_MINUS_16 = SHORT_MINUS_16 << PACKET_PLACEMENTS,
    LONG_MINUS_48 = SHORT_MINUS_48 << PACKET_PLACEMENTS,
    LONG_SAME_PAGE = SHORT_SAME_PAGE << PACKET_PLACEMENTS,
    SHORT_SPLIT = SHORT_MINUS_32 | SHORT_MINUS_16 | SHORT_MINUS_48 | SHORT_LONGER,
    LONG_SPLIT = LONG_MINUS_32 | LONG_MINUS_16 | LONG_MINUS_48,
    SHORT_REGIONS = SHORT_SPLIT | SHORT_SAME_PAGE,
    LONG_REGIONS = LONG_SPLIT | LONG_SAME_PAGE,
    ALL_REGIONS = SHORT_REGIONS | LONG_REGIONS,
};
enum {
    AT_SEAM, AT_FINAL_PARCEL, AT_SECOND, AT_SECOND_PARCEL, AT_SECOND_END, AT_THIRD, AT_THIRD_END,
};

struct packet_progress_plateau {
    uint8_t first_slot, last_slot;
    uint16_t regions;
    uint8_t full_before, full_after, dram_before, dram_after;
};
/* Original-console FULL and DRAM_ADDR plateaus relative to the three requests.
   The local head and tail read variants share these register cuts. */

static const struct packet_progress_plateau packet_two_only[] = {
    {  9,   9, SHORT_SPLIT | LONG_SAME_PAGE, 1, 1, AT_FINAL_PARCEL, AT_FINAL_PARCEL},
    {  9,   9, SHORT_SAME_PAGE, 0, 0, AT_SECOND, AT_SECOND},
    {  9,   9, LONG_SPLIT, 1, 1, AT_SEAM, AT_SEAM},
    { 12,  12, SHORT_MINUS_32, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    { 23,  23, LONG_SPLIT, 1, 1, AT_FINAL_PARCEL, AT_FINAL_PARCEL},
    { 29,  29, LONG_MINUS_32, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    {0},
};

static const struct packet_progress_plateau packet_address_only[] = {
    {  9,   9, SHORT_SPLIT | LONG_SAME_PAGE, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    {  9,   9, SHORT_SAME_PAGE, 0, 0, AT_SECOND, AT_SECOND_PARCEL},
    {  9,   9, LONG_SPLIT, 1, 1, AT_SEAM, AT_FINAL_PARCEL},
    { 23,  23, LONG_MINUS_32 | LONG_MINUS_16, 1, 1, AT_FINAL_PARCEL, AT_FINAL_PARCEL},
    { 23,  23, LONG_MINUS_48, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 24,  24, SHORT_MINUS_32 | SHORT_MINUS_16 | SHORT_LONGER, 0, 0, AT_SECOND, AT_SECOND},
    { 24,  24, SHORT_MINUS_48, 0, 0, AT_SECOND, AT_SECOND_PARCEL},
    { 24,  24, SHORT_SAME_PAGE, 0, 0, AT_SECOND_PARCEL, AT_SECOND_END},
    { 24,  24, LONG_SAME_PAGE, 0, 0, AT_SECOND, AT_SECOND_END},
    { 26,  26, SHORT_SPLIT, 0, 0, AT_SECOND, AT_SECOND_PARCEL},
    { 26,  26, SHORT_SAME_PAGE, 0, 0, AT_SECOND_PARCEL, AT_SECOND_END},
    { 30,  30, LONG_SAME_PAGE, 0, 0, AT_SECOND, AT_SECOND_END},
    { 32,  32, SHORT_SPLIT, 0, 0, AT_SECOND, AT_SECOND_PARCEL},
    { 32,  32, SHORT_SAME_PAGE, 0, 0, AT_SECOND_PARCEL, AT_SECOND_END},
    { 40,  40, LONG_SPLIT, 0, 0, AT_SECOND, AT_SECOND_END},
    { 48,  48, LONG_SPLIT, 0, 0, AT_SECOND, AT_SECOND_END},
    { 56,  56, LONG_REGIONS, 0, 0, AT_SECOND_END, AT_SECOND_END},
    {0},
};

static const struct packet_progress_plateau packet_early_mem_address_only[] = {
    { 12,  12, SHORT_SPLIT | LONG_SAME_PAGE, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    { 12,  12, SHORT_SAME_PAGE, 0, 0, AT_SECOND, AT_SECOND_PARCEL},
    { 29,  29, LONG_SPLIT, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    {0},
};

static const struct packet_progress_plateau packet_offers[] = {
    {  9,  16, SHORT_SPLIT | LONG_SAME_PAGE, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    {  9,  16, SHORT_SAME_PAGE, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    {  9,  17, LONG_SPLIT, 1, 1, AT_SEAM, AT_FINAL_PARCEL},
    { 17,  17, SHORT_SPLIT, 0, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 17,  17, SHORT_SAME_PAGE, 0, 1, AT_SECOND, AT_THIRD},
    { 17,  17, LONG_SAME_PAGE, 0, 1, AT_FINAL_PARCEL, AT_THIRD},
    { 18,  19, SHORT_MINUS_32 | SHORT_LONGER, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 18,  19, SHORT_MINUS_16 | SHORT_MINUS_48, 0, 1, AT_SECOND, AT_SECOND},
    { 18,  19, SHORT_SAME_PAGE, 0, 1, AT_SECOND_PARCEL, AT_THIRD},
    { 18,  19, LONG_MINUS_32, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 18,  19, LONG_MINUS_16 | LONG_MINUS_48, 1, 1, AT_FINAL_PARCEL, AT_FINAL_PARCEL},
    { 18,  29, LONG_SAME_PAGE, 0, 0, AT_SECOND, AT_THIRD},
    { 20,  21, SHORT_MINUS_32 | SHORT_MINUS_48 | SHORT_LONGER, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 20,  21, SHORT_MINUS_16, 0, 1, AT_SECOND, AT_SECOND},
    { 20,  21, LONG_MINUS_32 | LONG_MINUS_48, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 20,  21, LONG_MINUS_16, 1, 1, AT_FINAL_PARCEL, AT_FINAL_PARCEL},
    { 20,  32, SHORT_SAME_PAGE, 0, 0, AT_SECOND_PARCEL, AT_THIRD},
    { 22,  24, LONG_MINUS_32 | LONG_MINUS_16, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 22,  24, LONG_MINUS_48, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    { 22,  29, SHORT_SPLIT, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 25,  25, LONG_SPLIT, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    { 26,  33, LONG_SPLIT, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 30,  32, SHORT_MINUS_32 | SHORT_MINUS_16 | SHORT_LONGER | LONG_SAME_PAGE, 0, 1, AT_SECOND, AT_THIRD},
    { 30,  32, SHORT_MINUS_48, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 33,  35, LONG_SAME_PAGE, 0, 1, AT_SECOND, AT_THIRD},
    { 34,  34, LONG_SPLIT, 0, 1, AT_FINAL_PARCEL, AT_THIRD},
    { 35,  42, LONG_SPLIT, 0, 0, AT_SECOND, AT_THIRD},
    { 36,  36, LONG_SAME_PAGE, 0, 0, AT_SECOND, AT_THIRD_END},
    { 37,  38, LONG_SAME_PAGE, 0, 1, AT_SECOND_END, AT_THIRD_END},
    { 39,  48, LONG_SAME_PAGE, 0, 0, AT_SECOND_END, AT_THIRD_END},
    { 43,  46, LONG_MINUS_32 | LONG_MINUS_48, 0, 1, AT_SECOND, AT_THIRD},
    { 43,  46, LONG_MINUS_16, 0, 0, AT_SECOND, AT_THIRD},
    { 47,  48, LONG_MINUS_32, 0, 0, AT_SECOND, AT_THIRD_END},
    { 47,  48, LONG_MINUS_16, 0, 1, AT_SECOND, AT_THIRD_END},
    { 47,  48, LONG_MINUS_48, 0, 0, AT_SECOND, AT_THIRD},
    { 49,  50, LONG_SAME_PAGE, 0, 0, AT_SECOND_END, AT_THIRD},
    { 49,  52, LONG_MINUS_32 | LONG_MINUS_16, 0, 0, AT_SECOND, AT_THIRD_END},
    { 49,  52, LONG_MINUS_48, 0, 1, AT_SECOND, AT_THIRD},
    { 51,  52, LONG_SAME_PAGE, 0, 1, AT_SECOND_END, AT_THIRD},
    { 53,  53, LONG_SPLIT, 0, 0, AT_SECOND, AT_THIRD_END},
    { 53,  53, LONG_SAME_PAGE, 0, 0, AT_SECOND_END, AT_THIRD},
    { 54,  56, LONG_SPLIT, 0, 0, AT_SECOND_END, AT_THIRD_END},
    { 54,  56, LONG_SAME_PAGE, 0, 1, AT_SECOND_END, AT_THIRD},
    {160, 160, ALL_REGIONS, 0, 1, AT_SECOND_END, AT_THIRD},
    {0},
};

static const struct packet_progress_plateau packet_early_mem_offers[] = {
    {  9,   9, SHORT_SPLIT | LONG_SAME_PAGE, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    {  9,  17, SHORT_SAME_PAGE, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 10,  14, SHORT_SPLIT | LONG_SAME_PAGE, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 15,  17, SHORT_SPLIT | LONG_SAME_PAGE, 0, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 18,  18, SHORT_SPLIT, 0, 1, AT_SECOND, AT_SECOND},
    { 18,  18, SHORT_SAME_PAGE, 0, 1, AT_SECOND_PARCEL, AT_THIRD},
    { 18,  18, LONG_SAME_PAGE, 0, 1, AT_SECOND, AT_THIRD},
    { 19,  22, SHORT_MINUS_32 | SHORT_MINUS_16 | SHORT_LONGER, 0, 1, AT_SECOND, AT_SECOND},
    { 19,  22, SHORT_MINUS_48, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 19,  24, SHORT_SAME_PAGE, 0, 0, AT_SECOND_PARCEL, AT_THIRD},
    { 19,  24, LONG_SAME_PAGE, 0, 0, AT_SECOND, AT_THIRD},
    { 23,  23, LONG_MINUS_32 | LONG_MINUS_48, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    { 23,  23, LONG_MINUS_16, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 23,  24, SHORT_SPLIT, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 24,  26, LONG_SPLIT, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    { 27,  31, LONG_SPLIT, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 32,  34, LONG_SPLIT, 0, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 35,  35, LONG_SPLIT, 0, 1, AT_SECOND, AT_THIRD},
    { 36,  40, LONG_SPLIT, 0, 0, AT_SECOND, AT_THIRD},
    {0},
};

static const struct packet_progress_plateau packet_early_dram_offers[] = {
    {  9,  14, SHORT_SPLIT | LONG_SAME_PAGE, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    {  9,  17, SHORT_SAME_PAGE, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 15,  17, SHORT_SPLIT | LONG_SAME_PAGE, 0, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 18,  18, SHORT_MINUS_16 | LONG_SAME_PAGE, 0, 1, AT_SECOND, AT_SECOND},
    { 18,  20, SHORT_MINUS_32 | SHORT_MINUS_48 | SHORT_LONGER, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 18,  20, SHORT_SAME_PAGE, 0, 1, AT_SECOND_PARCEL, AT_THIRD},
    { 19,  20, SHORT_MINUS_16, 0, 1, AT_SECOND, AT_SECOND},
    { 19,  24, LONG_SAME_PAGE, 0, 0, AT_SECOND, AT_THIRD},
    { 21,  24, SHORT_SPLIT, 0, 1, AT_SECOND, AT_SECOND_PARCEL},
    { 21,  24, SHORT_SAME_PAGE, 0, 0, AT_SECOND_PARCEL, AT_THIRD},
    { 23,  23, LONG_MINUS_32 | LONG_MINUS_48, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    { 23,  23, LONG_MINUS_16, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 24,  24, LONG_SPLIT, 1, 0, AT_FINAL_PARCEL, AT_SECOND},
    { 25,  31, LONG_SPLIT, 1, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 32,  34, LONG_SPLIT, 0, 1, AT_FINAL_PARCEL, AT_SECOND},
    { 35,  35, LONG_SPLIT, 0, 1, AT_SECOND, AT_SECOND},
    { 36,  40, LONG_SPLIT, 0, 0, AT_SECOND, AT_THIRD},
    {0},
};

static bool last_packet_cursor_matches(const struct last_packet_row *r, unsigned phase, uint32_t cursor)
{
    const struct queue_row *const q = &r->latch.dma;
    switch (phase) {
    case AT_SEAM:
        return cursor == (q->source[0] + PAGE) / PAGE * PAGE;
    case AT_FINAL_PARCEL:
        return cursor == q->source[0] + last_packet_offset(q->source[0], q->first_bytes);
    case AT_SECOND:
        return cursor == q->source[1];
    case AT_SECOND_PARCEL:
        return cursor == q->source[1] + 128;
    case AT_SECOND_END:
        return cursor == q->source[1] + r->second_bytes;
    case AT_THIRD:
        return cursor == r->latch.source;
    case AT_THIRD_END:
        return cursor == r->latch.source + r->latch.bytes;
    }
    return false;
}

static unsigned last_packet_grade_progress(const struct last_packet_row *r)
{
    static const struct packet_progress_plateau *const schedules[][3] = {
        [LATCH_SHAM] = {packet_two_only},
        [LATCH_ADDRESS] = {packet_address_only, packet_early_mem_address_only},
        [LATCH_OFFER] = {packet_offers, packet_early_mem_offers, packet_early_dram_offers},
    };
    const struct queue_row *const q = &r->latch.dma;
    const struct third_taps *const taps = &r->latch.taps;
    const unsigned region = 1u << (r->source_case + (q->first_bytes == MAX_BYTES ? PACKET_PLACEMENTS : 0));
    const struct packet_progress_plateau *p = schedules[q->kind][r->strobes];
    if (!p)
        return BAD_SETUP;
    for (; p->regions; ++p)
        if ((p->regions & region) && p->first_slot <= q->slot && q->slot <= p->last_slot)
            return (p->full_before != taps->full_before ? PACKET_BAD_FULL_BEFORE : 0) |
                   (p->full_after != taps->full_after ? PACKET_BAD_FULL_AFTER : 0) |
                   (!last_packet_cursor_matches(r, p->dram_before, taps->dram_before) ? PACKET_BAD_DRAM_BEFORE : 0) |
                   (!last_packet_cursor_matches(r, p->dram_after, taps->dram_after) ? PACKET_BAD_DRAM_AFTER : 0);
    return BAD_SETUP;
}
