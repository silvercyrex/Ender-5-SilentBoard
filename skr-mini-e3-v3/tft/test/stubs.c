// Parts of the screen that the tests do not need
#include "includes.h"
#include "GPIO_Init.h"

void GPIO_InitSet(uint16_t io, GPIO_MODE mode, uint8_t af) {}
void GPIO_SetLevel(uint16_t io, uint8_t level) {}
uint8_t GPIO_GetLevel(uint16_t io) { return 1; }
void LCD_RefreshDirection(uint8_t rotate) {}
void Buzzer_AddSound(const uint16_t frequency, const uint16_t duration) {}
int simLight = 100;
void TIM_PWM_SetDutyCycle(uint16_t ch, uint8_t duty) { simLight = duty; }
void Knob_LED_SetColor(uint32_t color, uint8_t pixels) {}
int16_t encoderPosition = 0;
bool LCD_Enc_CheckState(void) { return false; }
void LCD_Enc_CheckSteps(void) {}
KEY_VALUES LCD_Enc_KeyValue(void) { return KEY_IDLE; }
bool LCD_Enc_ReadBtn(uint16_t duration) { return false; }
void menuMarlinMode(void) { exit(1); }
void HW_InitMode(uint8_t mode) { Serial_Init(ALL_PORTS); }
void rrfParseAck(const char * s) {}
void parseJobListResponse(const char * s) {}
void parseMacroListResponse(const char * s) {}
FRESULT f_findfirst(DIR * d, FILINFO * i, const TCHAR * p, const TCHAR * m) { return FR_NO_FILE; }
