#ifndef BSP_LCD_H
#define BSP_LCD_H

#include <stdint.h>

#define LCD_COLOR_BLACK       0x0000U
#define LCD_COLOR_WHITE       0xFFFFU
#define LCD_COLOR_NAVY        0x0010U
#define LCD_COLOR_BLUE        0x001FU
#define LCD_COLOR_CYAN        0x07FFU
#define LCD_COLOR_GREEN       0x07E0U
#define LCD_COLOR_YELLOW      0xFFE0U
#define LCD_COLOR_RED         0xF800U
#define LCD_COLOR_GRAY        0x8410U

void Lcd_Init(void);
void Lcd_FillRect(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                  uint16_t color);
void Lcd_DrawText(uint16_t x, uint16_t y, const char *text, uint16_t color,
                  uint16_t background, uint8_t scale);

#endif
