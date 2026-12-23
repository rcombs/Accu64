static NCC_CODE void ncc_draw(uint32_t *out, unsigned x, unsigned y, unsigned rows, unsigned channel)
{
    const unsigned end = (y + rows) * 4, right = x + NCC_SLOPE * rows;
    out[0] = 0x0e800000 | end;
    out[1] = (end << 16) | (y * 4);
    out[2] = x << 16;
    out[4] = x << 16;
    out[6] = right << 16;
    out[7] = (uint32_t)(-NCC_SLOPE * 65536);
    out[8] = channel == 0 ? 0x00ff0000u : channel == 1 ? 0x000000ffu : 0;
    out[9] = channel == 2 ? 0x00ff00ffu : 0x000000ffu;
    out[25] = 0x40000000;
}
