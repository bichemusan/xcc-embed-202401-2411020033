#include "app_clock.h"
#include "main.h"

static volatile AppDateTime g_clock;

static uint8_t is_leap_year(uint16_t year)
{
  return (uint8_t)(((year % 4U) == 0U &&
                   ((year % 100U) != 0U || (year % 400U) == 0U)) ? 1U : 0U);
}

static uint8_t days_in_month(uint16_t year, uint8_t month)
{
  static const uint8_t days[12] =
  {
    31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U
  };

  if ((month < 1U) || (month > 12U))
  {
    return 0U;
  }

  if ((month == 2U) && is_leap_year(year))
  {
    return 29U;
  }

  return days[month - 1U];
}

void AppClock_Init(void)
{
  g_clock.year = 2000U;
  g_clock.month = 1U;
  g_clock.day = 1U;
  g_clock.weekday = 6U;
  g_clock.hour = 0U;
  g_clock.minute = 0U;
  g_clock.second = 0U;
}

void AppClock_Get(AppDateTime *out)
{
  uint32_t primask;

  if (out == 0)
  {
    return;
  }

  primask = __get_PRIMASK();
  __disable_irq();
  *out = g_clock;
  __set_PRIMASK(primask);
}

uint8_t AppClock_SetPacket(const uint8_t packet[7])
{
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t weekday;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  uint32_t primask;

  year = (uint16_t)(2000U + packet[0]);
  month = packet[1];
  day = packet[2];
  weekday = packet[3];
  hour = packet[4];
  minute = packet[5];
  second = packet[6];

  if ((month < 1U) || (month > 12U) ||
      (day < 1U) || (day > days_in_month(year, month)) ||
      (weekday < 1U) || (weekday > 7U) ||
      (hour > 23U) || (minute > 59U) || (second > 59U))
  {
    return 0U;
  }

  primask = __get_PRIMASK();
  __disable_irq();
  g_clock.year = year;
  g_clock.month = month;
  g_clock.day = day;
  g_clock.weekday = weekday;
  g_clock.hour = hour;
  g_clock.minute = minute;
  g_clock.second = second;
  __set_PRIMASK(primask);
  return 1U;
}

void AppClock_OnSecond(void)
{
  uint8_t second = (uint8_t)(g_clock.second + 1U);

  if (second < 60U)
  {
    g_clock.second = second;
    return;
  }

  g_clock.second = 0U;
  if (g_clock.minute < 59U)
  {
    g_clock.minute++;
    return;
  }

  g_clock.minute = 0U;
  if (g_clock.hour < 23U)
  {
    g_clock.hour++;
    return;
  }

  /*
   * The course base version deliberately has no RTC/calendar rollover.
   * Date and weekday remain unchanged at midnight until the next TIME packet.
   */
  g_clock.hour = 0U;
}

void AppClock_Adjust(uint8_t field, int8_t amount)
{
  int16_t value;
  uint32_t primask;

  primask = __get_PRIMASK();
  __disable_irq();

  if (field == 0U)
  {
    value = (int16_t)g_clock.hour + amount;
    while (value < 0) value += 24;
    while (value > 23) value -= 24;
    g_clock.hour = (uint8_t)value;
  }
  else if (field == 1U)
  {
    value = (int16_t)g_clock.minute + amount;
    while (value < 0) value += 60;
    while (value > 59) value -= 60;
    g_clock.minute = (uint8_t)value;
  }
  else if (field == 2U)
  {
    g_clock.second = 0U;
  }

  __set_PRIMASK(primask);
}
