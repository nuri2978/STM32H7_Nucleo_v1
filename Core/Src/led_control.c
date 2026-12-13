/**
 * @file    led_control.c
 * @brief   NUCLEO-H723ZG kullanıcı LED sürücüsü.
 *
 * Pinler CubeMX'te (MX_GPIO_Init) zaten çıkış olarak ayarlanır. Led_Init()
 * yine de pinleri yapılandırır; böylece .ioc'deki etiketler değişse bile
 * LED'ler çalışmaya devam eder (iki kez init etmek zararsızdır).
 *
 * Nucleo-144 kartlarında LED'ler aktif-yüksektir (1 = yanık).
 */
#include "led_control.h"
#include "main.h"

typedef struct
{
  GPIO_TypeDef *port;
  uint16_t      pin;
} led_hw_t;

static const led_hw_t s_leds[LED_COUNT] =
{
  [LED_GREEN]  = { GPIOB, GPIO_PIN_0  },
  [LED_YELLOW] = { GPIOE, GPIO_PIN_1  },
  [LED_RED]    = { GPIOB, GPIO_PIN_14 },
};

void Led_Init(void)
{
  GPIO_InitTypeDef gpio = {0};

  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();

  gpio.Mode  = GPIO_MODE_OUTPUT_PP;
  gpio.Pull  = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;

  for (int i = 0; i < LED_COUNT; i++)
  {
    HAL_GPIO_WritePin(s_leds[i].port, s_leds[i].pin, GPIO_PIN_RESET);
    gpio.Pin = s_leds[i].pin;
    HAL_GPIO_Init(s_leds[i].port, &gpio);
  }
}

void Led_Set(led_id_t id, bool on)
{
  if (id >= LED_COUNT) return;
  /* BSRR yazımı atomiktir; farklı task'lardan güvenle çağrılabilir */
  HAL_GPIO_WritePin(s_leds[id].port, s_leds[id].pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void Led_Toggle(led_id_t id)
{
  if (id >= LED_COUNT) return;
  HAL_GPIO_TogglePin(s_leds[id].port, s_leds[id].pin);
}

bool Led_Get(led_id_t id)
{
  if (id >= LED_COUNT) return false;
  /* Çıkış veri register'ı (ODR) okunur: gerçek pin durumu */
  return (s_leds[id].port->ODR & s_leds[id].pin) != 0U;
}
