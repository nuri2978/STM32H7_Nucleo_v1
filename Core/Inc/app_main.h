/**
 * @file    app_main.h
 * @brief   Uygulama giriş noktaları. CubeMX'in ürettiği freertos.c içindeki
 *          USER CODE bölümlerinden çağrılır.
 */
#ifndef APP_MAIN_H
#define APP_MAIN_H

#include "codegen_check.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** MX_FREERTOS_Init() içinden, scheduler başlamadan önce çağrılır. */
void App_PreKernelInit(void);

/** StartDefaultTask() içinden, MX_LWIP_Init() sonrasında çağrılır. */
void App_Start(void);

/** ST-LINK sanal COM portuna (USART3, 115200 8N1) printf benzeri log. */
void App_Log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** Web'den LED komutu gelince çağrılır: LED durum göstergesi olmayı bırakır. */
void App_LedWebTakeover(void);

/** LoadGen task'ının yapay CPU yükü (%0..%90). */
void     App_SetLoad(uint32_t percent);
uint32_t App_GetLoad(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_MAIN_H */
