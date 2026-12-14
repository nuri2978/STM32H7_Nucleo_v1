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
/* USER CODE END Includes */

/* External variables --------------------------------------------------------*/
extern ETH_HandleTypeDef heth;
extern TIM_HandleTypeDef htim6;

/* USER CODE BEGIN EV */

volatile fault_info_t g_fault;
volatile uint32_t g_boot_stage;
volatile uint32_t g_heartbeat_cnt;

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

  /* USER CODE END ETH_IRQn 0 */
  HAL_ETH_IRQHandler(&heth);
  /* USER CODE BEGIN ETH_IRQn 1 */

  /* USER CODE END ETH_IRQn 1 */
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */
