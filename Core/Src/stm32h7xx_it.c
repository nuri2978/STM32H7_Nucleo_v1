/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    stm32h7xx_it.c
  * @brief   Interrupt Service Routines.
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
#include "stm32h7xx_it.h"
#include "FreeRTOS.h"
#include "task.h"
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "ethernetif.h"
/* USER CODE END Includes */

/* External variables --------------------------------------------------------*/
extern ETH_HandleTypeDef heth;
extern TIM_HandleTypeDef htim6;

/* USER CODE BEGIN EV */

volatile fault_info_t g_fault;
volatile uint32_t g_boot_stage;
volatile uint32_t g_heartbeat_cnt;
volatile hang_info_t g_hang;
volatile uint32_t g_eth_irq_cnt;

/* TIM6 öncelik 0'da çalışır: FreeRTOS kritik bölgeleri ve ETH kesmesi (5)
 * onu durduramaz. Heartbeat task'ı 3 sn sayaç artırmazsa sistemi "kilitli"
 * sayar ve LED'i kendisi sürer:
 *   N kısa flaş + 1.5 sn sönük  (N=1 kesme fırtınası, 2 task kilidi, 3 açılış bitmedi) */
void Hang_Check(void)
{
  static uint32_t last_cnt, stall_ms, ms, sec_ms, irq_last;

  ms++;
  if (++sec_ms >= 1000U)
  {
    sec_ms = 0U;
    g_hang.eth_irq_per_s = g_eth_irq_cnt - irq_last;
    irq_last = g_eth_irq_cnt;
  }

  if (g_hang.hung == 0U)
  {
    if (g_heartbeat_cnt != last_cnt)
    {
      last_cnt = g_heartbeat_cnt;
      stall_ms = 0U;
      return;
    }
    if (++stall_ms < 3000U)
    {
      return;
    }
    /* --- kilitlenme yakalandı: durumu kaydet --- */
    g_hang.boot_stage = g_boot_stage;
    g_hang.active_irq = -1;
    for (int32_t n = 0; n < 160; n++)
    {
      if ((n != (int32_t)TIM6_DAC_IRQn) && (NVIC_GetActive((IRQn_Type)n) != 0U))
      {
        g_hang.active_irq = n;
        break;
      }
    }
    if (g_boot_stage < 40U && g_heartbeat_cnt == 0U)
    {
      g_hang.kind = 3U;
    }
    else if (g_hang.active_irq >= 0 || (SCB->ICSR & SCB_ICSR_RETTOBASE_Msk) == 0U)
    {
      g_hang.kind = 1U;
    }
    else
    {
      g_hang.kind = 2U;
    }
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
      const char *t = pcTaskGetName(NULL);
      for (uint32_t i = 0U; i < sizeof(g_hang.task) - 1U && t[i] != '\0'; i++)
      {
        g_hang.task[i] = t[i];
      }
    }
    g_hang.hung = 1U;
    ms = 0U;
  }

  /* LED deseni: kind adet 150 ms flaş, ardından sönük, 2.5 sn döngü */
  {
    uint32_t ph = ms % 2500U;
    uint32_t on = (ph < g_hang.kind * 300U) && ((ph % 300U) < 150U);
    MCU_LED_1_GPIO_Port->BSRR = on ? MCU_LED_1_Pin : ((uint32_t)MCU_LED_1_Pin << 16);
  }
}

/* ---- Fault raporlama (UART4, polling, printf/HAL kullanmaz) ------------- */
void Fault_Puts(const char *s)
{
  while (*s != '\0')
  {
    uint32_t n = 100000U;
    while (((UART4->ISR & USART_ISR_TXE_TXFNF) == 0U) && (--n != 0U)) { }
    UART4->TDR = (uint8_t)*s++;
  }
  {
    uint32_t n = 100000U;
    while (((UART4->ISR & USART_ISR_TC) == 0U) && (--n != 0U)) { }
  }
}

static void Fault_PutHex(const char *name, uint32_t v)
{
  static const char hex[] = "0123456789ABCDEF";
  char buf[12];
  buf[0] = '=';
  for (int i = 0; i < 8; i++)
  {
    buf[1 + i] = hex[(v >> (28 - 4 * i)) & 0xFU];
  }
  buf[9] = ' ';
  buf[10] = '\0';
  Fault_Puts(name);
  Fault_Puts(buf);
}

