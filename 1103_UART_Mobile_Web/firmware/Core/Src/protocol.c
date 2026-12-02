#include "protocol.h"
#include "app_clock.h"
#include "usart.h"
#include "main.h"

#define RX_RING_SIZE 1024U
#define LINE_SIZE    96U

static uint8_t g_rx_byte;
static uint8_t g_rx_ring[RX_RING_SIZE];
static volatile uint16_t g_rx_head;
static volatile uint16_t g_rx_tail;
static uint8_t g_date_packet[7];
static uint8_t g_packet_position;
static uint8_t g_ack_count;

static void ring_push(uint8_t value)
{
  uint16_t next = (uint16_t)((g_rx_head + 1U) % RX_RING_SIZE);

  if (next != g_rx_tail)
  {
    g_rx_ring[g_rx_head] = value;
    __DMB();
    g_rx_head = next;
  }
}

static uint8_t ring_pop(uint8_t *value)
{
  if (g_rx_tail == g_rx_head)
  {
    return 0U;
  }

  *value = g_rx_ring[g_rx_tail];
  __DMB();
  g_rx_tail = (uint16_t)((g_rx_tail + 1U) % RX_RING_SIZE);
  return 1U;
}

static uint16_t append_text(char *line, uint16_t position, const char *text)
{
  while ((*text != '\0') && (position < (LINE_SIZE - 1U)))
  {
    line[position] = *text;
    position++;
    text++;
  }
  return position;
}

static uint16_t append_unsigned(char *line, uint16_t position, uint32_t value)
{
  char digits[10];
  uint8_t count = 0U;

  do
  {
    digits[count] = (char)('0' + (value % 10U));
    value /= 10U;
    count++;
  }
  while ((value > 0U) && (count < 10U));

  while (count > 0U)
  {
    count--;
    if (position < (LINE_SIZE - 1U))
    {
      line[position] = digits[count];
      position++;
    }
  }
  return position;
}

static uint16_t append_tenths(char *line, uint16_t position, uint16_t value)
{
  position = append_unsigned(line, position, (uint32_t)(value / 10U));
  if (position < (LINE_SIZE - 1U))
  {
    line[position] = '.';
    position++;
  }
  if (position < (LINE_SIZE - 1U))
  {
    line[position] = (char)('0' + (value % 10U));
    position++;
  }
  return position;
}

static void send_line(const char *line, uint16_t length)
{
  if (length > 0U)
  {
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)line, length, 100U);
  }
}

static void send_ack(void)
{
  char line[16];
  uint16_t position = 0U;

  position = append_text(line, position, "ACK,");
  position = append_unsigned(line, position, g_ack_count);
  position = append_text(line, position, "\r\n");
  send_line(line, position);
}

static void process_received_byte(uint8_t value)
{
  uint8_t valid;

  g_ack_count++;
  send_ack();

  g_date_packet[g_packet_position] = value;
  g_packet_position++;
  if (g_packet_position < 7U)
  {
    return;
  }

  g_packet_position = 0U;
  valid = AppClock_SetPacket(g_date_packet);
  if (valid != 0U)
  {
    send_line("TIME,OK\r\n", 9U);
  }
  else
  {
    send_line("TIME,INVALID\r\n", 14U);
  }
}

void Protocol_Init(void)
{
  g_rx_head = 0U;
  g_rx_tail = 0U;
  g_packet_position = 0U;
  g_ack_count = 0U;
  (void)HAL_UART_Receive_IT(&huart1, &g_rx_byte, 1U);
  send_line("Hello World\r\n", 13U);
}

void Protocol_Task(void)
{
  uint8_t value;

  while (ring_pop(&value) != 0U)
  {
    process_received_byte(value);
  }
}

void Protocol_SendEnvironment(uint8_t sequence, uint16_t temperature_tenths,
                              uint16_t humidity_tenths)
{
  char line[LINE_SIZE];
  uint16_t position = 0U;

  position = append_text(line, position, "ENV,");
  position = append_unsigned(line, position, sequence);
  position = append_text(line, position, ",");
  position = append_tenths(line, position, temperature_tenths);
  position = append_text(line, position, ",");
  position = append_tenths(line, position, humidity_tenths);
  position = append_text(line, position, ",OK\r\n");
  send_line(line, position);
}

void Protocol_SendDhtError(uint8_t error_code)
{
  char line[32];
  uint16_t position = 0U;

  position = append_text(line, position, "ERR,DHT11,");
  position = append_unsigned(line, position, error_code);
  position = append_text(line, position, "\r\n");
  send_line(line, position);
}

uint8_t Protocol_GetAckCount(void)
{
  return g_ack_count;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    ring_push(g_rx_byte);
    (void)HAL_UART_Receive_IT(huart, &g_rx_byte, 1U);
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    __HAL_UART_CLEAR_OREFLAG(huart);
    __HAL_UART_CLEAR_NEFLAG(huart);
    __HAL_UART_CLEAR_FEFLAG(huart);
    __HAL_UART_CLEAR_PEFLAG(huart);
    (void)HAL_UART_Receive_IT(huart, &g_rx_byte, 1U);
  }
}
