/**
 * @file    codegen_check.h
 * @brief   CubeMX kod üretimi yapılmadan derlenirse anlaşılır bir hata verir.
 */
#ifndef CODEGEN_CHECK_H
#define CODEGEN_CHECK_H

#if defined(__has_include)
#if !__has_include("main.h") || !__has_include("FreeRTOS.h") || !__has_include("lwip/netif.h")
#error "CubeMX kodu henuz uretilmemis! STM32H7_Nucleo_v1.ioc dosyasina cift tiklayin ve Project > Generate Code (Alt+K) yapin, sonra tekrar derleyin. (README: Kurulum ve derleme)"
#endif
#endif

#endif /* CODEGEN_CHECK_H */
