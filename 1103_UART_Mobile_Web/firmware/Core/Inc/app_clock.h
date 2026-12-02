#ifndef APP_CLOCK_H
#define APP_CLOCK_H

#include <stdint.h>

typedef struct
{
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t weekday;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
} AppDateTime;

void AppClock_Init(void);
void AppClock_Get(AppDateTime *out);
uint8_t AppClock_SetPacket(const uint8_t packet[7]);
void AppClock_OnSecond(void);
void AppClock_Adjust(uint8_t field, int8_t amount);

#endif
