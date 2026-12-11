#ifndef ACCU64_OPTICAL_GRID_H
#define ACCU64_OPTICAL_GRID_H

#include <libdragon.h>
#include "report.h"

unsigned accu_grid_packet_size(const uint8_t packet[ACCU_PACKET_MAX]);
unsigned accu_grid_fit(const uint8_t packets[][ACCU_PACKET_MAX], unsigned count, bool hue);

void accu_draw_grid(surface_t *screen, const uint8_t packets[][ACCU_PACKET_MAX],
                    unsigned count, bool hue);

#endif
