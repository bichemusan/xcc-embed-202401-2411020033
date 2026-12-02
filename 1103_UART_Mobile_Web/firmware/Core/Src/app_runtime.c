#include "app_runtime.h"
#include "app_clock.h"
#include "bsp_keys.h"
#include "bsp_lcd.h"
#include "bsp_seg.h"
#include "dht11.h"
#include "protocol.h"
#include "tim.h"
#include "main.h"

typedef enum
{
  SENSOR_WAITING = 0,
  SENSOR_OK,
  SENSOR_ERROR
} SensorState;

static uint8_t g_sequence;
static uint8_t g_have_reading;
static uint8_t g_sensor_error;
static uint8_t g_last_key;
static uint8_t g_diagnostic_page;
static uint8_t g_redraw;
static uint8_t g_last_second;
static Dht11Sample g_last_sample;
static SensorState g_sensor_state;
static uint32_t g_next_sample_tick;

static void format_u8_2(char *out, uint8_t value)
{
  out[0] = (char)('0' + (value / 10U));
  out[1] = (char)('0' + (value % 10U));
}

static void format_u16_4(char *out, uint16_t value)
{
  out[0] = (char)('0' + ((value / 1000U) % 10U));
  out[1] = (char)('0' + ((value / 100U) % 10U));
  out[2] = (char)('0' + ((value / 10U) % 10U));
  out[3] = (char)('0' + (value % 10U));
}

static void format_decimal(char *out, uint16_t tenths)
{
  uint16_t whole = (uint16_t)(tenths / 10U);

  if (whole >= 100U)
  {
    out[0] = (char)('0' + (whole / 100U));
    out[1] = (char)('0' + ((whole / 10U) % 10U));
    out[2] = (char)('0' + (whole % 10U));
    out[3] = '.';
    out[4] = (char)('0' + (tenths % 10U));
    out[5] = '\0';
  }
  else
  {
    out[0] = (char)('0' + (whole / 10U));
    out[1] = (char)('0' + (whole % 10U));
    out[2] = '.';
    out[3] = (char)('0' + (tenths % 10U));
    out[4] = '\0';
  }
}

static void draw_status_page(void)
{
  AppDateTime now;
  char line[32];
  char number[6];
  uint8_t position;

  AppClock_Get(&now);
  Lcd_FillRect(0U, 0U, 320U, 40U, LCD_COLOR_NAVY);
  Lcd_DrawText(8U, 8U, "ENV MONITOR", LCD_COLOR_WHITE, LCD_COLOR_NAVY, 3U);

  Lcd_FillRect(0U, 42U, 320U, 76U, LCD_COLOR_WHITE);
  Lcd_DrawText(8U, 50U, "DATE", LCD_COLOR_BLUE, LCD_COLOR_WHITE, 2U);
  position = 0U;
  format_u16_4(&line[position], now.year);
  position = (uint8_t)(position + 4U);
  line[position++] = '-';
  format_u8_2(&line[position], now.month);
  position = (uint8_t)(position + 2U);
  line[position++] = '-';
  format_u8_2(&line[position], now.day);
  position = (uint8_t)(position + 2U);
  line[position++] = ' ';
  line[position++] = 'W';
  line[position++] = (char)('0' + now.weekday);
  line[position] = '\0';
  Lcd_DrawText(80U, 50U, line, LCD_COLOR_BLACK, LCD_COLOR_WHITE, 2U);

  Lcd_DrawText(8U, 82U, "TIME", LCD_COLOR_BLUE, LCD_COLOR_WHITE, 2U);
  position = 0U;
  format_u8_2(&line[position], now.hour);
  position = (uint8_t)(position + 2U);
  line[position++] = ':';
  format_u8_2(&line[position], now.minute);
  position = (uint8_t)(position + 2U);
  line[position++] = ':';
  format_u8_2(&line[position], now.second);
  position = (uint8_t)(position + 2U);
  line[position] = '\0';
  Lcd_DrawText(80U, 82U, line, LCD_COLOR_BLACK, LCD_COLOR_WHITE, 2U);

  Lcd_FillRect(0U, 122U, 320U, 118U, LCD_COLOR_NAVY);
  if (g_have_reading != 0U)
  {
    Lcd_DrawText(8U, 132U, "TEMP", LCD_COLOR_CYAN, LCD_COLOR_NAVY, 2U);
    format_decimal(number, g_last_sample.temperature_tenths);
    Lcd_DrawText(92U, 132U, number, LCD_COLOR_WHITE, LCD_COLOR_NAVY, 2U);
    Lcd_DrawText(190U, 132U, "C", LCD_COLOR_WHITE, LCD_COLOR_NAVY, 2U);

    Lcd_DrawText(8U, 158U, "HUMI", LCD_COLOR_CYAN, LCD_COLOR_NAVY, 2U);
    format_decimal(number, g_last_sample.humidity_tenths);
    Lcd_DrawText(92U, 158U, number, LCD_COLOR_WHITE, LCD_COLOR_NAVY, 2U);
    Lcd_DrawText(190U, 158U, "%", LCD_COLOR_WHITE, LCD_COLOR_NAVY, 2U);
  }
  else
  {
    Lcd_DrawText(8U, 132U, "TEMP  --.- C", LCD_COLOR_GRAY, LCD_COLOR_NAVY, 2U);
    Lcd_DrawText(8U, 158U, "HUMI  --.- %", LCD_COLOR_GRAY, LCD_COLOR_NAVY, 2U);
  }

  if (g_sensor_state == SENSOR_OK)
  {
    Lcd_DrawText(8U, 186U, "SENSOR OK", LCD_COLOR_GREEN,
                 LCD_COLOR_NAVY, 2U);
  }
  else if (g_sensor_state == SENSOR_ERROR)
  {
    Lcd_DrawText(8U, 186U, "DHT ERR ", LCD_COLOR_RED, LCD_COLOR_NAVY, 2U);
    number[0] = (char)('0' + g_sensor_error);
    number[1] = '\0';
    Lcd_DrawText(164U, 186U, number, LCD_COLOR_RED, LCD_COLOR_NAVY, 2U);
  }
  else
  {
    Lcd_DrawText(8U, 186U, "SENSOR WAIT", LCD_COLOR_YELLOW,
                 LCD_COLOR_NAVY, 2U);
  }

  Lcd_DrawText(8U, 212U, "USART1  115200", LCD_COLOR_WHITE,
               LCD_COLOR_NAVY, 2U);
}

static void draw_diagnostic_page(void)
{
  char number[6];
  char line[24];
  uint8_t position;

  Lcd_FillRect(0U, 0U, 320U, 240U, LCD_COLOR_BLACK);
  Lcd_DrawText(8U, 8U, "DIAGNOSTICS", LCD_COLOR_YELLOW,
               LCD_COLOR_BLACK, 3U);
  Lcd_DrawText(8U, 52U, "ENV SEQ", LCD_COLOR_CYAN, LCD_COLOR_BLACK, 2U);
  format_u16_4(number, g_sequence);
  Lcd_DrawText(140U, 52U, number, LCD_COLOR_WHITE, LCD_COLOR_BLACK, 2U);

  Lcd_DrawText(8U, 82U, "ACK", LCD_COLOR_CYAN, LCD_COLOR_BLACK, 2U);
  format_u16_4(number, Protocol_GetAckCount());
  Lcd_DrawText(92U, 82U, number, LCD_COLOR_WHITE, LCD_COLOR_BLACK, 2U);

  Lcd_DrawText(8U, 112U, "DHT ERR", LCD_COLOR_CYAN, LCD_COLOR_BLACK, 2U);
  number[0] = (char)('0' + g_sensor_error);
  number[1] = '\0';
  Lcd_DrawText(140U, 112U, number, LCD_COLOR_WHITE, LCD_COLOR_BLACK, 2U);

  Lcd_DrawText(8U, 142U, "LAST KEY", LCD_COLOR_CYAN, LCD_COLOR_BLACK, 2U);
  position = 0U;
  line[position++] = 'K';
  if (g_last_key >= 10U)
  {
    line[position++] = (char)('0' + (g_last_key / 10U));
  }
  line[position++] = (char)('0' + (g_last_key % 10U));
  line[position] = '\0';
  Lcd_DrawText(140U, 142U, line, LCD_COLOR_WHITE, LCD_COLOR_BLACK, 2U);

  Lcd_DrawText(8U, 186U, "K1 H+  K2 H-", LCD_COLOR_GRAY,
               LCD_COLOR_BLACK, 2U);
  Lcd_DrawText(8U, 212U, "K3 M+  K4 M-", LCD_COLOR_GRAY,
               LCD_COLOR_BLACK, 2U);
}

