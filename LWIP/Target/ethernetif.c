/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : ethernetif.c
  * Description        : This file provides code for the configuration
  *                      of the ethernetif.c MiddleWare.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2024 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "lwip/opt.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include "netif/etharp.h"
#include "lwip/ethip6.h"
#include "ethernetif.h"
#include "dp83848.h"
#include <string.h>
#include "cmsis_os.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include <stdbool.h>
#include "lwip/tcpip.h"

/* Within 'USER CODE' section, code will be kept by default at each generation */
/* USER CODE BEGIN 0 */
#include "app_main.h"
#include "stm32h7xx_it.h"

/* Teşhis bilgisi: debugger'da (Live Expressions) "g_eth_diag" */
volatile eth_diag_t g_eth_diag;
static int32_t      s_phy_init_status = -1;
/* USER CODE END 0 */

/* Private define ------------------------------------------------------------*/
/* The time to block waiting for input. */
#define TIME_WAITING_FOR_INPUT ( portMAX_DELAY )
/* Time to block waiting for transmissions to finish */
#define ETHIF_TX_TIMEOUT (2000U)
/* USER CODE BEGIN OS_THREAD_STACK_SIZE_WITH_RTOS */
/* Stack size of the interface thread */
#define INTERFACE_THREAD_STACK_SIZE ( 1024 )   /* word: 4 KB */
/* USER CODE END OS_THREAD_STACK_SIZE_WITH_RTOS */
/* Network interface name */
#define IFNAME0 's'
#define IFNAME1 't'

/* ETH Setting  */
#define ETH_DMA_TRANSMIT_TIMEOUT               ( 20U )
#define ETH_TX_BUFFER_MAX             ((ETH_TX_DESC_CNT) * 2U)
/* ETH_RX_BUFFER_SIZE: heth.Init.RxBuffLen ile aynı olmalı */
#ifndef ETH_RX_BUFFER_SIZE
#define ETH_RX_BUFFER_SIZE                     ( 1536UL )
#endif

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

/* Private variables ---------------------------------------------------------*/
/*
@Note: This interface is implemented to operate in zero-copy mode only:
        - Rx buffers are allocated statically and passed directly to the LwIP stack
          they will return back to ETH DMA after been processed by the stack.
        - Tx Buffers will be allocated from LwIP stack memory heap,
          then passed to ETH HAL driver.

@Notes:
  1.a. ETH DMA Rx descriptors must be contiguous, the default count is 4,
       to customize it please redefine ETH_RX_DESC_CNT in ETH GUI (Rx Descriptor Length)
       so that updated value will be generated in stm32xxxx_hal_conf.h
  1.b. ETH DMA Tx descriptors must be contiguous, the default count is 4,
       to customize it please redefine ETH_TX_DESC_CNT in ETH GUI (Tx Descriptor Length)
       so that updated value will be generated in stm32xxxx_hal_conf.h

  2.a. Rx Buffers number must be between ETH_RX_DESC_CNT and 2*ETH_RX_DESC_CNT
  2.b. Rx Buffers must have the same size: ETH_RX_BUFFER_SIZE, this value must
       passed to ETH DMA in the init field (heth.Init.RxBuffLen)
  2.c  The RX Ruffers addresses and sizes must be properly defined to be aligned
       to L1-CACHE line size (32 bytes).
*/

/* Data Type Definitions */
typedef enum
{
  RX_ALLOC_OK       = 0x00,
  RX_ALLOC_ERROR    = 0x01
} RxAllocStatusTypeDef;

typedef struct
{
  struct pbuf_custom pbuf_custom;
  uint8_t buff[(ETH_RX_BUFFER_SIZE + 31) & ~31] __ALIGNED(32);
} RxBuff_t;

/* Memory Pool Declaration */
#define ETH_RX_BUFFER_CNT             12U
LWIP_MEMPOOL_DECLARE(RX_POOL, ETH_RX_BUFFER_CNT, sizeof(RxBuff_t), "Zero-copy RX PBUF pool");

/* Variable Definitions */
static uint8_t RxAllocStatus;

#if defined ( __ICCARM__ ) /*!< IAR Compiler */

#pragma location=0x30000000
ETH_DMADescTypeDef  DMARxDscrTab[ETH_RX_DESC_CNT]; /* Ethernet Rx DMA Descriptors */
#pragma location=0x30000060
ETH_DMADescTypeDef  DMATxDscrTab[ETH_TX_DESC_CNT]; /* Ethernet Tx DMA Descriptors */

#elif defined ( __CC_ARM )  /* MDK ARM Compiler */

__attribute__((at(0x30000000))) ETH_DMADescTypeDef  DMARxDscrTab[ETH_RX_DESC_CNT]; /* Ethernet Rx DMA Descriptors */
__attribute__((at(0x30000060))) ETH_DMADescTypeDef  DMATxDscrTab[ETH_TX_DESC_CNT]; /* Ethernet Tx DMA Descriptors */

#elif defined ( __GNUC__ ) /* GNU Compiler */

ETH_DMADescTypeDef DMARxDscrTab[ETH_RX_DESC_CNT] __attribute__((section(".RxDecripSection"))); /* Ethernet Rx DMA Descriptors */
ETH_DMADescTypeDef DMATxDscrTab[ETH_TX_DESC_CNT] __attribute__((section(".TxDecripSection")));   /* Ethernet Tx DMA Descriptors */

#endif

/* USER CODE BEGIN 2 */
/* RX pbuf havuzu D2 SRAM'e (0x30000200, linker script'teki .lwip_sec) yerleşir */
#if defined ( __GNUC__ )
__attribute__((section(".Rx_PoolSection"))) extern u8_t memp_memory_RX_POOL_base[];
#endif
/* USER CODE END 2 */

osSemaphoreId RxPktSemaphore = NULL;   /* Semaphore to signal incoming packets */
osSemaphoreId TxPktSemaphore = NULL;   /* Semaphore to signal transmit packet complete */

/* Global Ethernet handle */
ETH_HandleTypeDef heth;
ETH_TxPacketConfig TxConfig;

/* Private function prototypes -----------------------------------------------*/
int32_t ETH_PHY_IO_Init(void);
int32_t ETH_PHY_IO_DeInit (void);
int32_t ETH_PHY_IO_ReadReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t *pRegVal);
int32_t ETH_PHY_IO_WriteReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t RegVal);
int32_t ETH_PHY_IO_GetTick(void);

dp83848_Object_t DP83848;
dp83848_IOCtx_t  DP83848_IOCtx = {ETH_PHY_IO_Init,
                                  ETH_PHY_IO_DeInit,
                                  ETH_PHY_IO_WriteReg,
                                  ETH_PHY_IO_ReadReg,
                                  ETH_PHY_IO_GetTick};

/* USER CODE BEGIN 3 */
/* MDIO erişimi tek seferde bir task: EthLink thread'i ile Heartbeat'in
 * Eth_LogStatus'u aynı anda PHY okursa sonuçlar karışır (sahte link düşmesi). */
static SemaphoreHandle_t s_mdio_mutex;
/* RX descriptor listesine tek seferde tek erişim: EthIf (HAL_ETH_ReadData)
 * ile Eth_Restart aynı anda çalışırsa aynı tampon iki kez serbest bırakılır. */
static SemaphoreHandle_t s_rx_mutex;

static bool mdio_lock(void)
{
  if ((s_mdio_mutex != NULL) && (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING))
  {
    xSemaphoreTake(s_mdio_mutex, portMAX_DELAY);
    return true;
  }
  return false;
}
/* USER CODE END 3 */

/* Private functions ---------------------------------------------------------*/
void pbuf_free_custom(struct pbuf *p);

/**
  * @brief  Ethernet Rx Transfer completed callback
  * @param  handlerEth: ETH handler
  * @retval None
  */
void HAL_ETH_RxCpltCallback(ETH_HandleTypeDef *handlerEth)
{
  osSemaphoreRelease(RxPktSemaphore);
}
/**
  * @brief  Ethernet Tx Transfer completed callback
  * @param  handlerEth: ETH handler
  * @retval None
  */
