/**
  ******************************************************************************
  * @file    app.h
  * @brief   PWM breathing LED application layer (steady / blink / breathe)
  *
  *  EXTI0 ISR  : App_OnExti()    - count candidate edges only
  *  TIM6 ISR   : App_OnTick1ms() - increment 1 ms tick only
  *  main loop  : App_Poll()      - take event, debounce, switch mode, update CCR1
  *  TIM10      : hardware PWM output, no CPU load
  ******************************************************************************
  */
#ifndef __APP_H
#define __APP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

typedef enum
{
    LED_MODE_ON     = 0,   /* steady on, CCR1 = 800 */
    LED_MODE_BLINK  = 1,   /* blink, toggle every 500 ms */
    LED_MODE_BREATH = 2,   /* breathe, update every 5 ms */
    LED_MODE_NUM
} LedMode;

void     App_Init(void);
void     App_OnExti(uint16_t pin);
void     App_OnTick1ms(void);
void     App_Poll(void);
LedMode  App_GetMode(void);
uint16_t App_GetCcr(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_H */
