#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>

void Protocol_Init(void);
void Protocol_Task(void);
void Protocol_SendEnvironment(uint8_t sequence, uint16_t temperature_tenths,
                              uint16_t humidity_tenths);
void Protocol_SendDhtError(uint8_t error_code);
uint8_t Protocol_GetAckCount(void);

#endif
