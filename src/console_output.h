#ifndef ACCU64_CONSOLE_OUTPUT_H
#define ACCU64_CONSOLE_OUTPUT_H
#include <stdbool.h>
bool accu_console_interactive(void);
void accu_console_printf(const char *, ...) __attribute__((format(printf, 1, 2)));
#endif
