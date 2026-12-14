/**
 * @file    app_main.c
 * @brief   Uygulama başlatma, UART log ve örnek task'lar.
 *
 * Oluşturulan task'lar:
 *   - Monitor     : task istatistiklerini her saniye örnekler (task_monitor.c)
 *   - HttpServer  : port 80'de web arayüzü + JSON API (http_server.c)
 *   - Heartbeat   : link durumunu izler; link yokken MCU_LED_1 hızlı yanıp söner,
 *                   link gelince LED'i söndürüp web'e bırakır
 *   - LoadGen     : web'deki kaydırıcı ile ayarlanan yapay CPU yükü üretir
 *
 * CubeMX/LwIP tarafından oluşturulanlar: defaultTask, tcpip_thread, EthIf,
 * EthLink, Tmr Svc, IDLE.
 */
#include "app_main.h"

#include <stdio.h>
#include <stdarg.h>
#include <stdbool.h>
#include <string.h>

#include "main.h"
#include "cmsis_os.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "lwip/netif.h"
#include "lwip/ip4_addr.h"

#include "led_control.h"
#include "ethernetif.h"
#include "task_monitor.h"
#include "http_server.h"

extern UART_HandleTypeDef huart4;   /* main.c (CubeMX): USB-UART */
extern struct netif gnetif;         /* lwip.c (CubeMX) */

#define LOADGEN_WINDOW_MS   100U
#define LOADGEN_MAX_PCT     90U

static SemaphoreHandle_t  s_log_mutex;
static volatile uint32_t  s_load_pct;

/* ------------------------------------------------------------------------- */

void App_Log(const char *fmt, ...)
{
  char buf[192];
  va_list ap;

  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);

  if (n <= 0) return;
  if ((size_t)n >= sizeof(buf)) n = (int)sizeof(buf) - 1;

  bool locked = false;
  if ((s_log_mutex != NULL) && (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING))
  {
    xSemaphoreTake(s_log_mutex, portMAX_DELAY);
    locked = true;
  }

  HAL_UART_Transmit(&huart4, (uint8_t *)buf, (uint16_t)n, 200);

  if (locked) xSemaphoreGive(s_log_mutex);
}

void App_SetLoad(uint32_t percent)
{
  if (percent > LOADGEN_MAX_PCT) percent = LOADGEN_MAX_PCT;
  s_load_pct = percent;
}

uint32_t App_GetLoad(void)
{
  return s_load_pct;
}

/* ------------------------------------------------------------------------- */

static void log_ip(void)
{
  char ip[16], mask[16], gw[16];
  ip4addr_ntoa_r(netif_ip4_addr(&gnetif),    ip,   sizeof(ip));
  ip4addr_ntoa_r(netif_ip4_netmask(&gnetif), mask, sizeof(mask));
  ip4addr_ntoa_r(netif_ip4_gw(&gnetif),      gw,   sizeof(gw));
  App_Log("[NET] IP: %s  Mask: %s  GW: %s  ->  http://%s/\r\n", ip, mask, gw, ip);
}

static void HeartbeatTask(void *argument)
{
  (void)argument;
  bool link_prev = false;
  uint32_t diag_cnt = 0U;

  for (;;)
  {
    bool link = netif_is_link_up(&gnetif);
    if (link != link_prev)
    {
      App_Log("[NET] Ethernet link %s\r\n", link ? "UP" : "DOWN");
      if (link)
      {
        log_ip();
        Led_Set(LED_USER, false);   /* LED artık web'den kontrol edilir */
      }
      link_prev = link;
    }

    if (!link) Led_Toggle(LED_USER);

    /* Her 5 sn'de Ethernet teşhis satırı (link yokken PHY register'larıyla) */
    if (++diag_cnt >= 50U)
    {
      diag_cnt = 0U;
      Eth_LogStatus();
    }
    vTaskDelay(pdMS_TO_TICKS(100U));
  }
}

/* Her 100 ms'lik pencerenin %X'i kadar meşgul döngü, kalanında uyku.
 * Düşük öncelikli olduğundan yalnızca IDLE'dan zaman çalar. */
static void LoadGenTask(void *argument)
{
  (void)argument;

  for (;;)
  {
    uint32_t pct = s_load_pct;
    if (pct > 0U)
    {
      TickType_t start = xTaskGetTickCount();
      while ((xTaskGetTickCount() - start) < pdMS_TO_TICKS(pct * LOADGEN_WINDOW_MS / 100U))
      {
        __NOP();
      }
    }
    vTaskDelay(pdMS_TO_TICKS(LOADGEN_WINDOW_MS - (pct * LOADGEN_WINDOW_MS / 100U)) + 1U);
  }
}

/* ------------------------------------------------------------------------- */

void App_PreKernelInit(void)
{
  /* D2 SRAM1/SRAM2 saatleri: ETH descriptor'ları ve RX havuzu burada (0x30000000) */
#if defined(__HAL_RCC_D2SRAM1_CLK_ENABLE)
  __HAL_RCC_D2SRAM1_CLK_ENABLE();
#endif
#if defined(__HAL_RCC_D2SRAM2_CLK_ENABLE)
  __HAL_RCC_D2SRAM2_CLK_ENABLE();
#endif

  Led_Init();

  s_log_mutex = xSemaphoreCreateMutex();

  App_Log("\r\n=========================================\r\n");
  App_Log(" STM32H723VG FreeRTOS + LwIP (DP83848) Web Panel\r\n");
  App_Log(" SYSCLK: %lu MHz\r\n", (unsigned long)(SystemCoreClock / 1000000U));
  App_Log("=========================================\r\n");
}

void App_Start(void)
{
  BaseType_t ok;

  Monitor_Start();
  HttpServer_Start();

  ok = xTaskCreate(HeartbeatTask, "Heartbeat", 512, NULL,
                   (UBaseType_t)osPriorityBelowNormal, NULL);
  configASSERT(ok == pdPASS);

  ok = xTaskCreate(LoadGenTask, "LoadGen", 256, NULL,
                   (UBaseType_t)osPriorityLow, NULL);
  configASSERT(ok == pdPASS);
  (void)ok;

  log_ip();
  App_Log("[APP] Task'lar baslatildi.\r\n");
}
