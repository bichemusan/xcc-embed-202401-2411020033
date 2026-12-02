#include "bsp_seg.h"
#include "app_clock.h"
#include "main.h"

#define SEG_LATCH_REG (*(volatile uint16_t *)0x68000000UL)

static const uint8_t g_segment_patterns[10] =
{
  0x3FU, 0x06U, 0x5BU, 0x4FU, 0x66U,
  0x6DU, 0x7DU, 0x07U, 0x7FU, 0x6FU
};

static uint8_t g_digit_index;

void Seg_Init(void)
{
  g_digit_index = 0U;
  SEG_LATCH_REG = 0xFFFFU;
}

void Seg_Tick(void)
{
  AppDateTime now;
  uint8_t digit;
  uint8_t position;
  uint16_t frame;
  uint16_t digit_select;

  AppClock_Get(&now);
  position = g_digit_index;
  switch (position)
  {
    case 0U: digit = (uint8_t)(now.hour / 10U); break;
    case 1U: digit = (uint8_t)(now.hour % 10U); break;
    case 2U: digit = (uint8_t)(now.minute / 10U); break;
    case 3U: digit = (uint8_t)(now.minute % 10U); break;
    case 4U: digit = (uint8_t)(now.second / 10U); break;
    default: digit = (uint8_t)(now.second % 10U); break;
  }

  digit_select = (uint16_t)(0xFFU & (uint8_t)~(uint8_t)(1U << position));
  frame = (uint16_t)((digit_select << 8) |
                     (uint8_t)~g_segment_patterns[digit]);
  if ((position == 1U) || (position == 3U))
  {
    frame &= (uint16_t)~0x80U;
  }

  SEG_LATCH_REG = frame;
  g_digit_index = (uint8_t)((g_digit_index + 1U) % 6U);
}