void HAL_ETH_TxCpltCallback(ETH_HandleTypeDef *handlerEth)
{
  osSemaphoreRelease(TxPktSemaphore);
}
/**
  * @brief  Ethernet DMA transfer error callback
  * @param  handlerEth: ETH handler
  * @retval None
  */
void HAL_ETH_ErrorCallback(ETH_HandleTypeDef *handlerEth)
{
  if((HAL_ETH_GetDMAError(handlerEth) & ETH_DMACSR_RBU) == ETH_DMACSR_RBU)
  {
     osSemaphoreRelease(RxPktSemaphore);
  }
}

/* USER CODE BEGIN 4 */
/* Proje düzeltmeleri bu dosyada YALNIZCA USER CODE bloklarındadır; CubeMX
 * "Generate Code" yapılsa da silinmezler. Üretilen low_level_output,
 * ethernetif_input ve ethernet_link_thread döngüsü kullanılmaz; yerlerine
 * USER CODE 8'deki sürümler çalışır. */
/* RX: DMA'nın yazdığı tamponlar (AXI SRAM, D-Cache kapalı). Her çerçeve
 * EthIf thread'inde hemen lwIP pbuf'una kopyalanır ve tampon geri verilir;
 * zero-copy'deki "tampon hem DMA'da hem lwIP'de" durumu oluşamaz. */
#define ETH_RX_SEG_CNT   12U   /* 4 descriptor + bol yedek */
typedef struct rx_seg
{
  uint8_t        data[ETH_RX_BUFFER_SIZE];   /* ilk alan: tampon adresi == yapı adresi */
  struct rx_seg *next;
  uint32_t       len;
  volatile uint32_t used;
} __attribute__((aligned(32))) rx_seg_t;
static rx_seg_t s_rx_seg[ETH_RX_SEG_CNT];

static uint8_t *Eth_RxSegAlloc(void);
static void  Eth_RxSegFreeChain(rx_seg_t *seg);
static void  Eth_FixRxTail(void);
static err_t Eth_LinkOutput(struct netif *netif, struct pbuf *p);
static void  Eth_InputThread(void *argument);
static void  Eth_LinkLoop(struct netif *netif) __attribute__((noreturn));
static void  Eth_Restart(uint32_t speed, uint32_t duplex);
/* USER CODE END 4 */

/*******************************************************************************
                       LL Driver Interface ( LwIP stack --> ETH)
*******************************************************************************/
/**
 * @brief In this function, the hardware should be initialized.
 * Called from ethernetif_init().
 *
 * @param netif the already initialized lwip network interface structure
 *        for this ethernetif
 */
static void low_level_init(struct netif *netif)
{
  HAL_StatusTypeDef hal_eth_init_status = HAL_OK;
/* USER CODE BEGIN OS_THREAD_ATTR_CMSIS_RTOS_V2 */
  osThreadAttr_t attributes;
/* USER CODE END OS_THREAD_ATTR_CMSIS_RTOS_V2 */
  uint32_t duplex, speed = 0;
  int32_t PHYLinkState = 0;
  ETH_MACConfigTypeDef MACConf = {0};
  /* Start ETH HAL Init */

  uint8_t MACAddr[6] ;
  heth.Instance = ETH;
  MACAddr[0] = 0x00;
  MACAddr[1] = 0x80;
  MACAddr[2] = 0xE1;
  MACAddr[3] = 0x00;
  MACAddr[4] = 0x00;
  MACAddr[5] = 0x00;
  heth.Init.MACAddr = &MACAddr[0];
  heth.Init.MediaInterface = HAL_ETH_RMII_MODE;
  heth.Init.TxDesc = DMATxDscrTab;
  heth.Init.RxDesc = DMARxDscrTab;
  heth.Init.RxBuffLen = ETH_RX_BUFFER_SIZE;

  /* USER CODE BEGIN MACADDRESS */
  {
    /* HAL MAC adresinin yalnızca işaretçisini saklar; üretilen kodda MACAddr
     * yerel (stack) dizidir. Eth_Restart HAL_ETH_Init'i tekrar çağırdığında
     * geçersiz olur: kalıcı bir kopyaya yönlendir. */
    static uint8_t s_mac_addr[6];
    memcpy(s_mac_addr, MACAddr, sizeof(s_mac_addr));
    heth.Init.MACAddr = s_mac_addr;
  }
  {
    /* PA1 (ETH_RMII_REF_CLK) üzerinde saat var mı? MAC init'ten önce pini giriş
     * yapıp hızlıca örnekle: 50 MHz varsa seviye sürekli değişir. Sonra
     * HAL_ETH_MspInit pini tekrar ETH alternatif fonksiyonuna alır. */
    GPIO_InitTypeDef gi = {0};
    g_boot_stage = 11U;   /* low_level_init: REF_CLK testi */
    if (s_mdio_mutex == NULL) s_mdio_mutex = xSemaphoreCreateMutex();
    if (s_rx_mutex == NULL)   s_rx_mutex   = xSemaphoreCreateMutex();
    uint32_t prev, cur, toggles = 0U;
    __HAL_RCC_GPIOA_CLK_ENABLE();
    gi.Pin = GPIO_PIN_1;
    gi.Mode = GPIO_MODE_INPUT;
    gi.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gi);
    prev = GPIOA->IDR & GPIO_PIN_1;
    for (uint32_t i = 0U; i < 20000U; i++)
    {
      cur = GPIOA->IDR & GPIO_PIN_1;
      if (cur != prev) { toggles++; prev = cur; }
    }
    g_eth_diag.refclk_toggles = toggles;
    g_eth_diag.refclk_level = (prev != 0U) ? 1U : 0U;
    App_Log("[ETH] PA1 REF_CLK testi: %lu degisim (%s)\r\n", (unsigned long)toggles,
            (toggles > 100U) ? "saat var" : "SAAT YOK");
  }
  /* USER CODE END MACADDRESS */

  g_boot_stage = 12U;   /* HAL_ETH_Init çağrılıyor */
  hal_eth_init_status = HAL_ETH_Init(&heth);
  g_boot_stage = 13U;   /* HAL_ETH_Init döndü */
  g_eth_diag.mac_init_ok = (hal_eth_init_status == HAL_OK) ? 1U : 0U;
  if (hal_eth_init_status != HAL_OK)
  {
    /* En sık sebep: PA1'e (ETH_RMII_REF_CLK) 50 MHz saat gelmiyor; MAC
     * yazılım reset'i REF_CLK olmadan tamamlanmaz. */
    App_Log("[ETH] HAL_ETH_Init HATA (err=0x%lx). PA1 REF_CLK 50 MHz var mi?\r\n",
            (unsigned long)HAL_ETH_GetError(&heth));
  }
  else
  {
    App_Log("[ETH] HAL_ETH_Init OK (RMII)\r\n");
  }

  memset(&TxConfig, 0 , sizeof(ETH_TxPacketConfig));
  TxConfig.Attributes = ETH_TX_PACKETS_FEATURES_CSUM | ETH_TX_PACKETS_FEATURES_CRCPAD;
  TxConfig.ChecksumCtrl = ETH_CHECKSUM_IPHDR_PAYLOAD_INSERT_PHDR_CALC;
  TxConfig.CRCPadCtrl = ETH_CRC_PAD_INSERT;

  /* End ETH HAL Init */

  /* Initialize the RX POOL */
  LWIP_MEMPOOL_INIT(RX_POOL);

