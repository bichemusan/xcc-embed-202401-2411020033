#include "dht11.h"
#include "main.h"

#define DHT11_GPIO_PORT GPIOC
#define DHT11_GPIO_PIN  GPIO_PIN_13
#define DHT11_START_MS  20U
#define DHT11_TIMEOUT_MS 10U

typedef enum
{
  DHT_STATE_IDLE = 0,
  DHT_STATE_WAIT_RESPONSE,
  DHT_STATE_DONE
} DhtState;

static volatile DhtState g_state;
static volatile uint8_t g_edge_stage;
static volatile uint8_t g_bit_count;
static volatile uint8_t g_bits[5];
static volatile uint32_t g_high_start;
static uint32_t g_measure_start_tick;
static uint8_t g_ready;
static uint8_t g_error;
static Dht11Sample g_sample;
static uint8_t g_force_error;

static void dht11_set_output(void)
{
  GPIO_InitTypeDef gpio = {0};

  gpio.Pin = DHT11_GPIO_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_OD;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(DHT11_GPIO_PORT, &gpio);
  HAL_GPIO_WritePin(DHT11_GPIO_PORT, DHT11_GPIO_PIN, GPIO_PIN_SET);
}

static void dht11_set_input_interrupt(void)
{
  GPIO_InitTypeDef gpio = {0};

  gpio.Pin = DHT11_GPIO_PIN;
  gpio.Mode = GPIO_MODE_IT_RISING_FALLING;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(DHT11_GPIO_PORT, &gpio);
}

static void dht11_append_bit(uint8_t bit)
{
  uint8_t byte_index = (uint8_t)(g_bit_count >> 3);

  g_bits[byte_index] = (uint8_t)(g_bits[byte_index] << 1);
  if (bit != 0U)
  {
    g_bits[byte_index] |= 1U;
  }
  g_bit_count++;
}

static void dht11_decode(void)
{
  uint8_t checksum;
  uint16_t humidity;
  uint16_t temperature;

  checksum = (uint8_t)(g_bits[0] + g_bits[1] + g_bits[2] + g_bits[3]);
  if (checksum != g_bits[4])
  {
    g_error = 3U;
    return;
  }

  humidity = (uint16_t)(((uint16_t)g_bits[0] * 10U) + g_bits[1]);
  temperature = (uint16_t)(((uint16_t)g_bits[2] * 10U) + g_bits[3]);
  if ((humidity > 1000U) || (temperature > 600U))
  {
    g_error = 4U;
    return;
  }

  g_sample.humidity_tenths = humidity;
  g_sample.temperature_tenths = temperature;
  g_error = 0U;
  g_ready = 1U;
}

void Dht11_Init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  __HAL_RCC_SYSCFG_CLK_ENABLE();
  dht11_set_output();
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 1U, 0U);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  g_state = DHT_STATE_IDLE;
  g_ready = 0U;
  g_error = 0U;
  g_force_error = 0U;
}

void Dht11_Start(void)
{
  uint8_t i;

  if ((g_state != DHT_STATE_IDLE) || (g_ready != 0U))
  {
    return;
  }

  if (g_force_error != 0U)
  {
    g_force_error = 0U;
    g_error = 3U;
    g_ready = 1U;
    return;
  }

  g_ready = 0U;
  g_error = 0U;
  g_bit_count = 0U;
  g_edge_stage = 0U;
  g_high_start = 0U;
  for (i = 0U; i < 5U; i++)
  {
    g_bits[i] = 0U;
  }

  dht11_set_output();
  HAL_GPIO_WritePin(DHT11_GPIO_PORT, DHT11_GPIO_PIN, GPIO_PIN_RESET);
  HAL_Delay(DHT11_START_MS);
  HAL_GPIO_WritePin(DHT11_GPIO_PORT, DHT11_GPIO_PIN, GPIO_PIN_SET);
  __HAL_GPIO_EXTI_CLEAR_IT(DHT11_GPIO_PIN);
  dht11_set_input_interrupt();
  g_measure_start_tick = HAL_GetTick();
  g_state = DHT_STATE_WAIT_RESPONSE;
}

void Dht11_Task(void)
{
  if ((g_state == DHT_STATE_WAIT_RESPONSE) &&
      ((HAL_GetTick() - g_measure_start_tick) > DHT11_TIMEOUT_MS))
  {
    g_error = (g_edge_stage == 0U) ? 1U : 2U;
    g_ready = 1U;
    g_state = DHT_STATE_DONE;
  }

  if (g_state == DHT_STATE_DONE)
  {
    EXTI->IMR &= ~DHT11_GPIO_PIN;
    dht11_set_output();
    if ((g_bit_count == 40U) && (g_error == 0U))
    {
      dht11_decode();
      g_ready = 1U;
    }
    g_state = DHT_STATE_IDLE;
  }
}

uint8_t Dht11_TakeResult(Dht11Sample *sample, uint8_t *error_code)
{
  if (g_ready == 0U)
  {
    return 0U;
  }

  g_ready = 0U;
  if (g_error == 0U)
  {
    *sample = g_sample;
    if (error_code != 0)
    {
      *error_code = 0U;
    }
    return 1U;
  }

  if (error_code != 0)
  {
    *error_code = g_error;
  }
  return 2U;
}

void Dht11_SetForcedError(uint8_t enabled)
{
  g_force_error = enabled;
}

uint8_t Dht11_IsBusy(void)
{
  return (uint8_t)(g_state != DHT_STATE_IDLE);
}

void EXTI15_10_IRQHandler(void)
{
  HAL_GPIO_EXTI_IRQHandler(DHT11_GPIO_PIN);
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  uint32_t now;
  uint32_t high_cycles;
  uint32_t cycles_per_us;
  uint8_t level;

  if ((GPIO_Pin != DHT11_GPIO_PIN) || (g_state != DHT_STATE_WAIT_RESPONSE))
  {
    return;
  }

  now = DWT->CYCCNT;
  level = (uint8_t)HAL_GPIO_ReadPin(DHT11_GPIO_PORT, DHT11_GPIO_PIN);

  if ((level == 0U) && (g_edge_stage == 0U))
  {
    g_edge_stage = 1U;
  }
  else if ((level != 0U) && (g_edge_stage == 1U))
  {
    g_edge_stage = 2U;
  }
  else if ((level == 0U) && (g_edge_stage == 2U))
  {
    g_edge_stage = 3U;
  }
  else if ((level != 0U) && (g_edge_stage == 3U))
  {
    g_high_start = now;
    g_edge_stage = 4U;
  }
  else if ((level == 0U) && (g_edge_stage == 4U))
  {
    cycles_per_us = SystemCoreClock / 1000000U;
    high_cycles = now - g_high_start;
    if (high_cycles > (50U * cycles_per_us))
    {
      dht11_append_bit(1U);
    }
    else
    {
      dht11_append_bit(0U);
    }

    if (g_bit_count == 40U)
    {
      g_state = DHT_STATE_DONE;
    }
    else
    {
      g_edge_stage = 3U;
    }
  }
  else
  {
    g_error = 2U;
    g_ready = 1U;
    g_state = DHT_STATE_DONE;
  }
}
