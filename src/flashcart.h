#ifndef ACCU64_FLASHCART_H
#define ACCU64_FLASHCART_H

#include <stdbool.h>

bool accu_flashcart_relock(void);
bool accu_flashcart_unlock(void);
bool accu_sc64_wait_usb_write(void);
bool accu_sc64_usb_read_pending(void);

#endif
