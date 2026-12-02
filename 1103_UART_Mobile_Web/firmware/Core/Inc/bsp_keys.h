#ifndef BSP_KEYS_H
#define BSP_KEYS_H

#include <stdint.h>

void Keys_Init(void);
uint8_t Keys_Task(uint32_t now_ms);

#endif
