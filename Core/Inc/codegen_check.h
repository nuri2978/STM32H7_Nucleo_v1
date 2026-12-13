/**
 * @file    codegen_check.h
 * @brief   Kütüphane klasörleri eksikse anlaşılır bir hata verir.
 */
#ifndef CODEGEN_CHECK_H
#define CODEGEN_CHECK_H

#if defined(__has_include)
#if !__has_include("main.h") || !__has_include("FreeRTOS.h") || !__has_include("lwip/netif.h")
#error "HAL/FreeRTOS/LwIP dosyalari bulunamadi! Drivers/ ve Middlewares/ klasorleri eksik veya include yollari bozuk. Depoyu yeniden indirin (README: Kurulum ve derleme)"
#endif
#endif

#endif /* CODEGEN_CHECK_H */