#if LWIP_ARP || LWIP_ETHERNET

  /* set MAC hardware address length */
  netif->hwaddr_len = ETH_HWADDR_LEN;

  /* set MAC hardware address */
  netif->hwaddr[0] =  heth.Init.MACAddr[0];
  netif->hwaddr[1] =  heth.Init.MACAddr[1];
  netif->hwaddr[2] =  heth.Init.MACAddr[2];
  netif->hwaddr[3] =  heth.Init.MACAddr[3];
  netif->hwaddr[4] =  heth.Init.MACAddr[4];
  netif->hwaddr[5] =  heth.Init.MACAddr[5];

  /* maximum transfer unit */
  netif->mtu = ETH_MAX_PAYLOAD;

  /* Accept broadcast address and ARP traffic */
  /* don't set NETIF_FLAG_ETHARP if this device is not an ethernet one */
  #if LWIP_ARP
    netif->flags |= NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;
  #else
    netif->flags |= NETIF_FLAG_BROADCAST;
  #endif /* LWIP_ARP */

  /* create a binary semaphore used for informing ethernetif of frame reception */
  RxPktSemaphore = osSemaphoreNew(1, 0, NULL);

  /* create a binary semaphore used for informing ethernetif of frame transmission */
  TxPktSemaphore = osSemaphoreNew(1, 0, NULL);

  /* create the task that handles the ETH_MAC */
/* USER CODE BEGIN OS_THREAD_NEW_CMSIS_RTOS_V2 */
  memset(&attributes, 0x0, sizeof(osThreadAttr_t));
  attributes.name = "EthIf";
  attributes.stack_size = INTERFACE_THREAD_STACK_SIZE * 4;
  attributes.priority = osPriorityRealtime;
  osThreadNew(Eth_InputThread, netif, &attributes);
  /* Üretilen low_level_output yerine sağlamlaştırılmış sürüm (bkz. USER CODE 8) */
  netif->linkoutput = Eth_LinkOutput;
  g_boot_stage = 14U;   /* EthIf thread oluşturuldu, PHY init'e geçiliyor */
/* USER CODE END OS_THREAD_NEW_CMSIS_RTOS_V2 */

/* USER CODE BEGIN PHY_PRE_CONFIG */

/* USER CODE END PHY_PRE_CONFIG */
  /* Set PHY IO functions */
  DP83848_RegisterBusIO(&DP83848, &DP83848_IOCtx);

  /* Initialize the DP83848 ETH PHY */
  s_phy_init_status = DP83848_Init(&DP83848);
  if(s_phy_init_status != DP83848_STATUS_OK)
  {
    App_Log("[ETH] DP83848 MDIO uzerinden bulunamadi (status=%ld). MDC=PC1, MDIO=PA2, ETH_NRST=PE1 kontrol edin\r\n",
            (long)s_phy_init_status);
    netif_set_link_down(netif);
    netif_set_down(netif);
    return;
  }
  g_eth_diag.phy_found = 1U;
  g_eth_diag.phy_addr  = DP83848.DevAddr;

/* USER CODE BEGIN PHY_INIT_DIAG */
  {
    /* PHY adresi 0 strap'lenmişse DP83848 "isolate" modda açılır ve RMII
     * hattını sürmez: isolate/power-down bitlerini temizle, auto-neg'i başlat. */
    uint32_t bcr = 0;
    if (ETH_PHY_IO_ReadReg(DP83848.DevAddr, DP83848_BCR, &bcr) == 0 &&
        (bcr & (DP83848_BCR_ISOLATE | DP83848_BCR_POWER_DOWN)) != 0U)
    {
      App_Log("[ETH] PHY isolate/power-down modunda (BMCR=0x%04lx), temizleniyor\r\n", (unsigned long)bcr);
      bcr &= ~(uint32_t)(DP83848_BCR_ISOLATE | DP83848_BCR_POWER_DOWN);
      bcr |= DP83848_BCR_AUTONEGO_EN | DP83848_BCR_RESTART_AUTONEGO;
      ETH_PHY_IO_WriteReg(DP83848.DevAddr, DP83848_BCR, bcr);
    }
    /* Tüm hızları/dupleksleri ilan et (DP83848 AN0/AN1 strap'leri yalnızca
     * half-duplex ilan ediyor olabilir) ve auto-neg'i yeniden başlat.
     * ANAR 0x04: 100FD|100HD|10FD|10HD + IEEE 802.3 selector = 0x01E1 */
    ETH_PHY_IO_WriteReg(DP83848.DevAddr, 0x04U, 0x01E1U);
    ETH_PHY_IO_WriteReg(DP83848.DevAddr, DP83848_BCR,
                        DP83848_BCR_AUTONEGO_EN | DP83848_BCR_RESTART_AUTONEGO);
    Eth_LogStatus();
  }
  /* RMII'de CRS_DV yalnızca alımı gösterir: half-duplex'te gönderim sırasında
   * taşıyıcı denetimi "no carrier" hatası üretir ve HAL ETH'yi ERROR'a alır.
   * DCRS=1 ile kapat. Aşağıdaki (üretilen) HAL_ETH_GetMACConfig bu biti okur,
   * SetMACConfig de korur. */
  heth.Instance->MACCR |= ETH_MACCR_DCRS;
/* USER CODE END PHY_INIT_DIAG */

  if (hal_eth_init_status == HAL_OK)
  {
    PHYLinkState = DP83848_GetLinkState(&DP83848);

    /* Get link state (auto-neg bitmemişse link'i EthLink task'ı sonra açar) */
    if((PHYLinkState <= DP83848_STATUS_LINK_DOWN) || (PHYLinkState == DP83848_STATUS_AUTONEGO_NOTDONE))
    {
      netif_set_link_down(netif);
      netif_set_down(netif);
    }
    else
    {
      switch (PHYLinkState)
      {
      case DP83848_STATUS_100MBITS_FULLDUPLEX:
        duplex = ETH_FULLDUPLEX_MODE;
        speed = ETH_SPEED_100M;
        break;
      case DP83848_STATUS_100MBITS_HALFDUPLEX:
        duplex = ETH_HALFDUPLEX_MODE;
        speed = ETH_SPEED_100M;
        break;
      case DP83848_STATUS_10MBITS_FULLDUPLEX:
        duplex = ETH_FULLDUPLEX_MODE;
        speed = ETH_SPEED_10M;
        break;
      case DP83848_STATUS_10MBITS_HALFDUPLEX:
        duplex = ETH_HALFDUPLEX_MODE;
        speed = ETH_SPEED_10M;
        break;
      default:
        duplex = ETH_FULLDUPLEX_MODE;
        speed = ETH_SPEED_100M;
        break;
      }

    /* Get MAC Config MAC */
    HAL_ETH_GetMACConfig(&heth, &MACConf);
    MACConf.DuplexMode = duplex;
    MACConf.Speed = speed;
    HAL_ETH_SetMACConfig(&heth, &MACConf);

    HAL_ETH_Start_IT(&heth);
    netif_set_up(netif);
    netif_set_link_up(netif);

/* USER CODE BEGIN PHY_POST_CONFIG */
    heth.Instance->MACCR |= ETH_MACCR_DCRS;   /* her ihtimale karşı (bkz. PHY_INIT_DIAG) */
    Eth_FixRxTail();
    if (PHYLinkState == DP83848_STATUS_AUTONEGO_NOTDONE)
    {
      /* Üretilen kod auto-neg bitmeden link'i 100M/Full varsayıp açar: kapat,
       * EthLink gerçek hız/dupleks ile Eth_Restart yapsın. */
      HAL_ETH_Stop_IT(&heth);
      netif_set_down(netif);
      netif_set_link_down(netif);
    }
    else
    {
      g_eth_diag.link_up = 1U;
    }
    g_eth_diag.speed_100m = (speed == ETH_SPEED_100M) ? 1U : 0U;
    g_eth_diag.full_duplex = (duplex == ETH_FULLDUPLEX_MODE) ? 1U : 0U;

/* USER CODE END PHY_POST_CONFIG */
    }

  }
  else
  {
    /* Kartı kilitlemek yerine (Error_Handler) link'i kapalı bırak; seri
     * logda sebep görünsün, LED çalışmaya devam etsin. */
    netif_set_link_down(netif);
    netif_set_down(netif);
  }
#endif /* LWIP_ARP || LWIP_ETHERNET */

/* USER CODE BEGIN LOW_LEVEL_INIT */

/* USER CODE END LOW_LEVEL_INIT */
}

