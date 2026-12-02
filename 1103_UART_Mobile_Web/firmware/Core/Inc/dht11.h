#ifndef DHT11_H
#define DHT11_H

#include <stdint.h>

typedef struct
{
  uint16_t temperature_tenths;
  uint16_t humidity_tenths;
} Dht11Sample;

void Dht11_Init(void);
void Dht11_Start(void);
void Dht11_Task(void);
uint8_t Dht11_TakeResult(Dht11Sample *sample, uint8_t *error_code);
void Dht11_SetForcedError(uint8_t enabled);
uint8_t Dht11_IsBusy(void);

#endif
