// Parts of the screen that the tests do not need
#include "includes.h"
#include "GPIO_Init.h"

void GPIO_InitSet(uint16_t io, GPIO_MODE mode, uint8_t af) {}
void GPIO_SetLevel(uint16_t io, uint8_t level) {}
int simKnob = 0;  // changes when somebody turns the knob
uint8_t GPIO_GetLevel(uint16_t io) { return io == LCD_ENCA_PIN ? simKnob & 1 : 1; }
void LCD_RefreshDirection(uint8_t rotate) {}
void Buzzer_AddSound(const uint16_t frequency, const uint16_t duration) {}
int simLight = 100;
void TIM_PWM_SetDutyCycle(uint16_t ch, uint8_t duty) { simLight = duty; }
void Knob_LED_SetColor(uint32_t color, uint8_t pixels) {}
FRESULT f_findfirst(DIR * d, FILINFO * i, const TCHAR * p, const TCHAR * m) { return FR_NO_FILE; }