/**
 * @brief This function should do the actual transmission of the packet. The packet is
 * contained in the pbuf that is passed to the function. This pbuf
 * might be chained.
 *
 * @param netif the lwip network interface structure for this ethernetif
 * @param p the MAC packet to send (e.g. IP packet including MAC addresses and type)
 * @return ERR_OK if the packet could be sent
 *         an err_t value if the packet couldn't be sent
 *
 * @note Returning ERR_MEM here if a DMA queue of your MAC is full can lead to
 *       strange results. You might consider waiting for space in the DMA queue
 *       to become available since the stack doesn't retry to send a packet
 *       dropped because of memory failure (except for the TCP timers).
 */

static err_t low_level_output(struct netif *netif, struct pbuf *p)
{
  uint32_t i = 0U;
  struct pbuf *q = NULL;
  err_t errval = ERR_OK;
  ETH_BufferTypeDef Txbuffer[ETH_TX_DESC_CNT] = {0};

  memset(Txbuffer, 0 , ETH_TX_DESC_CNT*sizeof(ETH_BufferTypeDef));

  for(q = p; q != NULL; q = q->next)
  {
    if(i >= ETH_TX_DESC_CNT)
      return ERR_IF;

    Txbuffer[i].buffer = q->payload;
    Txbuffer[i].len = q->len;

    if(i>0)
    {
      Txbuffer[i-1].next = &Txbuffer[i];
    }

    if(q->next == NULL)
    {
      Txbuffer[i].next = NULL;
    }

    i++;
  }

  TxConfig.Length = p->tot_len;
  TxConfig.TxBuffer = Txbuffer;
  TxConfig.pData = p;

  pbuf_ref(p);

  do
  {
    if(HAL_ETH_Transmit_IT(&heth, &TxConfig) == HAL_OK)
    {
      errval = ERR_OK;
    }
    else
    {

      if(HAL_ETH_GetError(&heth) & HAL_ETH_ERROR_BUSY)
      {
        /* Wait for descriptors to become available */
        osSemaphoreAcquire(TxPktSemaphore, ETHIF_TX_TIMEOUT);
        HAL_ETH_ReleaseTxPacket(&heth);
        errval = ERR_BUF;
      }
      else
      {
        /* Other error */
        pbuf_free(p);
        errval =  ERR_IF;
      }
    }
  }while(errval == ERR_BUF);

  return errval;
}

/**
 * @brief Should allocate a pbuf and transfer the bytes of the incoming
 * packet from the interface into the pbuf.
 *
 * @param netif the lwip network interface structure for this ethernetif
 * @return a pbuf filled with the received packet (including MAC header)
 *         NULL on memory error
   */
static struct pbuf * low_level_input(struct netif *netif)
{
  struct pbuf *p = NULL;

  if(RxAllocStatus == RX_ALLOC_OK)
  {
    HAL_ETH_ReadData(&heth, (void **)&p);
  }

  return p;
}

/**
 * @brief This function should be called when a packet is ready to be read
 * from the interface. It uses the function low_level_input() that
 * should handle the actual reception of bytes from the network
 * interface. Then the type of the received packet is determined and
 * the appropriate input function is called.
 *
 * @param netif the lwip network interface structure for this ethernetif
 */
void ethernetif_input(void* argument)
{
  struct pbuf *p = NULL;
  struct netif *netif = (struct netif *) argument;

  for( ;; )
  {
    if (osSemaphoreAcquire(RxPktSemaphore, TIME_WAITING_FOR_INPUT) == osOK)
    {
      do
      {
        p = low_level_input( netif );
        if (p != NULL)
        {
          if (netif->input( p, netif) != ERR_OK )
          {
            pbuf_free(p);
          }
        }
      } while(p!=NULL);
    }
  }
}

#if !LWIP_ARP
/**
 * This function has to be completed by user in case of ARP OFF.
 *
 * @param netif the lwip network interface structure for this ethernetif
 * @return ERR_OK if ...
 */
static err_t low_level_output_arp_off(struct netif *netif, struct pbuf *q, const ip4_addr_t *ipaddr)
{
  err_t errval;
  errval = ERR_OK;

/* USER CODE BEGIN 5 */

/* USER CODE END 5 */

  return errval;

}
#endif /* LWIP_ARP */

/**
 * @brief Should be called at the beginning of the program to set up the
 * network interface. It calls the function low_level_init() to do the
 * actual setup of the hardware.
 *
 * This function should be passed as a parameter to netif_add().
 *
 * @param netif the lwip network interface structure for this ethernetif
 * @return ERR_OK if the loopif is initialized
 *         ERR_MEM if private data couldn't be allocated
 *         any other err_t on error
 */
err_t ethernetif_init(struct netif *netif)
{
  LWIP_ASSERT("netif != NULL", (netif != NULL));

#if LWIP_NETIF_HOSTNAME
  /* Initialize interface hostname */
  netif->hostname = "lwip";
#endif /* LWIP_NETIF_HOSTNAME */

  /*
   * Initialize the snmp variables and counters inside the struct netif.
   * The last argument should be replaced with your link speed, in units
   * of bits per second.
   */
  // MIB2_INIT_NETIF(netif, snmp_ifType_ethernet_csmacd, LINK_SPEED_OF_YOUR_NETIF_IN_BPS);

  netif->name[0] = IFNAME0;
  netif->name[1] = IFNAME1;
  /* We directly use etharp_output() here to save a function call.
   * You can instead declare your own function an call etharp_output()
   * from it if you have to do some checks before sending (e.g. if link
   * is available...) */

#if LWIP_IPV4
#if LWIP_ARP || LWIP_ETHERNET
#if LWIP_ARP
  netif->output = etharp_output;
#else
  /* The user should write its own code in low_level_output_arp_off function */
  netif->output = low_level_output_arp_off;
#endif /* LWIP_ARP */
#endif /* LWIP_ARP || LWIP_ETHERNET */
#endif /* LWIP_IPV4 */

#if LWIP_IPV6
  netif->output_ip6 = ethip6_output;
#endif /* LWIP_IPV6 */

  netif->linkoutput = low_level_output;

  /* initialize the hardware */
  low_level_init(netif);

  return ERR_OK;
}

/**
  * @brief  Custom Rx pbuf free callback
  * @param  pbuf: pbuf to be freed
  * @retval None
  */
void pbuf_free_custom(struct pbuf *p)
{
  struct pbuf_custom* custom_pbuf = (struct pbuf_custom*)p;
  LWIP_MEMPOOL_FREE(RX_POOL, custom_pbuf);

  /* If the Rx Buffer Pool was exhausted, signal the ethernetif_input task to
   * call HAL_ETH_GetRxDataBuffer to rebuild the Rx descriptors. */

  if (RxAllocStatus == RX_ALLOC_ERROR)
  {
    RxAllocStatus = RX_ALLOC_OK;
    osSemaphoreRelease(RxPktSemaphore);
  }
}

/* USER CODE BEGIN 6 */

/**
* @brief  Returns the current time in milliseconds
*         when LWIP_TIMERS == 1 and NO_SYS == 1
* @param  None
* @retval Current Time value
*/
u32_t sys_now(void)
{
  return HAL_GetTick();
}

/* USER CODE END 6 */

/**
  * @brief  Initializes the ETH MSP.
  * @param  ethHandle: ETH handle
  * @retval None
  */

void HAL_ETH_MspInit(ETH_HandleTypeDef* ethHandle)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  if(ethHandle->Instance==ETH)
  {
  /* USER CODE BEGIN ETH_MspInit 0 */

  /* USER CODE END ETH_MspInit 0 */
    /* Enable Peripheral clock */
    __HAL_RCC_ETH1MAC_CLK_ENABLE();
    __HAL_RCC_ETH1TX_CLK_ENABLE();
    __HAL_RCC_ETH1RX_CLK_ENABLE();

    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    /**ETH GPIO Configuration
    PC1     ------> ETH_MDC
    PA1     ------> ETH_REF_CLK
    PA2     ------> ETH_MDIO
    PA7     ------> ETH_CRS_DV
    PC4     ------> ETH_RXD0
    PC5     ------> ETH_RXD1
    PB11     ------> ETH_TX_EN
    PB12     ------> ETH_TXD0
    PB13     ------> ETH_TXD1
    */
    GPIO_InitStruct.Pin = GPIO_PIN_1|GPIO_PIN_4|GPIO_PIN_5;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF11_ETH;
    HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_7;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF11_ETH;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_13;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF11_ETH;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    /* Peripheral interrupt init */
    HAL_NVIC_SetPriority(ETH_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(ETH_IRQn);
  /* USER CODE BEGIN ETH_MspInit 1 */

  /* USER CODE END ETH_MspInit 1 */
  }
}

