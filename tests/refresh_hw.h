#ifndef ACCU64_REFRESH_MODEL_HW_H
#define ACCU64_REFRESH_MODEL_HW_H
#include <stdint.h>
#include <stdbool.h>
#define TICKS_FROM_US(n) ((n) * 375u / 8u)
#define TICKS_FROM_MS(n) ((n) * 46875u)
uint32_t refresh_read(uintptr_t);
void refresh_write(uintptr_t, uint32_t);
uint32_t refresh_count(void);
struct accu_refresh_edge;
bool rising_edge(struct accu_refresh_edge *, uint32_t limit);
#endif
