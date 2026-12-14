/**
 * @file    app_main.h
 * @brief   Uygulama giriş noktaları. CubeMX'in ürettiği freertos.c içindeki
 *          USER CODE bölümlerinden çağrılır.
 */
#ifndef APP_MAIN_H
#define APP_MAIN_H

/* 1: web sunucusu (HTTP, port 80), task monitörü ve LoadGen çalışır.
 * 0: yalnızca LwIP + ping (ICMP) + durum LED'i. */
/* 1: App_Log mesajları UART4'e (PD1, 115200) gönderilir. 0: log kapalı. */
#ifndef APP_LOG_UART
#define APP_LOG_UART 0
#endif

/* Ping (ICMP echo request) gelince PE4 (PING_OUT) HIGH olur.
 * Son ping'den bu kadar ms sonra tekrar LOW olur; 0: bir kez HIGH olur ve öyle kalır. */
/* 1: PE4 ping gelince HIGH olur. 0: PE4 yalnızca web'deki checkbox ile sürülür
 * (webserver dalında 0: iki kaynak aynı pini sürmesin). */
#ifndef PING_OUT_ENABLE
#define PING_OUT_ENABLE 0
#endif

#ifndef PING_OUT_HOLD_MS
#define PING_OUT_HOLD_MS 1000U
#endif

#ifndef APP_ENABLE_WEB
#define APP_ENABLE_WEB 1
#endif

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
