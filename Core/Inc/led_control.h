/**
 * @file    led_control.h
 * @brief   NUCLEO-H723ZG kullanıcı LED'leri (LD1 yeşil, LD2 sarı, LD3 kırmızı)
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
  LED_GREEN  = 0,   /* LD1 - PB0  (web'den kontrol edilir) */
  LED_YELLOW = 1,   /* LD2 - PE1  (web'den kontrol edilir) */
  LED_RED    = 2,   /* LD3 - PB14 (Heartbeat task'ı yakıp söndürür) */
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
