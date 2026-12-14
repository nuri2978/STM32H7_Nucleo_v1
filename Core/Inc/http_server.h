/**
 * @file    http_server.h
 * @brief   LwIP netconn tabanlı basit HTTP sunucusu (port 80).
 *
 * Uç noktalar:
 *   GET  /                          -> web arayüzü (HTML)
 *   GET  /api/status                -> sistem + task + LED durumu (JSON)
 *   POST /api/led?id=1&state=toggle -> LED kontrolü (id: 1 = MCU_LED_1, 2 = PE4; state: on|off|toggle)
 *   POST /api/load?value=30         -> LoadGen task'ının CPU yükü (%0..90)
 */
#ifndef HTTP_SERVER_H
#define HTTP_SERVER_H

#include "codegen_check.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HTTP_SERVER_PORT  80

/** HttpServer task'ını oluşturur. MX_LWIP_Init() sonrasında çağrılmalıdır. */
void HttpServer_Start(void);

#ifdef __cplusplus
}
#endif

#endif /* HTTP_SERVER_H */