static void Fault_DelayMs(uint32_t ms)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t cyc = ms * (SystemCoreClock / 1000U);
  if (DWT->CYCCNT == start)
  {
    /* Döngü sayacı çalışmıyor: kaba yazılım gecikmesi */
    for (volatile uint32_t i = 0U; i < ms * 40000U; i++) { }
    return;
  }
  while ((DWT->CYCCNT - start) < cyc) { }
}

void Fault_Halt(uint32_t type, const char *task)
{
  __disable_irq();
  g_fault.type = type;
  if (task != NULL)
  {
    for (uint32_t i = 0U; i < sizeof(g_fault.task) - 1U && task[i] != '\0'; i++)
    {
      g_fault.task[i] = task[i];
    }
  }
  /* Debugger bağlıysa burada dur: g_fault artık tam dolu (type/pc/lr/cfsr/task).
   * CubeIDE HardFault girişinde durursa Resume (F8) ile buraya gelinir. */
  if ((CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk) != 0U)
  {
    __BKPT(0);
  }
  /* Kesmeler kapalı: zamanlama için DWT döngü sayacı */
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->LAR = 0xC5ACCE55U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  for (;;)
  {
    MCU_LED_1_GPIO_Port->BSRR = MCU_LED_1_Pin;
    Fault_DelayMs(1500U);
    for (uint32_t i = 0U; i < type; i++)
    {
      MCU_LED_1_GPIO_Port->BSRR = (uint32_t)MCU_LED_1_Pin << 16;
      Fault_DelayMs(200U);
      MCU_LED_1_GPIO_Port->BSRR = MCU_LED_1_Pin;
      Fault_DelayMs(200U);
    }
  }
}