void HAL_ETH_MspDeInit(ETH_HandleTypeDef* ethHandle)
{
  if(ethHandle->Instance==ETH)
  {
  /* USER CODE BEGIN ETH_MspDeInit 0 */

  /* USER CODE END ETH_MspDeInit 0 */
    /* Disable Peripheral clock */
    __HAL_RCC_ETH1MAC_CLK_DISABLE();
    __HAL_RCC_ETH1TX_CLK_DISABLE();
    __HAL_RCC_ETH1RX_CLK_DISABLE();

    /**ETH GPIO Configuration
    PC1     ------> ETH_MDC
    PA1     ------> ETH_REF_CLK
    PA2     ------> ETH_MDIO
    PA7     ------> ETH_CRS_DV
    PC4     ------> ETH_RXD0
    PC5     ------> ETH_RXD1
    PB11     ------> ETH_TX_EN
    PB12     ------> ETH_TXD0
    PB13     ------> ETH_TXD1
    */
    HAL_GPIO_DeInit(GPIOC, GPIO_PIN_1|GPIO_PIN_4|GPIO_PIN_5);

    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_7);

    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_13);

    /* Peripheral interrupt Deinit*/
    HAL_NVIC_DisableIRQ(ETH_IRQn);

  /* USER CODE BEGIN ETH_MspDeInit 1 */

  /* USER CODE END ETH_MspDeInit 1 */
  }
}

/*******************************************************************************
                       PHI IO Functions
*******************************************************************************/
/**
  * @brief  Initializes the MDIO interface GPIO and clocks.
  * @param  None
  * @retval 0 if OK, -1 if ERROR
  */
int32_t ETH_PHY_IO_Init(void)
{
  /* We assume that MDIO GPIO configuration is already done
     in the ETH_MspInit() else it should be done here
  */

  /* Configure the MDIO Clock */
  HAL_ETH_SetMDIOClockRange(&heth);

  return 0;
}

/**
  * @brief  De-Initializes the MDIO interface .
  * @param  None
  * @retval 0 if OK, -1 if ERROR
  */
int32_t ETH_PHY_IO_DeInit (void)
{
  return 0;
}

/**
  * @brief  Read a PHY register through the MDIO interface.
  * @param  DevAddr: PHY port address
  * @param  RegAddr: PHY register address
  * @param  pRegVal: pointer to hold the register value
  * @retval 0 if OK -1 if Error
  */
int32_t ETH_PHY_IO_ReadReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t *pRegVal)
{
  bool locked = mdio_lock();
  HAL_StatusTypeDef st = HAL_ETH_ReadPHYRegister(&heth, DevAddr, RegAddr, pRegVal);
  if (locked) xSemaphoreGive(s_mdio_mutex);

  return (st == HAL_OK) ? 0 : -1;
}

/**
  * @brief  Write a value to a PHY register through the MDIO interface.
  * @param  DevAddr: PHY port address
  * @param  RegAddr: PHY register address
  * @param  RegVal: Value to be written
  * @retval 0 if OK -1 if Error
  */
int32_t ETH_PHY_IO_WriteReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t RegVal)
{
  bool locked = mdio_lock();
  HAL_StatusTypeDef st = HAL_ETH_WritePHYRegister(&heth, DevAddr, RegAddr, RegVal);
  if (locked) xSemaphoreGive(s_mdio_mutex);

  return (st == HAL_OK) ? 0 : -1;
}

/**
  * @brief  Get the time in millisecons used for internal PHY driver process.
  * @retval Time value
  */
int32_t ETH_PHY_IO_GetTick(void)
{
  return HAL_GetTick();
}

/**
  * @brief  Check the ETH link state then update ETH driver and netif link accordingly.
  * @param  argument: netif
  * @retval None
  */
void ethernet_link_thread(void* argument)
{
  ETH_MACConfigTypeDef MACConf = {0};
  int32_t PHYLinkState = 0;
  uint32_t linkchanged = 0U, speed = 0U, duplex = 0U;

  struct netif *netif = (struct netif *) argument;
/* USER CODE BEGIN ETH link init */
  /* Sağlamlaştırılmış link döngüsü (USER CODE 8): geri dönmez. Aşağıdaki
   * CubeMX'in ürettiği döngü hiç çalışmaz; kod yeniden üretilse de etkisizdir. */
  Eth_LinkLoop(netif);
/* USER CODE END ETH link init */

  for(;;)
  {
  PHYLinkState = DP83848_GetLinkState(&DP83848);

  if(netif_is_link_up(netif) && (PHYLinkState <= DP83848_STATUS_LINK_DOWN))
  {
    HAL_ETH_Stop_IT(&heth);
    netif_set_down(netif);
    netif_set_link_down(netif);
  }
  else if(!netif_is_link_up(netif) && (PHYLinkState > DP83848_STATUS_LINK_DOWN))
  {
    switch (PHYLinkState)
    {
    case DP83848_STATUS_100MBITS_FULLDUPLEX:
      duplex = ETH_FULLDUPLEX_MODE;
      speed = ETH_SPEED_100M;
      linkchanged = 1;
      break;
    case DP83848_STATUS_100MBITS_HALFDUPLEX:
      duplex = ETH_HALFDUPLEX_MODE;
      speed = ETH_SPEED_100M;
      linkchanged = 1;
      break;
    case DP83848_STATUS_10MBITS_FULLDUPLEX:
      duplex = ETH_FULLDUPLEX_MODE;
      speed = ETH_SPEED_10M;
      linkchanged = 1;
      break;
    case DP83848_STATUS_10MBITS_HALFDUPLEX:
      duplex = ETH_HALFDUPLEX_MODE;
      speed = ETH_SPEED_10M;
      linkchanged = 1;
      break;
    default:
      break;
    }

    if(linkchanged)
    {
      /* Get MAC Config MAC */
      HAL_ETH_GetMACConfig(&heth, &MACConf);
      MACConf.DuplexMode = duplex;
      MACConf.Speed = speed;
      HAL_ETH_SetMACConfig(&heth, &MACConf);
      HAL_ETH_Start_IT(&heth);
      netif_set_up(netif);
      netif_set_link_up(netif);
    }
  }

/* USER CODE BEGIN ETH link Thread core code for User BSP */

/* USER CODE END ETH link Thread core code for User BSP */

    osDelay(100);
  }
}

void HAL_ETH_RxAllocateCallback(uint8_t **buff)
{
/* USER CODE BEGIN HAL ETH RxAllocateCallback */
  /* DMA tamponları sürücüye aittir (s_rx_seg); lwIP'ye hiç verilmez. */
  *buff = Eth_RxSegAlloc();
  if (*buff == NULL)
  {
    RxAllocStatus = RX_ALLOC_ERROR;
  }
/* USER CODE END HAL ETH RxAllocateCallback */
}

void HAL_ETH_RxLinkCallback(void **pStart, void **pEnd, uint8_t *buff, uint16_t Length)
{
/* USER CODE BEGIN HAL ETH RxLinkCallback */
  rx_seg_t **ppStart = (rx_seg_t **)pStart;
  rx_seg_t **ppEnd   = (rx_seg_t **)pEnd;
  rx_seg_t *seg;

  if (buff == NULL)
  {
    g_eth_diag.rx_null_buf++;   /* tamponsuz descriptor: yok say */
    return;
  }

  seg = (rx_seg_t *)buff;       /* data[] yapının ilk alanı */
  seg->next = NULL;
  seg->len  = Length;
  if (*ppStart == NULL)
  {
    *ppStart = seg;
  }
  else
  {
    (*ppEnd)->next = seg;
  }
  *ppEnd = seg;
/* USER CODE END HAL ETH RxLinkCallback */
}

void HAL_ETH_TxFreeCallback(uint32_t * buff)
{
/* USER CODE BEGIN HAL ETH TxFreeCallback */

  pbuf_free((struct pbuf *)buff);

/* USER CODE END HAL ETH TxFreeCallback */
}

/* USER CODE BEGIN 8 */

/* Gelen çerçeve bu karta gönderilmiş bir ping (ICMP echo request) mi?
 * Ethernet(14) + IPv4 + ICMP tip 8, hedef IP = kartın IP'si. */
static bool Eth_IsPingRequest(const struct pbuf *p, const struct netif *netif)
{
  const uint8_t *b = (const uint8_t *)p->payload;
  uint32_t ihl;

  if (p->len < 14U + 20U + 8U) return false;
  if (b[12] != 0x08U || b[13] != 0x00U) return false;      /* EtherType IPv4 */
  if ((b[14] >> 4) != 4U) return false;                     /* IP sürüm 4 */
  ihl = (uint32_t)(b[14] & 0x0FU) * 4U;
  if (ihl < 20U || p->len < 14U + ihl + 8U) return false;
  if (b[23] != 1U) return false;                            /* protokol ICMP */
  if (memcmp(&b[30], netif_ip4_addr(netif), 4U) != 0) return false;
  return b[14U + ihl] == 8U;                                /* echo request */
}

volatile uint32_t g_ping_last_tick;   /* son ping'in geldiği an (FreeRTOS tick) */
volatile uint32_t g_ping_count;       /* gelen ping sayısı */

static uint8_t *Eth_RxSegAlloc(void)
{
  for (uint32_t i = 0U; i < ETH_RX_SEG_CNT; i++)
  {
    if (s_rx_seg[i].used == 0U)
    {
      s_rx_seg[i].used = 1U;
      s_rx_seg[i].next = NULL;
      s_rx_seg[i].len  = 0U;
      return s_rx_seg[i].data;
    }
  }
  return NULL;
}

static void Eth_RxSegFreeChain(rx_seg_t *seg)
{
  while (seg != NULL)
  {
    rx_seg_t *n = seg->next;
    seg->next = NULL;
    seg->used = 0U;
    seg = n;
  }
}

/* RX tail pointer: son doldurulan descriptor (ST'nin güncel HAL'indeki düzeltme).
 * HAL sürücüsü CubeMX tarafından eski sürümle değiştirilse de doğru değer yazılır;
 * her yazım ayrıca askıya alınmış (RBU) alım DMA'sını yeniden başlatır. */
static void Eth_FixRxTail(void)
{
  uint32_t idx = (ETH_RX_DESC_CNT + heth.RxDescList.RxBuildDescIdx - 1U) % ETH_RX_DESC_CNT;
  if (heth.gState != HAL_ETH_STATE_STARTED)
  {
    return;
  }
  __DSB();
  heth.Instance->DMACRDTPR = (uint32_t)&DMARxDscrTab[idx];
}

/* Gönderim: üretilen low_level_output'un sağlamlaştırılmış hali.
 *  - ErrorCode birikimlidir: eski bir BUSY biti gerçek bir hatayı (ör. ETH
 *    durdurulmuşken) "BUSY" sanıp sonsuza kadar beklemeye yol açar -> her
 *    denemeden önce temizlenir.
 *  - TX descriptor'ları boşalmazsa sonsuza kadar beklenmez: 3 denemeden sonra
 *    paket atılır, tcpip thread'i (ARP/ping) kilitlenmez. */
static err_t Eth_LinkOutput(struct netif *netif, struct pbuf *p)
{
  uint32_t i = 0U;
  struct pbuf *q = NULL;
  err_t errval = ERR_OK;
  ETH_BufferTypeDef Txbuffer[ETH_TX_DESC_CNT];
  uint32_t busy_tries = 0U;

  (void)netif;
  memset(Txbuffer, 0, sizeof(Txbuffer));

  for (q = p; q != NULL; q = q->next)
  {
    if (i >= ETH_TX_DESC_CNT)
    {
      return ERR_IF;
    }
    Txbuffer[i].buffer = q->payload;
    Txbuffer[i].len = q->len;
    if (i > 0U)
    {
      Txbuffer[i - 1U].next = &Txbuffer[i];
    }
    if (q->next == NULL)
    {
      Txbuffer[i].next = NULL;
    }
    i++;
  }

  TxConfig.Length = p->tot_len;
  TxConfig.TxBuffer = Txbuffer;
  TxConfig.pData = p;

  pbuf_ref(p);

  /* Gönderimi tamamlanmış paketleri her seferinde geri ver (yalnızca BUSY'de
   * değil): descriptor'lar dolmaz, BUSY/bekleme yolu neredeyse hiç çalışmaz. */
  (void)HAL_ETH_ReleaseTxPacket(&heth);

  do
  {
    heth.ErrorCode = HAL_ETH_ERROR_NONE;
    if (HAL_ETH_Transmit_IT(&heth, &TxConfig) == HAL_OK)
    {
      errval = ERR_OK;
      g_eth_diag.tx_pkts++;
    }
    else if ((HAL_ETH_GetError(&heth) & HAL_ETH_ERROR_BUSY) != 0U)
    {
      g_eth_diag.tx_busy_cnt++;
      g_eth_diag.tx_waiting = 1U;
      osSemaphoreAcquire(TxPktSemaphore, ETHIF_TX_TIMEOUT);
      g_eth_diag.tx_waiting = 0U;
      HAL_ETH_ReleaseTxPacket(&heth);
      errval = ERR_BUF;
      if (++busy_tries >= 3U)
      {
        pbuf_free(p);
        errval = ERR_IF;
        g_eth_diag.tx_drop++;
      }
    }
    else
    {
      pbuf_free(p);
      errval = ERR_IF;
      g_eth_diag.tx_err++;
    }
  } while (errval == ERR_BUF);

  return errval;
}

/* Alım thread'i: üretilen ethernetif_input + ping algılayınca PE4 HIGH. */
static void Eth_InputThread(void *argument)
{
  struct pbuf *p = NULL;
  struct netif *netif = (struct netif *)argument;

  for (;;)
  {
    if (osSemaphoreAcquire(RxPktSemaphore, TIME_WAITING_FOR_INPUT) == osOK)
    {
      for (;;)
      {
        rx_seg_t *seg = NULL;
        HAL_StatusTypeDef st = HAL_ERROR;

        xSemaphoreTake(s_rx_mutex, portMAX_DELAY);
        if (RxAllocStatus != RX_ALLOC_OK)
        {
          RxAllocStatus = RX_ALLOC_OK;   /* tamponlar hemen geri verildiği için tekrar dene */
        }
        st = HAL_ETH_ReadData(&heth, (void **)&seg);
        Eth_FixRxTail();
        p = NULL;
        if ((st == HAL_OK) && (seg != NULL))
        {
          uint32_t total = 0U;
          for (rx_seg_t *s2 = seg; s2 != NULL; s2 = s2->next) total += s2->len;
          if ((total > 0U) && (total <= 0xFFFFU))
          {
            p = pbuf_alloc(PBUF_RAW, (u16_t)total, PBUF_POOL);
            if (p == NULL) p = pbuf_alloc(PBUF_RAW, (u16_t)total, PBUF_RAM);
            if (p != NULL)
            {
              uint32_t off = 0U;
              for (rx_seg_t *s2 = seg; s2 != NULL; s2 = s2->next)
              {
                (void)pbuf_take_at(p, s2->data, (u16_t)s2->len, (u16_t)off);
                off += s2->len;
              }
            }
          }
          Eth_RxSegFreeChain(seg);       /* DMA tamponu hemen sürücüye geri */
          if (p == NULL) g_eth_diag.rx_drop++;
        }
        xSemaphoreGive(s_rx_mutex);

        if (st != HAL_OK)
        {
          break;                         /* hazır çerçeve kalmadı */
        }
        if (p != NULL)
        {
          g_eth_diag.rx_pkts++;
          if (Eth_IsPingRequest(p, netif))
          {
            g_ping_last_tick = xTaskGetTickCount();
            g_ping_count++;
#if PING_OUT_ENABLE
            PING_OUT_GPIO_Port->BSRR = PING_OUT_Pin;   /* PE4 HIGH */
#endif
          }
          if (netif->input(p, netif) != ERR_OK)
          {
            pbuf_free(p);
          }
        }
      }
    }
  }
}

/* Kablo çıkarılıp takılınca ETH'yi temiz başlat.
 * HAL_ETH_Stop_IT/Start_IT TX descriptor kayıtlarını (PacketAddress,
 * BuffersInUse) ve RX descriptor'larındaki tamponları sıfırlamaz: yeniden
 * başlatınca DMA ile HAL'in descriptor sırası kayar, birkaç paketten sonra
 * gönderim/alım durur. Burada bekleyen her şey serbest bırakılır ve MAC/DMA
 * HAL_ETH_Init ile (yazılım reset dahil) baştan kurulur.
 * TCPIP core kilidi tutulurken çağrılmalı (low_level_output aynı anda çalışmasın). */
static void Eth_RestartLocked(uint32_t speed, uint32_t duplex);

/* Yeniden kurulum sırasında: EthIf thread'i RX listesine dokunamaz (s_rx_mutex),
 * ETH kesmesi de kapalıdır (yarım kurulmuş durumda gState/DMA'ya dokunmasın). */
static void Eth_Restart(uint32_t speed, uint32_t duplex)
{
  xSemaphoreTake(s_rx_mutex, portMAX_DELAY);
  HAL_NVIC_DisableIRQ(ETH_IRQn);
  __DSB();
  __ISB();
  Eth_RestartLocked(speed, duplex);
  HAL_NVIC_EnableIRQ(ETH_IRQn);
  xSemaphoreGive(s_rx_mutex);
}

static void Eth_RestartLocked(uint32_t speed, uint32_t duplex)
{
  ETH_MACConfigTypeDef MACConf = {0};

  if (heth.gState == HAL_ETH_STATE_STARTED)
  {
    HAL_ETH_Stop_IT(&heth);
  }

  /* Gönderilmeyi bekleyen TX paketlerini lwIP'ye geri ver */
  for (uint32_t i = 0U; i < ETH_TX_DESC_CNT; i++)
  {
    if (heth.TxDescList.PacketAddress[i] != NULL)
    {
      HAL_ETH_TxFreeCallback(heth.TxDescList.PacketAddress[i]);
      heth.TxDescList.PacketAddress[i] = NULL;
    }
  }
  memset(&heth.TxDescList, 0, sizeof(heth.TxDescList));

  /* RX: ETH durdu, EthIf kilitli (s_rx_mutex): tüm DMA tamponları boşta */
  for (uint32_t i = 0U; i < ETH_RX_DESC_CNT; i++)
  {
    DMARxDscrTab[i].BackupAddr0 = 0U;
  }
  for (uint32_t i = 0U; i < ETH_RX_SEG_CNT; i++)
  {
    s_rx_seg[i].used = 0U;
  }
  heth.RxDescList.pRxStart = NULL;
  heth.RxDescList.pRxEnd = NULL;
  heth.RxDescList.RxDescCnt = 0U;
  heth.RxDescList.RxDataLength = 0U;
  RxAllocStatus = RX_ALLOC_OK;

  /* MAC/DMA yazılım reset + descriptor listeleri (gState READY: MspInit tekrar çağrılmaz) */
  {
    HAL_StatusTypeDef st = HAL_ERROR;
    for (uint32_t tries = 0U; (tries < 3U) && (st != HAL_OK); tries++)
    {
      heth.gState = HAL_ETH_STATE_READY;
      st = HAL_ETH_Init(&heth);
    }
    if (st != HAL_OK)
    {
      g_eth_diag.mac_init_ok = 0U;
      g_eth_diag.restart_fail++;
      heth.gState = HAL_ETH_STATE_READY;   /* ERROR'da bırakma: kesme "kurtarması" başlatmasın */
      return;
    }
  }

  HAL_ETH_GetMACConfig(&heth, &MACConf);
  MACConf.DuplexMode = duplex;
  MACConf.Speed = speed;
  MACConf.CarrierSenseDuringTransmit = ENABLE;   /* DCRS=1, bkz. PHY_INIT_DIAG */
  HAL_ETH_SetMACConfig(&heth, &MACConf);
  HAL_ETH_Start_IT(&heth);
  Eth_FixRxTail();
  g_eth_diag.restarts++;
}

/* Link takibi: üretilen ethernet_link_thread döngüsünün sağlamlaştırılmış hali.
 *  - MDIO okuma hatası link'i düşürmez (eskiden ETH gereksiz yere durup
 *    yeniden başlıyordu).
 *  - Kablo takılınca ETH temiz şekilde yeniden kurulur (Eth_Restart).
 *  - Tüm netif/ETH işlemleri TCPIP core kilidi altında. */
#define ETH_RX_STALL_MS   10000U   /* bu süre hiç paket alınmazsa ETH yeniden kurulur */

static void Eth_LinkLoop(struct netif *netif)
{
  int32_t PHYLinkState;
  uint32_t speed = 0U, duplex = 0U, linkchanged;
  uint32_t loop_cnt = 0U, last_rx = 0U, idle_ms = 0U, ucast_at_last_rx = 0U;

  for (;;)
  {
    /* Saniyede bir PHY durumunu oku (MDIO yalnızca bu thread'den) */
    if ((++loop_cnt % 10U) == 0U)
    {
      uint32_t v = 0U, a = DP83848.DevAddr;
      (void)ETH_PHY_IO_ReadReg(a, 0x01U, &v);   /* link biti latch'li: 2. okuma güncel */
      if (ETH_PHY_IO_ReadReg(a, 0x01U, &v) == 0) g_eth_diag.bmsr = v;
      if (ETH_PHY_IO_ReadReg(a, 0x00U, &v) == 0) g_eth_diag.bmcr = v;
      if (ETH_PHY_IO_ReadReg(a, 0x10U, &v) == 0) g_eth_diag.physts = v;
      if (ETH_PHY_IO_ReadReg(a, 0x17U, &v) == 0) g_eth_diag.rbr = v;
      if (ETH_PHY_IO_ReadReg(a, 0x14U, &v) == 0) g_eth_diag.phy_fcscr = v;
      if (ETH_PHY_IO_ReadReg(a, 0x15U, &v) == 0) g_eth_diag.phy_recr = v;
    }

    /* Alım durması: link açık ama ETH_RX_STALL_MS boyunca hiç paket yok.
     * Durma anının MAC/MTL/DMA kaydını al, sonra ETH'yi temiz kur (kablo
     * çıkar-tak ile aynı yol). */
    if (netif_is_link_up(netif))
    {
      if (g_eth_diag.rx_pkts != last_rx)
      {
        last_rx = g_eth_diag.rx_pkts;
        idle_ms = 0U;
        ucast_at_last_rx = heth.Instance->MMCRUPGR;
      }
      else if ((idle_ms += 100U) >= ETH_RX_STALL_MS)
      {
        uint32_t rxo = 0U;
        for (uint32_t i = 0U; i < ETH_RX_DESC_CNT; i++)
        {
          if ((DMARxDscrTab[i].DESC3 & ETH_DMARXNDESCRF_OWN) != 0U) rxo |= (1UL << i);
        }
        g_eth_diag.stall_dmadsr  = heth.Instance->DMADSR;
        g_eth_diag.stall_dmacsr  = heth.Instance->DMACSR;
        g_eth_diag.stall_macdr   = heth.Instance->MACDR;
        g_eth_diag.stall_mtlrqdr = heth.Instance->MTLRQDR;
        g_eth_diag.stall_ucast   = heth.Instance->MMCRUPGR - ucast_at_last_rx;
        g_eth_diag.stall_rx_own  = rxo;
        g_eth_diag.stall_restarts++;
        LOCK_TCPIP_CORE();
        Eth_Restart(g_eth_diag.speed_100m ? ETH_SPEED_100M : ETH_SPEED_10M,
                    g_eth_diag.full_duplex ? ETH_FULLDUPLEX_MODE : ETH_HALFDUPLEX_MODE);
        UNLOCK_TCPIP_CORE();
        idle_ms = 0U;
        ucast_at_last_rx = heth.Instance->MMCRUPGR;
      }
    }
    else
    {
      idle_ms = 0U;
    }

    PHYLinkState = DP83848_GetLinkState(&DP83848);
    linkchanged = 0U;

    if (PHYLinkState < 0)
    {
      g_eth_diag.link_read_err++;
    }
    else if (netif_is_link_up(netif) && (PHYLinkState == DP83848_STATUS_LINK_DOWN))
    {
      g_eth_diag.link_up = 0U;
      g_eth_diag.link_changes++;
      LOCK_TCPIP_CORE();
      netif_set_down(netif);
      netif_set_link_down(netif);
      HAL_ETH_Stop_IT(&heth);
      UNLOCK_TCPIP_CORE();
    }
    else if (!netif_is_link_up(netif) && (PHYLinkState > DP83848_STATUS_LINK_DOWN))
    {
      switch (PHYLinkState)
      {
      case DP83848_STATUS_100MBITS_FULLDUPLEX:
        duplex = ETH_FULLDUPLEX_MODE; speed = ETH_SPEED_100M; linkchanged = 1U; break;
      case DP83848_STATUS_100MBITS_HALFDUPLEX:
        duplex = ETH_HALFDUPLEX_MODE; speed = ETH_SPEED_100M; linkchanged = 1U; break;
      case DP83848_STATUS_10MBITS_FULLDUPLEX:
        duplex = ETH_FULLDUPLEX_MODE; speed = ETH_SPEED_10M;  linkchanged = 1U; break;
      case DP83848_STATUS_10MBITS_HALFDUPLEX:
        duplex = ETH_HALFDUPLEX_MODE; speed = ETH_SPEED_10M;  linkchanged = 1U; break;
      default:
        break;
      }

      if (linkchanged != 0U)
      {
        g_eth_diag.link_up = 1U;
        g_eth_diag.link_changes++;
        g_eth_diag.speed_100m = (speed == ETH_SPEED_100M) ? 1U : 0U;
        g_eth_diag.full_duplex = (duplex == ETH_FULLDUPLEX_MODE) ? 1U : 0U;
        App_Log("[ETH] Link UP: %s %s\r\n", (speed == ETH_SPEED_100M) ? "100M" : "10M",
                (duplex == ETH_FULLDUPLEX_MODE) ? "Full" : "Half");
        LOCK_TCPIP_CORE();
        Eth_Restart(speed, duplex);
        netif_set_up(netif);
        netif_set_link_up(netif);
        UNLOCK_TCPIP_CORE();
      }
    }

    osDelay(100);
  }
}


/**
  * @brief  Ethernet/PHY durumunu seri loga yazar (teşhis için).
  *         DP83848 register'ları: BMCR(0x00) BMSR(0x01) PHYID(0x02/0x03)
  *         PHYSTS(0x10) RBR(0x17, bit5 = RMII modu) PHYCR(0x19, bit4:0 = adres)
  */
void Eth_DiagSnapshot(void)
{
  uint32_t txo = 0U, rxo = 0U;
  if ((heth.Instance == NULL) || (g_eth_diag.mac_init_ok == 0U))
  {
    return;   /* ETH henüz kurulmadı: register'lara dokunma */
  }
  for (uint32_t i = 0U; i < ETH_TX_DESC_CNT; i++)
  {
    if ((DMATxDscrTab[i].DESC3 & ETH_DMATXNDESCRF_OWN) != 0U) txo |= (1UL << i);
  }
  for (uint32_t i = 0U; i < ETH_RX_DESC_CNT; i++)
  {
    if ((DMARxDscrTab[i].DESC3 & ETH_DMARXNDESCRF_OWN) != 0U) rxo |= (1UL << i);
  }
  g_eth_diag.gstate       = heth.gState;
  g_eth_diag.err_code     = heth.ErrorCode;
  g_eth_diag.dmacsr       = heth.Instance->DMACSR;
  g_eth_diag.dmadsr       = heth.Instance->DMADSR;
  g_eth_diag.tx_in_use    = heth.TxDescList.BuffersInUse;
  g_eth_diag.tx_cur       = heth.TxDescList.CurTxDesc;
  g_eth_diag.tx_rel       = heth.TxDescList.releaseIndex;
  g_eth_diag.tx_own_mask  = txo;
  g_eth_diag.rx_own_mask  = rxo;
  g_eth_diag.rx_build_cnt = heth.RxDescList.RxBuildDescCnt;
  g_eth_diag.rx_alloc_err = RxAllocStatus;
  g_eth_diag.maccr        = heth.Instance->MACCR;
  g_eth_diag.macpfr       = heth.Instance->MACPFR;
  g_eth_diag.macdr        = heth.Instance->MACDR;
  g_eth_diag.mtlrqdr      = heth.Instance->MTLRQDR;
  g_eth_diag.rx_desc_cur  = heth.Instance->DMACCARDR;
  g_eth_diag.rx_desc_tail = heth.Instance->DMACRDTPR;
  g_eth_diag.mtl_rx_miss  = heth.Instance->MTLRQMPOCR;
  g_eth_diag.dma_rx_miss  = heth.Instance->DMACMFCR;
  g_eth_diag.mmc_rx_ucast = heth.Instance->MMCRUPGR;
  g_eth_diag.mmc_rx_crc   = heth.Instance->MMCRCRCEPR;
  g_eth_diag.mmc_rx_align = heth.Instance->MMCRAEPR;
}

void Eth_LogStatus(void)
{
  uint32_t v = 0;
  uint32_t a = DP83848.DevAddr;

  if (s_phy_init_status == DP83848_STATUS_OK)
  {
    if (ETH_PHY_IO_ReadReg(a, 0x00U, &v) == 0) g_eth_diag.bmcr = v;
    ETH_PHY_IO_ReadReg(a, 0x01U, &v);   /* link biti latch'li: 2. okuma güncel */
    if (ETH_PHY_IO_ReadReg(a, 0x01U, &v) == 0) g_eth_diag.bmsr = v;
    if (ETH_PHY_IO_ReadReg(a, 0x02U, &v) == 0) g_eth_diag.phy_id1 = v;
    if (ETH_PHY_IO_ReadReg(a, 0x03U, &v) == 0) g_eth_diag.phy_id2 = v;
    if (ETH_PHY_IO_ReadReg(a, 0x10U, &v) == 0) g_eth_diag.physts = v;
    if (ETH_PHY_IO_ReadReg(a, 0x17U, &v) == 0) g_eth_diag.rbr = v;
    if (ETH_PHY_IO_ReadReg(a, 0x19U, &v) == 0) g_eth_diag.phycr = v;
  }

  App_Log("[ETH] MAC=%s PHY=%s adr=%lu link=%s rx=%lu tx=%lu txerr=%lu\r\n",
          g_eth_diag.mac_init_ok ? "OK" : "HATA", g_eth_diag.phy_found ? "OK" : "YOK",
          (unsigned long)g_eth_diag.phy_addr, g_eth_diag.link_up ? "UP" : "DOWN",
          (unsigned long)g_eth_diag.rx_pkts, (unsigned long)g_eth_diag.tx_pkts,
          (unsigned long)g_eth_diag.tx_err);
  if (g_eth_diag.phy_found)
  {
    App_Log("[ETH] PHYID=%04lx:%04lx BMCR=%04lx BMSR=%04lx PHYSTS=%04lx RBR=%04lx PHYCR=%04lx\r\n",
            (unsigned long)g_eth_diag.phy_id1, (unsigned long)g_eth_diag.phy_id2,
            (unsigned long)g_eth_diag.bmcr, (unsigned long)g_eth_diag.bmsr,
            (unsigned long)g_eth_diag.physts, (unsigned long)g_eth_diag.rbr,
            (unsigned long)g_eth_diag.phycr);
  }
}

/* USER CODE END 8 */
