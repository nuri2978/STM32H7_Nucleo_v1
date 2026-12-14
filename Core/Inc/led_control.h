/**
 * @file    led_control.h
 * @brief   Kart LED'leri: MCU_LED_1 (PB14, R42 270R + D8, aktif-yüksek) ve PE4 çıkışı
 */
#ifndef LED_CONTROL_H
#define LED_CONTROL_H

#include "codegen_check.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
  LED_USER = 0,     /* MCU_LED_1 - PB14: link yokken Heartbeat yakıp söndürür,
                       link varken web'den kontrol edilir */
  LED_PE4,          /* PE4 (PING_OUT): web'deki checkbox ile açılıp kapatılır */
  LED_COUNT
} led_id_t;

void Led_Init(void);
void Led_Set(led_id_t id, bool on);
void Led_Toggle(led_id_t id);
bool Led_Get(led_id_t id);

#ifdef __cplusplus
}
#endif

#endif /* LED_CONTROL_H */
