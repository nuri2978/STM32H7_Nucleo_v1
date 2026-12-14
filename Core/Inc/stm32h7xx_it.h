/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    stm32h7xx_it.h
  * @brief   This file contains the headers of the interrupt handlers.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __STM32H7xx_IT_H
#define __STM32H7xx_IT_H

#ifdef __cplusplus
 extern "C" {
#endif

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported functions prototypes ---------------------------------------------*/
void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void DebugMon_Handler(void);
void TIM6_DAC_IRQHandler(void);
void ETH_IRQHandler(void);
/* USER CODE BEGIN EFP */
/** Fault/stack taşması durumunda UART4'e (USB-UART) polling ile metin yazar. */
void Fault_Puts(const char *s);

/* Debugger'dan (Live Expressions / Expressions) okunabilen hata kaydı */
typedef struct
{
  uint32_t type;      /* 0 yok, 1 HardFault, 2 stack taşması, 3 assert/Error_Handler */
  uint32_t pc, lr, sp, exc_return;
  uint32_t cfsr, hfsr, mmfar, bfar;
  uint32_t line;      /* assert/Error_Handler satırı */
  char     task[16];  /* hatanın olduğu task */
} fault_info_t;
extern volatile fault_info_t g_fault;

/* Açılış aşaması: LED sürekli yanıksa ve g_fault.type==0 ise sistem nerede takıldı */
extern volatile uint32_t g_boot_stage;
extern volatile uint32_t g_heartbeat_cnt;

/* Hata kaydeder, LED'i hata desenine sokar, asla dönmez.
 * Desen (1.5 sn yanık + N kısa sönme): N=1 HardFault, 2 stack taşması, 3 assert/Error_Handler */
void Fault_Halt(uint32_t type, const char *task) __attribute__((noreturn));
/* USER CODE END EFP */

#ifdef __cplusplus
}
#endif

#endif /* __STM32H7xx_IT_H */