static void redraw_screen(void)
{
  if (g_diagnostic_page != 0U)
  {
    draw_diagnostic_page();
  }
  else
  {
    draw_status_page();
  }
  g_redraw = 0U;
}

static void handle_key(uint8_t key)
{
  uint32_t now;

  g_last_key = key;
  g_redraw = 1U;

  switch (key)
  {
    case 1U:
      AppClock_Adjust(0U, 1);
      break;
    case 2U:
      AppClock_Adjust(0U, -1);
      break;
    case 3U:
      AppClock_Adjust(1U, 1);
      break;
    case 4U:
      AppClock_Adjust(1U, -1);
      break;
    case 5U:
      AppClock_Adjust(2U, 0);
      break;
    case 6U:
      now = HAL_GetTick();
      g_next_sample_tick = now;
      break;
    case 7U:
      g_diagnostic_page = (uint8_t)(g_diagnostic_page == 0U ? 1U : 0U);
      break;
    case 8U:
      Dht11_SetForcedError(1U);
      g_next_sample_tick = HAL_GetTick();
      break;
    default:
      break;
  }
}

void App_Init(void)
{
  AppClock_Init();
  Keys_Init();
  Seg_Init();
  Dht11_Init();
  Lcd_Init();
  Protocol_Init();

  g_sequence = 0U;
  g_have_reading = 0U;
  g_sensor_error = 0U;
  g_last_key = 0U;
  g_diagnostic_page = 0U;
  g_sensor_state = SENSOR_WAITING;
  g_next_sample_tick = HAL_GetTick() + 2000U;
  g_last_second = 0xFFU;
  g_redraw = 1U;
  redraw_screen();

  (void)HAL_TIM_Base_Start_IT(&htim6);
  (void)HAL_TIM_Base_Start_IT(&htim7);
}

void App_Task(void)
{
  AppDateTime now;
  Dht11Sample sample;
  uint8_t result;
  uint8_t error_code = 0U;
  uint8_t key;
  uint32_t tick = HAL_GetTick();

  Protocol_Task();
  Dht11_Task();

  result = Dht11_TakeResult(&sample, &error_code);
  if (result == 1U)
  {
    g_last_sample = sample;
    g_have_reading = 1U;
    g_sensor_state = SENSOR_OK;
    g_sensor_error = 0U;
    Protocol_SendEnvironment(g_sequence, sample.temperature_tenths,
                             sample.humidity_tenths);
    g_sequence++;
    g_next_sample_tick = tick + 2000U;
    g_redraw = 1U;
  }
  else if (result == 2U)
  {
    g_sensor_state = SENSOR_ERROR;
    g_sensor_error = error_code;
    Protocol_SendDhtError(error_code);
    g_sequence++;
    g_next_sample_tick = tick + 2000U;
    g_redraw = 1U;
  }

  if ((Dht11_IsBusy() == 0U) && ((int32_t)(tick - g_next_sample_tick) >= 0))
  {
    Dht11_Start();
  }

  key = Keys_Task(tick);
  if (key != 0U)
  {
    handle_key(key);
  }

  AppClock_Get(&now);
  if (now.second != g_last_second)
  {
    g_last_second = now.second;
    g_redraw = 1U;
  }

  if (g_redraw != 0U)
  {
    redraw_screen();
  }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM6)
  {
    AppClock_OnSecond();
  }
  else if (htim->Instance == TIM7)
  {
    Seg_Tick();
  }
}
