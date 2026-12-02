#include "bsp_keys.h"
#include "main.h"

#define KEY_ROW_MASK (GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6)
#define KEY_COL_MASK (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3)

static uint32_t g_last_scan;
static uint8_t g_stable_key;
static uint8_t g_candidate_key;
static uint8_t g_candidate_count;

static void short_delay(void)
{
  volatile uint32_t count = 40U;
  while (count > 0U)
  {
    count--;
  }
}

static uint8_t scan_matrix(void)
{
  uint8_t row;
  uint8_t col;
  uint8_t found = 0U;

  for (row = 0U; row < 3U; row++)
  {
    HAL_GPIO_WritePin(GPIOE, KEY_ROW_MASK, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOE, (uint16_t)(GPIO_PIN_4 << row), GPIO_PIN_RESET);
    short_delay();

    for (col = 0U; col < 4U; col++)
    {
      if (HAL_GPIO_ReadPin(GPIOE, (uint16_t)(GPIO_PIN_0 << col)) == GPIO_PIN_RESET)
      {
        found = (uint8_t)((row * 4U) + col + 1U);
      }
    }
  }

  HAL_GPIO_WritePin(GPIOE, KEY_ROW_MASK, GPIO_PIN_SET);
  return found;
}

void Keys_Init(void)
{
  HAL_GPIO_WritePin(GPIOE, KEY_ROW_MASK, GPIO_PIN_SET);
  g_last_scan = 0U;
  g_stable_key = 0U;
  g_candidate_key = 0U;
  g_candidate_count = 0U;
}

uint8_t Keys_Task(uint32_t now_ms)
{
  uint8_t raw;

  if ((now_ms - g_last_scan) < 5U)
  {
    return 0U;
  }
  g_last_scan = now_ms;
  raw = scan_matrix();

  if (raw == g_candidate_key)
  {
    if (g_candidate_count < 255U)
    {
      g_candidate_count++;
    }
  }
  else
  {
    g_candidate_key = raw;
    g_candidate_count = 0U;
  }

  if ((g_candidate_count >= 3U) && (g_candidate_key != g_stable_key))
  {
    g_stable_key = g_candidate_key;
    return g_stable_key;
  }

  if (g_candidate_key == 0U)
  {
    g_stable_key = 0U;
  }

  return 0U;
}
