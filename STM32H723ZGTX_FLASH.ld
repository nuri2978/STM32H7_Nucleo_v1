/*
 ******************************************************************************
 * STM32H723ZGTX_FLASH.ld  -  STM32H723VG / ZG (1MB Flash, 564KB RAM, aynı bellek haritası)
 *
 * STM32CubeIDE tarzı linker script.  CubeMX bu dosya zaten varsa üzerine
 * YAZMAZ; bu yüzden Ethernet için gereken ".lwip_sec" bölümü burada kalıcıdır.
 *
 *  - Kod / sabitler          : FLASH   (0x08000000)
 *  - .data / .bss / heap/stack: RAM_D1  (AXI SRAM, 0x24000000, ETH DMA erişebilir)
 *  - ETH DMA descriptor'ları ve
 *    LwIP RX pbuf havuzu      : RAM_D2  (0x30000000, MPU ile non-cacheable)
 *
 * NOT: DTCM (0x20000000) Ethernet DMA tarafından erişilemez, bu yüzden
 *      değişkenler RAM_D1'e yerleştirildi.
 ******************************************************************************
 */

ENTRY(Reset_Handler)

/* Stack'in sonu: RAM_D1'in en üst adresi */
_estack = ORIGIN(RAM_D1) + LENGTH(RAM_D1);

_Min_Heap_Size  = 0x400;   /* newlib malloc için (FreeRTOS heap ayrıdır) */
_Min_Stack_Size = 0x800;   /* main() + kesmeler (MSP) */

MEMORY
{
  ITCMRAM (xrw) : ORIGIN = 0x00000000, LENGTH = 64K
  DTCMRAM (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
  FLASH   (rx)  : ORIGIN = 0x08000000, LENGTH = 1024K
  RAM_D1  (xrw) : ORIGIN = 0x24000000, LENGTH = 320K
  RAM_D2  (xrw) : ORIGIN = 0x30000000, LENGTH = 32K
  RAM_D3  (xrw) : ORIGIN = 0x38000000, LENGTH = 16K
}

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } >FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.glue_7)
    *(.glue_7t)
    *(.eh_frame)

    KEEP (*(.init))
    KEEP (*(.fini))

    . = ALIGN(4);
    _etext = .;
  } >FLASH

  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
  } >FLASH

  .ARM.extab :
  {
    . = ALIGN(4);
    *(.ARM.extab* .gnu.linkonce.armextab.*)
    . = ALIGN(4);
  } >FLASH

  .ARM :
  {
    . = ALIGN(4);
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
    . = ALIGN(4);
  } >FLASH

  .preinit_array :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
    . = ALIGN(4);
  } >FLASH

  .init_array :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
    . = ALIGN(4);
  } >FLASH

  .fini_array :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
    . = ALIGN(4);
  } >FLASH

  _sidata = LOADADDR(.data);

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    *(.RamFunc)
    *(.RamFunc*)
    . = ALIGN(4);
    _edata = .;
  } >RAM_D1 AT> FLASH

  . = ALIGN(4);
  .bss :
  {
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >RAM_D1

  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM_D1

  /* ---------------------------------------------------------------------
   * Ethernet / LwIP bölümü (CubeMX'in ürettiği ethernetif.c bu section
   * isimlerini kullanır).  Adresler STM32CubeMX ETH varsayılanlarıyla aynı:
   *   RX descriptor'lar : 0x30000000  (8 x 24 byte)
   *   TX descriptor'lar : 0x30000100  (8 x 24 byte)
   *   RX pbuf havuzu    : 0x30000200  (ETH_RX_BUFFER_CNT x ~1.5KB)
   * Descriptor sayısını artırırsanız adresleri de güncelleyin; çakışma olursa
   * linker "cannot move location counter backwards" hatası verir.
   * --------------------------------------------------------------------- */
  .lwip_sec (NOLOAD) :
  {
    . = ABSOLUTE(0x30000000);
    *(.RxDecripSection)

    . = ABSOLUTE(0x30000100);
    *(.TxDecripSection)

    . = ABSOLUTE(0x30000200);
    *(.Rx_PoolSection)
    *(.RxArraySection)
  } >RAM_D2

  /DISCARD/ :
  {
    libc.a ( * )
    libm.a ( * )
    libgcc.a ( * )
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