/* sp: kesme anında yığına atılan çerçeve (r0-r3, r12, lr, pc, xpsr) */
void Fault_Report(uint32_t *sp, uint32_t exc_lr) __attribute__((used));
void Fault_Report(uint32_t *sp, uint32_t exc_lr)
{
  const char *tname = "(kesme)";
  g_fault.pc = sp[6];
  g_fault.lr = sp[5];
  g_fault.sp = (uint32_t)sp;
  g_fault.exc_return = exc_lr;
  g_fault.cfsr = SCB->CFSR;
  g_fault.hfsr = SCB->HFSR;
  g_fault.mmfar = SCB->MMFAR;
  g_fault.bfar = SCB->BFAR;
  Fault_Puts("\r\n[FAULT] HardFault  ");
  Fault_PutHex("PC", sp[6]);
  Fault_PutHex("LR", sp[5]);
  Fault_PutHex("SP", (uint32_t)sp);
  Fault_PutHex("EXC_RETURN", exc_lr);
  Fault_Puts("\r\n[FAULT] ");
  Fault_PutHex("CFSR", SCB->CFSR);
  Fault_PutHex("HFSR", SCB->HFSR);
  Fault_PutHex("MMFAR", SCB->MMFAR);
  Fault_PutHex("BFAR", SCB->BFAR);
  Fault_Puts("\r\n[FAULT] Task: ");
  if ((exc_lr & 0x4U) != 0U && xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
  {
    tname = pcTaskGetName(NULL);
    Fault_Puts(tname);
  }
  else
  {
    Fault_Puts("(kesme / scheduler oncesi)");
  }
  Fault_Puts("\r\nPC adresini CubeIDE'de .map/.list dosyasinda arayin.\r\n");
  Fault_Halt(1U, tname);
}

/* USER CODE END EV */

/******************************************************************************/
/*           Cortex Processor Interruption and Exception Handlers          */
/******************************************************************************/
/**
  * @brief This function handles Non maskable interrupt.
  */
void NMI_Handler(void)
{
  /* USER CODE BEGIN NonMaskableInt_IRQn 0 */

  /* USER CODE END NonMaskableInt_IRQn 0 */
  /* USER CODE BEGIN NonMaskableInt_IRQn 1 */
   while (1)
  {
  }
  /* USER CODE END NonMaskableInt_IRQn 1 */
}

/**
  * @brief This function handles Hard fault interrupt.
  */
__attribute__((naked)) void HardFault_Handler(void)
{
  /* USER CODE BEGIN HardFault_IRQn 0 */
  __asm volatile
  (
    " tst lr, #4            \n"
    " ite eq                \n"
    " mrseq r0, msp         \n"
    " mrsne r0, psp         \n"
    " mov r1, lr            \n"
    " b Fault_Report        \n"
  );
  /* USER CODE END HardFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_HardFault_IRQn 0 */
    /* USER CODE END W1_HardFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Memory management fault.
  */
void MemManage_Handler(void)
{
  /* USER CODE BEGIN MemoryManagement_IRQn 0 */

  /* USER CODE END MemoryManagement_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_MemoryManagement_IRQn 0 */
    /* USER CODE END W1_MemoryManagement_IRQn 0 */
  }
}

/**
  * @brief This function handles Pre-fetch fault, memory access fault.
  */
void BusFault_Handler(void)
{
  /* USER CODE BEGIN BusFault_IRQn 0 */

  /* USER CODE END BusFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_BusFault_IRQn 0 */
    /* USER CODE END W1_BusFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Undefined instruction or illegal state.
  */
void UsageFault_Handler(void)
{
  /* USER CODE BEGIN UsageFault_IRQn 0 */

  /* USER CODE END UsageFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_UsageFault_IRQn 0 */
    /* USER CODE END W1_UsageFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Debug monitor.
  */
void DebugMon_Handler(void)
{
  /* USER CODE BEGIN DebugMonitor_IRQn 0 */

  /* USER CODE END DebugMonitor_IRQn 0 */
  /* USER CODE BEGIN DebugMonitor_IRQn 1 */

  /* USER CODE END DebugMonitor_IRQn 1 */
}

/******************************************************************************/
/* STM32H7xx Peripheral Interrupt Handlers                                    */
/* Add here the Interrupt Handlers for the used peripherals.                  */
/* For the available peripheral interrupt handler names,                      */
/* please refer to the startup file (startup_stm32h7xx.s).                    */
/******************************************************************************/

/**
  * @brief This function handles TIM6 global interrupt, DAC1_CH1 and DAC1_CH2 underrun error interrupts.
  */
void TIM6_DAC_IRQHandler(void)
{
  /* USER CODE BEGIN TIM6_DAC_IRQn 0 */

  /* USER CODE END TIM6_DAC_IRQn 0 */
  HAL_TIM_IRQHandler(&htim6);
  /* USER CODE BEGIN TIM6_DAC_IRQn 1 */

  /* USER CODE END TIM6_DAC_IRQn 1 */
}

/**
  * @brief This function handles Ethernet global interrupt.
  */
void ETH_IRQHandler(void)
{
  /* USER CODE BEGIN ETH_IRQn 0 */
  g_eth_irq_cnt++;

  /* USER CODE END ETH_IRQn 0 */
  HAL_ETH_IRQHandler(&heth);
  /* USER CODE BEGIN ETH_IRQn 1 */
  /* HAL, MAC RX/TX durum hatası (ör. half-duplex'te taşıyıcı kaybı, tek bir
   * bozuk çerçeve) görünce gState'i ERROR yapar; o andan sonra ne alım ne
   * gönderim olur ve ping kesilir. DMA ölümcül hatası (FBE) yoksa geri al. */
  if ((heth.gState == HAL_ETH_STATE_ERROR) &&
      ((heth.DMAErrorCode & ETH_DMACSR_FBE) == 0U) &&
      ((heth.Instance->DMACRCR & ETH_DMACRCR_SR) != 0U) &&   /* yalnızca ETH gerçekten */
      ((heth.Instance->DMACTCR & ETH_DMACTCR_ST) != 0U))     /* çalışıyorken (init hatası değil) */
  {
    g_eth_diag.mac_err_cnt++;
    g_eth_diag.last_err_code = heth.ErrorCode;
    heth.gState = HAL_ETH_STATE_STARTED;
    heth.ErrorCode = HAL_ETH_ERROR_NONE;
  }

  /* USER CODE END ETH_IRQn 1 */
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */
