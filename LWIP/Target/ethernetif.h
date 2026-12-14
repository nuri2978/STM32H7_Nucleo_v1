/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : ethernetif.h
  * @brief          : Ethernet interface header file.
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

#ifndef __ETHERNETIF_H__
#define __ETHERNETIF_H__

#include "lwip/err.h"
#include "lwip/netif.h"
#include "cmsis_os.h"

/* Within 'USER CODE' section, code will be kept by default at each generation */
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/* Exported functions ------------------------------------------------------- */
err_t ethernetif_init(struct netif *netif);

void ethernetif_input(void* argument);
void ethernet_link_thread(void* argument );

void Error_Handler(void);
u32_t sys_jiffies(void);
u32_t sys_now(void);

/* USER CODE BEGIN 1 */
/** Ethernet teşhis bilgisi. UART olmadan da CubeIDE debug oturumunda
 *  Window > Show View > Live Expressions'a "g_eth_diag" yazarak izlenebilir. */
typedef struct
{
  uint32_t mac_init_ok;   /* 1: HAL_ETH_Init başarılı (0 ise PA1'e 50 MHz REF_CLK gelmiyor olabilir) */
  uint32_t refclk_toggles;/* PA1 (REF_CLK) giriş olarak okunurken görülen seviye değişimi (0 = saat yok) */
  uint32_t refclk_level;  /* saat yoksa PA1'in sabit seviyesi (0/1) */
  uint32_t mac_err_cnt;   /* HAL'in ETH'yi ERROR durumuna aldığı ve kurtarılan olay sayısı */
  uint32_t last_err_code; /* son heth.ErrorCode (2=MAC, 4=DMA, 8=BUSY) */
  uint32_t phy_found;     /* 1: DP83848 MDIO üzerinden bulundu */
  uint32_t phy_addr;      /* bulunan PHY adresi */
  uint32_t link_up;       /* 1: PHY link var ve MAC başlatıldı */
  uint32_t speed_100m;    /* 1: 100 Mbit, 0: 10 Mbit */
  uint32_t full_duplex;   /* 1: full duplex */
  uint32_t rx_pkts;       /* alınan Ethernet paketleri */
  uint32_t tx_pkts;       /* gönderilen Ethernet paketleri */
  uint32_t tx_err;        /* gönderim hataları */
  uint32_t phy_id1, phy_id2;               /* DP83848: 0x2000 / 0x5C9x */
  uint32_t bmcr, bmsr, physts, rbr, phycr; /* son okunan PHY register'ları */

  /* --- Heartbeat'in her 100 ms'de güncellediği anlık durum --- */
  uint32_t gstate;        /* heth.gState: 0x23 STARTED, 0x10 READY, 0xE0 ERROR */
  uint32_t err_code;      /* heth.ErrorCode */
  uint32_t dmacsr;        /* ETH->DMACSR (DMA kanal durum bitleri) */
  uint32_t dmadsr;        /* ETH->DMADSR (TX/RX DMA süreç durumu) */
  uint32_t tx_in_use;     /* HAL'in serbest bırakılmamış TX descriptor sayısı */
  uint32_t tx_cur;        /* sıradaki TX descriptor */
  uint32_t tx_rel;        /* sıradaki serbest bırakılacak TX descriptor */
  uint32_t tx_own_mask;   /* DMA'ya ait (gönderilmeyi bekleyen) TX descriptor'ları, bit/desc */
  uint32_t rx_own_mask;   /* DMA'ya ait (boş, paket bekleyen) RX descriptor'ları, bit/desc */
  uint32_t rx_build_cnt;  /* yeniden doldurulmayı bekleyen RX descriptor sayısı */
  uint32_t rx_alloc_err;  /* 1: RX tampon havuzu tükenmiş */
  uint32_t tx_busy_cnt;   /* TX descriptor'ları dolu bulunup beklenen olay sayısı */
  uint32_t tx_drop;       /* descriptor boşalmadığı için atılan paket sayısı */
  uint32_t tx_waiting;    /* 1: tcpip thread şu an TX descriptor bekliyor */
  uint32_t link_changes;  /* link UP/DOWN geçiş sayısı */
  uint32_t link_read_err; /* PHY okuma hatası sayısı (link düşürülmez) */
  uint32_t restarts;      /* kablo takılınca ETH'nin temiz yeniden başlatılma sayısı */
  uint32_t restart_fail;  /* yeniden başlatmada HAL_ETH_Init hatası */
  uint32_t rx_null_buf;   /* tamponsuz RX descriptor okundu (yok sayıldı) */
  uint32_t rx_drop;       /* lwIP pbuf'u ayrılamadığı için atılan çerçeve */

  /* --- MAC/MTL/DMA alım yolu (paket nerede kayboluyor?) --- */
  uint32_t maccr;         /* bit0 RE, bit1 TE, bit13 DM(full duplex), bit14 FES(100M) */
  uint32_t macpfr;        /* adres filtresi */
  uint32_t macdr;         /* MAC debug: bit0 RPESTS (alım motoru aktif) */
  uint32_t mtlrqdr;       /* MTL RX kuyruğu: bit16-29 kuyruktaki paket sayısı */
  uint32_t rx_desc_cur;   /* DMA'nın şu anki RX descriptor adresi */
  uint32_t rx_desc_tail;  /* RX tail pointer */
  uint32_t mtl_rx_miss;   /* MTL kuyruğu taştığı için atılan paket */
  uint32_t dma_rx_miss;   /* DMA'nın kaçırdığı paket */
  uint32_t mmc_rx_ucast;  /* MAC'in sağlam aldığı unicast paket sayısı */
  uint32_t mmc_rx_crc;    /* CRC hatalı paket (RMII saat/hat sorunu) */
  uint32_t mmc_rx_align;  /* hizalama hatalı paket */
  uint32_t phy_recr;      /* DP83848 RECR(0x15): PHY alım hatası sayacı */
  uint32_t phy_fcscr;     /* DP83848 FCSCR(0x14): sahte taşıyıcı sayacı */

  /* --- Alım durması: 5 sn paket gelmezse kayıt alınır ve ETH yeniden kurulur --- */
  uint32_t stall_restarts; /* bu yolla yapılan yeniden başlatma sayısı */
  uint32_t stall_dmadsr;   /* durma anındaki DMADSR */
  uint32_t stall_dmacsr;   /* durma anındaki DMACSR */
  uint32_t stall_macdr;    /* durma anındaki MACDR */
  uint32_t stall_mtlrqdr;  /* durma anındaki MTLRQDR */
  uint32_t stall_ucast;    /* durma süresince MAC'in yine de aldığı unicast paket */
  uint32_t stall_rx_own;   /* durma anındaki rx_own_mask */
} eth_diag_t;

/** Ping göstergesi (PE4): son ping anı ve sayısı */
extern volatile uint32_t g_ping_last_tick;
extern volatile uint32_t g_ping_count;

/** Ethernet durumunu g_eth_diag'a kopyalar (MDIO kullanmaz, hızlı). */
void Eth_DiagSnapshot(void);

extern volatile eth_diag_t g_eth_diag;

/** PHY register'larını g_eth_diag'a okur ve seri loga yazar (UART bağlıysa). */
void Eth_LogStatus(void);
/* USER CODE END 1 */
#endif
