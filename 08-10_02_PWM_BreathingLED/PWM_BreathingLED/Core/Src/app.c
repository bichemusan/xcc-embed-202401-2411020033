/**
  ******************************************************************************
  * @file    app.c
  * @brief   8 路 LED（PF0~PF7）软件 PWM + 矩阵按键切换（常亮 / 闪烁 / 呼吸）
  *
  *   TIM6 10 kHz : 100 级软件 PWM（100 Hz），8 灯同步
  *   每 10 次节拍 = 1 ms : 推进消抖与灯效
  *   按键 : PE0~PE6 穷举互测（任意两脚导通即判定按下），20 ms 消抖
  ******************************************************************************
  */
#include "app.h"
#include "main.h"

/* ---------------- 可调参数 ---------------- */
#define PWM_LEVELS        100u
#define PWM_TICK_HZ       10000u
#define BLINK_HALF_MS     500u
#define BREATH_STEP_MS    10u      /* 每 10 ms 变 1 级 -> 约 2 s 一个来回 */
#define DEBOUNCE_MS       20u
#define LED_MASK          0x00FFu

#define KEY_MASK  (GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_6)

typedef enum { ST_IDLE = 0, ST_PRESS_DEB, ST_PRESSED, ST_RELEASE_DEB } DebState;

static volatile uint32_t s_ms;
static volatile uint8_t  s_duty = 100;
static volatile uint8_t  s_pwmCnt;

static LedMode  s_mode = LED_MODE_ON;
static uint32_t s_lastMs = 0;
static uint32_t s_fxMs = 0;
static uint8_t  s_dir = 1;
static DebState s_st = ST_IDLE;
static uint16_t s_cnt = 0;

/* ---------------- LED ---------------- */
static void Led_Init(void)
{
    GPIO_InitTypeDef gi = {0};
    __HAL_RCC_GPIOF_CLK_ENABLE();
    gi.Pin = LED_MASK; gi.Mode = GPIO_MODE_OUTPUT_PP; gi.Pull = GPIO_NOPULL;
    gi.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOF, &gi);
    HAL_GPIO_WritePin(GPIOF, LED_MASK, GPIO_PIN_SET);
}

static void Led_ApplyDuty(void)
{
    uint32_t mask = 0, i;
    for (i = 0; i < 8u; i++)
    {
        if (s_pwmCnt < s_duty) { mask |= (1u << i); }
    }
    GPIOF->BSRR = ((~mask) & LED_MASK) | ((mask & LED_MASK) << 16);
}

/* ---------------- 按键：穷举互测 ---------------- */
static void Key_AllInput(void)
{
    GPIO_InitTypeDef gi = {0};
    gi.Pin = KEY_MASK; gi.Mode = GPIO_MODE_INPUT; gi.Pull = GPIO_PULLUP;
    gi.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOE, &gi);
}

static uint8_t Key_Scan(void)
{
    static const uint16_t pins[7] = { GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2, GPIO_PIN_3,
                                      GPIO_PIN_4, GPIO_PIN_5, GPIO_PIN_6 };
    GPIO_InitTypeDef gi = {0};
    uint8_t i;
    uint16_t rest;

    Key_AllInput();
    if ((GPIOE->IDR & KEY_MASK) != KEY_MASK) { return 1u; }   /* 有脚被直接拉低 */

    for (i = 0; i < 7u; i++)
    {
        Key_AllInput();
        gi.Pin = pins[i]; gi.Mode = GPIO_MODE_OUTPUT_PP; gi.Pull = GPIO_NOPULL;
        gi.Speed = GPIO_SPEED_FREQ_LOW;
        HAL_GPIO_Init(GPIOE, &gi);
        HAL_GPIO_WritePin(GPIOE, pins[i], GPIO_PIN_RESET);

        for (volatile uint32_t d = 0; d < 120u; d++) { }

        rest = KEY_MASK & (uint16_t)(~pins[i]);
        if ((GPIOE->IDR & rest) != rest) { Key_AllInput(); return 1u; }
    }
    Key_AllInput();
    return 0u;
}

/* ---------------- 灯效 ---------------- */
static void App_NextMode(void)
{
    s_mode = (LedMode)((s_mode + 1u) % LED_MODE_NUM);
    s_fxMs = 0;
    switch (s_mode)
    {
    case LED_MODE_ON:     s_duty = 100; break;
    case LED_MODE_BLINK:  s_duty = 100; break;
    case LED_MODE_BREATH: s_duty = 0; s_dir = 1; break;
    default: break;
    }
}

static void App_Debounce1ms(void)
{
    uint8_t act = Key_Scan();

    switch (s_st)
    {
    case ST_IDLE:
        if (act) { s_st = ST_PRESS_DEB; s_cnt = 0; }
        break;
    case ST_PRESS_DEB:
        if (act) { if (++s_cnt >= DEBOUNCE_MS) { s_st = ST_PRESSED; App_NextMode(); } }
        else     { s_st = ST_IDLE; }
        break;
    case ST_PRESSED:
        if (!act) { s_st = ST_RELEASE_DEB; s_cnt = 0; }
        break;
    case ST_RELEASE_DEB:
        if (!act) { if (++s_cnt >= DEBOUNCE_MS) { s_st = ST_IDLE; } }
        else      { s_st = ST_PRESSED; }
        break;
    default: s_st = ST_IDLE; break;
    }
}

static void App_Effect1ms(void)
{
    s_fxMs++;
    switch (s_mode)
    {
    case LED_MODE_ON:
        break;
    case LED_MODE_BLINK:
        if ((s_fxMs % BLINK_HALF_MS) == 0u) { s_duty = (s_duty == 0u) ? 100u : 0u; }
        break;
    case LED_MODE_BREATH:
        if ((s_fxMs % BREATH_STEP_MS) == 0u)
        {
            int16_t v = (int16_t)s_duty + (int16_t)s_dir;
            if (v >= (int16_t)PWM_LEVELS) { v = (int16_t)PWM_LEVELS; s_dir = (uint8_t)-1; }
            else if (v <= 0)             { v = 0;                      s_dir = 1; }
            s_duty = (uint8_t)v;
        }
        break;
    default: break;
    }
}

/* ---------------- 对外接口 ---------------- */
void App_Init(void)
{
    s_ms = 0; s_lastMs = 0; s_fxMs = 0; s_cnt = 0;
    s_st = ST_IDLE; s_dir = 1; s_pwmCnt = 0;
    s_mode = LED_MODE_ON;
    s_duty = 100;

    Led_Init();
    Key_AllInput();
}

void App_OnExti(uint16_t pin) { (void)pin; }

void App_OnTick1ms(void)
{
    static uint8_t div = 0;

    Led_ApplyDuty();

    if (++div >= (PWM_TICK_HZ / 1000u)) { div = 0; s_ms++; }

    if (s_pwmCnt >= (PWM_LEVELS - 1u)) { s_pwmCnt = 0; } else { s_pwmCnt++; }
}

void App_Poll(void)
{
    uint32_t now = s_ms;

    while ((int32_t)(now - s_lastMs) > 0)
    {
        s_lastMs++;
        App_Debounce1ms();
        App_Effect1ms();
    }
}

LedMode App_GetMode(void) { return s_mode; }
uint16_t App_GetCcr(void) { return s_duty; }
