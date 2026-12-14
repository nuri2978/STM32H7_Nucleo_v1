/**
 * @file    app_main.c
 * @brief   Uygulama başlatma, UART log ve örnek task'lar.
 *
 * Oluşturulan task'lar:
 *   - Heartbeat   : link/ETH durumunu izler, MCU_LED_1 ile durum kodu gösterir,
 *                   PE4 (ping göstergesi) zamanlamasını yürütür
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
#include "stm32h7xx_it.h"

extern UART_HandleTypeDef huart4;   /* main.c (CubeMX): USB-UART */
extern struct netif gnetif;         /* lwip.c (CubeMX) */

static SemaphoreHandle_t  s_log_mutex;

/* ------------------------------------------------------------------------- */

void App_Log(const char *fmt, ...)
{
#if !APP_LOG_UART
  (void)fmt;   /* UART kullanılmıyor: log kapalı (polling gönderim CPU'yu meşgul etmesin) */
  return;
#endif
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

void App_AssertFailed(int line)
{
  g_fault.line = (uint32_t)line;
  Fault_Puts("\r\n[FAULT] configASSERT\r\n");
  Fault_Halt(3U, (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) ?
                 pcTaskGetName(NULL) : "assert");
}

/* FreeRTOS run-time stats saat kaynağı (FreeRTOSConfig.h makroları) */
void configureTimerForRunTimeStats(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->LAR = 0xC5ACCE55U;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

unsigned long getRunTimeCounterValue(void)
{
  return DWT->CYCCNT;
}

/* ------------------------------------------------------------------------- */

static void log_ip(void)
{
  char ip[16], mask[16], gw[16];
  ip4addr_ntoa_r(netif_ip4_addr(&gnetif),    ip,   sizeof(ip));
  ip4addr_ntoa_r(netif_ip4_netmask(&gnetif), mask, sizeof(mask));
  ip4addr_ntoa_r(netif_ip4_gw(&gnetif),      gw,   sizeof(gw));
  App_Log("[NET] IP: %s  Mask: %s  GW: %s\r\n", ip, mask, gw);
}

/* MCU_LED_1 durum kodları (UART olmadan teşhis için), 100 ms adımlarla:
 *   2 kısa yanıp sönme + ara : MAC başlatılamadı, PA1'de saat görülüyor
 *   4 kısa yanıp sönme + ara : MAC başlatılamadı, PA1'de HİÇ saat yok (sabit seviye)
 *   3 kısa yanıp sönme + ara : DP83848 MDIO'dan bulunamadı (MDC/MDIO/ETH_NRST)
 *   hızlı (5 Hz)             : PHY var, Ethernet link yok (kablo/switch)
 *   yavaş (1 Hz)             : link var, sistem çalışıyor (ping atılabilir)
 *   web'den komut gelince    : LED web'e geçer
 *   1.5 sn yanık + 1 kısa sönme : HardFault        (g_fault'a bakın)
 *   1.5 sn yanık + 2 kısa sönme : stack taşması    (g_fault.task)
 *   1.5 sn yanık + 3 kısa sönme : assert / Error_Handler
 *   hiç değişmeden sürekli yanık/sönük : sistem kilitlendi (g_boot_stage) */
static void HeartbeatTask(void *argument)
{
  (void)argument;
  bool link_prev = false;
  uint32_t diag_cnt = 0U;
  uint32_t tick = 0U;

  g_boot_stage = 40U;    /* Heartbeat çalışıyor */
  for (;;)
  {
    g_heartbeat_cnt++;
    bool link = netif_is_link_up(&gnetif);
    if (link != link_prev)
    {
      App_Log("[NET] Ethernet link %s\r\n", link ? "UP" : "DOWN");
      if (link) log_ip();
      link_prev = link;
    }

    tick++;
    if (!g_eth_diag.mac_init_ok || !g_eth_diag.phy_found)
    {
      uint32_t n = g_eth_diag.mac_init_ok ? 3U :
                   ((g_eth_diag.refclk_toggles > 100U) ? 2U : 4U);   /* blink sayısı */
      uint32_t ph = tick % 20U;                         /* 2 sn'lik döngü */
      Led_Set(LED_USER, (ph < 2U * n) && ((ph & 1U) == 0U));
    }
    else if (!link)
    {
      Led_Toggle(LED_USER);
    }
    else if ((tick % 5U) == 0U)
    {
      Led_Toggle(LED_USER);
    }

    Eth_DiagSnapshot();

#if PING_OUT_HOLD_MS > 0
    /* Son ping'den PING_OUT_HOLD_MS geçtiyse PE4'ü LOW yap */
    if ((g_ping_count != 0U) &&
        ((xTaskGetTickCount() - g_ping_last_tick) > pdMS_TO_TICKS(PING_OUT_HOLD_MS)))
    {
      PING_OUT_GPIO_Port->BSRR = (uint32_t)PING_OUT_Pin << 16;
    }
#endif

    /* Link yokken 5 sn'de bir PHY register'larını oku (link varken MDIO'ya
     * dokunma: link takibi yalnızca EthLink thread'inde) */
    if (++diag_cnt >= 50U)
    {
      diag_cnt = 0U;
      if (!link)
      {
        Eth_LogStatus();
      }
    }
    vTaskDelay(pdMS_TO_TICKS(100U));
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
  App_Log(" STM32H723VG FreeRTOS + LwIP (DP83848) ping\r\n");
  App_Log(" SYSCLK: %lu MHz\r\n", (unsigned long)(SystemCoreClock / 1000000U));
  App_Log("=========================================\r\n");
}

void App_Start(void)
{
  BaseType_t ok;

  /* En yüksek öncelik: başka bir task işlemciyi kilitlese bile LED durum
   * göstermeye devam etsin. Çoğu zaman uyuduğu için diğerlerini etkilemez. */
  ok = xTaskCreate(HeartbeatTask, "Heartbeat", 1024, NULL,
                   (UBaseType_t)osPriorityRealtime1, NULL);
  configASSERT(ok == pdPASS);

  (void)ok;

  log_ip();
  App_Log("[APP] Task'lar baslatildi.\r\n");
}
