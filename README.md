# STM32H723VG · FreeRTOS + LwIP Web Paneli (DP83848)

STM32H723VGT6 (LQFP100) tabanlı özel kart için DP83848 PHY (RMII, harici 50 MHz) üzerinden çalışan FreeRTOS + LwIP Ethernet projesi:

- **Ping (ICMP) ve ARP**: kart `169.254.135.170` adresinden cevap verir.
- **Web paneli** (`http://169.254.135.170/`): MCU_LED_1 ve **PE4 checkbox'ı**, task listesi (CPU %, stack), LoadGen yük kaydırıcısı.
- **PE4 (PING_OUT)**: bu dalda yalnızca web'deki checkbox ile sürülür (`app_main.h` → `PING_OUT_ENABLE 1` yapılırsa ping ile HIGH olur).
- **Kablo çıkar-tak**: ETH temiz şekilde yeniden kurulur.
- **UART'sız teşhis**: MCU_LED_1 (PB14) durum kodları ve debugger'dan okunan `g_eth_diag`, `g_fault`, `g_hang`.

Proje **STM32CubeMX** ile yapılandırılır (`STM32H7_Nucleo_v1.ioc`) ve **STM32CubeIDE** ile derlenir.

---

## 1. Gereksinimler

| Araç | Sürüm |
|---|---|
| STM32CubeIDE | 1.14 veya üstü |
| Donanım | STM32H723VGT6 kart (DP83848 PHY), ST-LINK (SWD), USB-UART bağlantısı, Ethernet kablosu |

STM32CubeMX veya firmware paketi indirmeniz **gerekmez**: tüm kütüphaneler depoda hazırdır.

## 2. Kurulum ve derleme

Depo, derlemeye hazır tam bir STM32CubeIDE projesidir. Gereken her şey içindedir:

| Klasör | İçerik (STM32Cube FW_H7 V1.11.2) |
|---|---|
| `Drivers/STM32H7xx_HAL_Driver` | HAL sürücüleri (yalnızca kullanılan modüller) |
| `Drivers/CMSIS` | CMSIS çekirdek ve STM32H723 cihaz başlıkları |
| `Drivers/BSP/Components/lan8742` | Ethernet PHY sürücüsü |
| `Middlewares/Third_Party/FreeRTOS` | FreeRTOS 10.3.1 + CMSIS-RTOS V2, `heap_4`, `ARM_CM4F` portu |
| `Middlewares/Third_Party/LwIP` | LwIP 2.1.2 |
| `LWIP/App`, `LWIP/Target` | `lwip.c`, `ethernetif.c`, `lwipopts.h` |
| `Core/Startup`, `Core/Src`, `Core/Inc` | Startup, `main.c`, kesmeler, MSP, `FreeRTOSConfig.h`, `stm32h7xx_hal_conf.h` ve uygulama kodu |

1. **Projeyi CubeIDE'ye alın** (STM32CubeIDE 2.x ve 1.x)
   - Depoyu indirin. ZIP indirdiyseniz kısa bir yola **tamamen çıkarın**, ör. `C:\STM32\STM32H7_Nucleo_v1`. Bu klasörün içinde doğrudan `.project`, `Core`, `Drivers` görünmeli (iç içe ikinci bir klasör olmamalı).
   - CubeIDE workspace'i olarak **başka, boş** bir klasör kullanın (ör. `C:\STM32\workspace`). Gerekirse *File → Switch Workspace → Other…*.
   - **File → Open Projects from File System…** → *Directory…* ile yukarıdaki klasörü seçin → listede `STM32H7_Nucleo_v1` (*Import as: Eclipse project*) işaretli olsun → *Finish*.
   - Alternatif: **File → Import → General → Existing Projects into Workspace** → aynı klasör.
   - CubeIDE 2.x'te CubeMX artık IDE'nin içinde değildir; derlemek için gerekmez. `.ioc`'yi düzenlemek isterseniz ayrı kurulan STM32CubeMX ile açın.
2. **Derleyin**: proje üzerinde sağ tık → **Build Project** (Ctrl+B / çekiç simgesi). Debug ve Release yapılandırmaları hazırdır.
3. **Yükleyin**: **Run → Debug As → STM32 C/C++ Application** (ST-LINK). İlk seferde açılan debug ayar penceresinde varsayılanlarla *OK* deyin.

> Kod üretmeniz gerekmez. `.ioc` dosyası, ayarları ileride CubeMX ile değiştirmek isterseniz diye depodadır (bkz. bölüm 6).

## 3. Kullanım

1. Kartı Ethernet ile bilgisayarınızın veya router'ınızın bulunduğu ağa bağlayın.
2. Varsayılan **statik IP: `169.254.135.170`** (maske `255.255.0.0`, ağ geçidi yok). Bu, link-local (APIPA) aralığıdır: kart bilgisayara doğrudan kabloyla bağlıysa ve bilgisayar DHCP bulamazsa Windows kendine otomatik olarak `169.254.x.x` verir; ek ayar gerekmez.
   - Bilgisayarınızın IP'sini elle verecekseniz `169.254.x.x` / `255.255.0.0` aralığında, kartınkinden farklı bir adres seçin.
   - IP'yi değiştirmek için: CubeMX → *Middleware → LWIP → General Settings* → `IP_ADDRESS`, `NETMASK_ADDRESS`, `GATEWAY_ADDRESS` (veya `LWIP_DHCP = Enabled`).
3. Komut satırından `ping -t 169.254.135.170` ile bağlantıyı test edin.
4. Tarayıcıdan **http://169.254.135.170/** adresini açın. PE4 kartındaki checkbox pini HIGH/LOW yapar.

### HTTP API

| Metod | Yol | Açıklama |
|---|---|---|
| GET | `/` | Web arayüzü |
| GET | `/api/status` | Sistem, LED ve task durumu (JSON) |
| POST | `/api/led?id=1&state=toggle` | `id`: 1 = MCU_LED_1 (PB14), 2 = PE4 · `state`: `on`, `off`, `toggle` |
| POST | `/api/load?value=30` | LoadGen yükü, %0–90 |

Örnek: `curl -X POST "http://169.254.135.170/api/led?id=2&state=on"` (PE4 HIGH)

## 4. Mimari

| Task | Görev |
|---|---|
| `Heartbeat` | En yüksek öncelik. LED durum kodu (web'den LED komutu gelene kadar), `g_eth_diag` anlık görüntüsü |
| `HttpServer` | Port 80: web arayüzü ve JSON API (stack 8 KB) |
| `Monitor` | Task istatistiklerini her saniye örnekler (stack 4 KB) |
| `LoadGen` | Web'deki kaydırıcı ile ayarlanan yapay CPU yükü (düşük öncelik) |
| `EthIf` | ETH alımı: DMA tamponundaki çerçeve lwIP pbuf'una kopyalanır, tampon hemen geri verilir |
| `EthLink` | PHY link takibi, kablo takılınca temiz ETH yeniden kurulumu, 10 sn alım durursa otomatik kurtarma |
| `tcpip_thread` | LwIP çekirdeği |
| `defaultTask` | LwIP'i başlatır, uygulama task'larını oluşturur |

**Bellek (geniş pay):** FreeRTOS heap 128 KB · lwIP heap 64 KB · stack: tcpip 8 KB, EthLink 8 KB, defaultTask 8 KB, EthIf 4 KB, Heartbeat 4 KB, Timer 4 KB.

**HAL ETH yaması:** FW_H7 1.11.2'deki `stm32h7xx_hal_eth.c` RX tail pointer'ı yanlış hesaplıyordu (DMA'ya tek descriptor bırakıyor, henüz doldurulmamış descriptor'a erişim veriyordu). ST'nin güncel sürücüsündeki düzeltme (`tailidx = (N + descidx - 1) % N`, `__DSB`, descriptor listesi init temizliği) dosyaya uygulandı ve `[Proje yaması]` ile işaretlendi. CubeMX sürücüyü eski sürümle değiştirse bile `ethernetif.c` (USER CODE) tail'i her okumadan sonra doğru değere yeniden yazar.

**CubeMX'e dayanıklılık:** `ethernetif.c`'deki tüm düzeltmeler `USER CODE` bloklarındadır. Üretilen `low_level_output`, `ethernetif_input` ve link döngüsü kullanılmaz; yerlerine `Eth_LinkOutput`, `Eth_InputThread`, `Eth_LinkLoop` çalışır.

### Dosyalar

| Dosya | İçerik |
|---|---|
| `.project`, `.cproject` | STM32CubeIDE proje dosyaları |
| `STM32H7_Nucleo_v1.ioc` | CubeMX yapılandırması |
| `STM32H723ZGTX_FLASH.ld` | Linker script; Ethernet DMA bölümleri (`.lwip_sec`) |
| `Core/Src/app_main.c` | Uygulama başlangıcı, Heartbeat task'ı |
| `Core/Src/stm32h7xx_it.c` | HardFault kaydı (`g_fault`), kilitlenme bekçisi (`g_hang`), ETH kesmesi |
| `Core/Src/led_control.c` | MCU_LED_1 ve PE4 sürücüsü |
| `Core/Src/http_server.c` | HTTP sunucusu ve JSON API |
| `Core/Src/task_monitor.c` | Task örnekleyici (run-time stats sayacı `app_main.c`'de, DWT) |
| `Core/Src/web_page.c` | Gömülü HTML (**otomatik üretilir**) |
| `web/index.html` | Web arayüzünün kaynağı |
| `tools/html2c.py` | `web/index.html` → `Core/Src/web_page.c` dönüştürücü |
| `LWIP/Target/ethernetif.c` | ETH ↔ LwIP, DP83848 link takibi, teşhis (`g_eth_diag`) |
| `LWIP/Target/lwipopts.h` | `USER CODE 1` bölümünde projeye özel LwIP ayarları |

**Web sayfasını değiştirmek için:** `web/index.html`'i düzenleyin, `python3 tools/html2c.py` komutunu çalıştırın ve projeyi yeniden derleyin.

## Kart pin özeti (şemaya göre)

Yazılımda kullanılan pinler:

| Pin | Şema adı | Kullanım |
|---|---|---|
| PA1 | ETH_RMII_REF_CLK | ETH (AF11) |
| PA2 | ETH_RMII_MDIO | ETH (AF11) |
| PA7 | ETH_RMII_CRS_DV | ETH (AF11) |
| PC1 | ETH_RMII_MDC | ETH (AF11) |
| PC4 / PC5 | ETH_RMII_RXD_0 / RXD_1 | ETH (AF11) |
| PB11 | ETH_RMII_TX_EN | ETH (AF11) |
| PB12 / PB13 | ETH_RMII_TXD_0 / TXD_1 | ETH (AF11) |
| PE1 | ETH_NRST | Çıkış, DP83848 reset |
| PB14 | MCU_LED_1 | Çıkış, LED |
| PE4 | PING_OUT | Çıkış: web panelindeki checkbox ile HIGH/LOW (API `id=2`). `PING_OUT_ENABLE 1` yapılırsa ping gelince HIGH, `PING_OUT_HOLD_MS` sonra LOW (`Core/Inc/app_main.h`) |
| PD1 / PD0 | USB_UART_RX / USB_UART_TX | UART4 TX / RX (log) |
| PH0 | PH0-OSC_IN | HSE 25 MHz osilatör girişi |
| PA13 / PA14 / PB3 | MCU_SWDIO / SWCLK / SWO | Debug |

Şemadaki diğer bağlantılar (QSPI, SPI EEPROM, I2C, USART2 `SERIAL_OUT/IN`, güç enable/izleme pinleri `-12VEN`, `5VEN`, `3V3EN`, `PFCEN`, `WARN`, `DC_GOOD`, `12V_OUT_SW` vb.) bu projede **yapılandırılmaz**: reset sonrası giriş (Hi-Z) olarak kalırlar. Güç enable pinlerinin varsayılan durumu kartınızdaki pull-up/down dirençlerine bağlıdır.

## 5. CubeMX yapılandırma özeti

| Ayar | Değer |
|---|---|
| Saat | HSE 25 MHz osilatör (bypass, PH0) → PLL1 (M=5, N=160, P=2) → **SYSCLK 400 MHz**, HCLK 200 MHz, APB'ler 100 MHz |
| Cortex-M7 | I-Cache **açık**, D-Cache **kapalı**, MPU: arka plan bölgesi + D2 SRAM (0x30000000, 32 KB) non-cacheable |
| ETH | RMII: PA1 REF_CLK, PA2 MDIO, PA7 CRS_DV, PC1 MDC, PC4 RXD0, PC5 RXD1, PB11 TX_EN, PB12 TXD0, PB13 TXD1 · ETH IRQ önceliği 5 |
| LwIP | statik IP 169.254.135.170 / 255.255.0.0, PHY sürücüsü DP83848 (`Drivers/BSP/Components/dp83848`, PHY adresi otomatik bulunur) |
| FreeRTOS | CMSIS_V2, heap 128 KB, `USE_TRACE_FACILITY=1`, `GENERATE_RUN_TIME_STATS=1` |
| HAL timebase | TIM6 (SysTick FreeRTOS'a bırakıldı) |
| GPIO | PB14 = MCU_LED_1, PE4 = PING_OUT, PE1 = ETH_NRST (PHY reset, açılışta 10 ms LOW sonra HIGH) |
| UART4 | PD1 = TX, PD0 = RX, 115200 8N1 (USB-UART; şemada USB_UART_RX/TX) |

### Neden D-Cache kapalı?

H7'de Ethernet DMA ile CPU önbelleğinin tutarlı kalması için LwIP heap'inin non-cacheable bir bölgede olması gerekir. H723'te D2 SRAM yalnızca 32 KB'tır ve DMA descriptor'ları ile RX havuzu bunun ~19 KB'ını zaten kullanır. Basit ve güvenilir olması için D-Cache kapalı tutuldu; bu uygulama için performans fazlasıyla yeterli. D-Cache'i açmak isterseniz LwIP heap'ini MPU ile non-cacheable yapılmış bir bölgeye (ör. RAM_D1'in bir kısmı) taşımanız gerekir.

## 6. CubeMX ile değişiklik yaparsanız

Projeyi derlemek için CubeMX gerekmez. Pin, saat veya middleware ayarlarını `.ioc` üzerinden değiştirip **Generate Code** yaparsanız CubeMX, depodaki dosyaları kendi sürümüne göre yeniden üretir (`USER CODE BEGIN/END` arasındaki kodlar korunur). Generate'ten önce/sonra şunları kontrol edin:

1. **Clock Configuration** sekmesinde kırmızı hata olmamalı. Varsa: *RCC → Parameter Settings → Power Regulator Voltage Scale* = **Scale 1** (400 MHz için) veya **Scale 0** (550 MHz için). İsterseniz *Resolve Clock Issues*'a basın.
2. **Middleware → LWIP → Platform Settings**: *Driver_PHY* = **DP83848**.
3. **Middleware → LWIP → General Settings**: `LWIP_DHCP` Disabled ve IP adresi doğru.
4. **Middleware → FREERTOS → Config parameters**: `TOTAL_HEAP_SIZE = 131072`, `MINIMAL_STACK_SIZE = 256`, `TIMER_TASK_STACK_DEPTH = 1024`, `USE_TRACE_FACILITY = Enabled`, `GENERATE_RUN_TIME_STATS = Enabled`.
5. **System Core → NVIC**: *Ethernet global interrupt* etkin, öncelik **5** (≥ `LIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`).
6. **System Core → SYS**: *Timebase Source* = **TIM6**.
7. Generate sonrası:
   - `STM32H723ZGTX_FLASH.ld` içinde `.lwip_sec` bölümü duruyor olmalı. CubeMX mevcut linker script'in üzerine yazmaz; yazarsa bu depodaki hâlini geri alın (`git checkout STM32H723ZGTX_FLASH.ld`).
   - `Core/Src/freertos.c` içinde `App_PreKernelInit();` ve `App_Start();` çağrıları duruyor olmalı.
   - `LWIP/Target/lwipopts.h` en altındaki `USER CODE BEGIN 1` bölümü duruyor olmalı. Kaybolursa derleyici `LWIP_RAM_HEAP_POINTER` uyarısı verir.

## LED durum kodları ve UART'sız teşhis

| MCU_LED_1 | Anlamı |
|---|---|
| 4 kısa yanıp sönme + ara | MAC başlatılamadı ve PA1'de (ETH_RMII_REF_CLK) hiç saat yok: 50 MHz osilatörden PA1'e giden hat (seri direnç, yol, lehim) |
| 2 kısa yanıp sönme + ara | MAC başlatılamadı ama PA1'de değişen bir sinyal var: saat frekansı/seviyesi hatalı olabilir |
| 3 kısa yanıp sönme + ara | DP83848 MDIO üzerinden bulunamadı: MDC (PC1), MDIO (PA2), ETH_NRST (PE1), PHY beslemesi/saati |
| Hızlı (5 Hz) | PHY var, Ethernet link yok: kablo, switch, RJ45/manyetik |
| Yavaş (1 Hz) | Link var, sistem çalışıyor: ping atılabilir |
| 1.5 sn yanık + 1 kısa sönme (tekrarlı) | HardFault: `g_fault` (pc, lr, cfsr, task) |
| 1.5 sn yanık + 2 kısa sönme (tekrarlı) | Stack taşması: `g_fault.task` taşan task |
| 1.5 sn yanık + 3 kısa sönme (tekrarlı) | configASSERT / Error_Handler: `g_fault.line`, `g_fault.task` |
| 1 kısa flaş + 2 sn sönük (tekrarlı) | Kilitlenme: kesme fırtınası. `g_hang.active_irq` (61 = ETH), `g_hang.eth_irq_per_s` |
| 2 kısa flaş + 2 sn sönük | Kilitlenme: bir task işlemciyi bırakmıyor veya Heartbeat bloklandı. `g_hang.task` |
| 3 kısa flaş + 2 sn sönük | Kilitlenme: açılış tamamlanmadı. `g_hang.boot_stage` |
| Hiç değişmeden sürekli yanık veya sönük | Sistem kilitlendi: `g_boot_stage` nerede kaldığını gösterir (1 RTOS başlıyor, 11 REF_CLK testi, 12 HAL_ETH_Init içinde, 13 init döndü, 14 PHY init, 20 LwIP bitti, 30 task'lar başladı, 40 Heartbeat çalışıyor); `g_heartbeat_cnt` artmıyorsa Heartbeat çalışmıyor |

**Debugger ile (UART gerekmez):** CubeIDE'de *Debug* ile çalıştırın, sonra *Suspend* (⏸) yapın.
- **Window → Show View → Live Expressions** → `g_eth_diag` ekleyin: `mac_init_ok`, `phy_found`, `phy_addr`, `link_up`, `rx_pkts`, `tx_pkts` ve PHY register'ları (`phy_id1` = 0x2000 olmalı, `rbr` bit5 = 1 → RMII modu).
- HardFault'ta CubeIDE önce `HardFault_Handler` girişinde durur: **Resume (F8)** deyin; kod `g_fault`'u doldurup kendisi tekrar durur (`__BKPT`). Ardından `g_fault.pc/lr/cfsr/task` değerlerine ve *Debug* penceresindeki çağrı listesine bakın.

## 7. Sorun giderme

| Belirti | Olası sebep / çözüm |
|---|---|
| Import'ta *Projects* listesi boş / Project Explorer boş | Yanlış klasör seçildi: `.project` dosyasının olduğu klasörü seçin. ZIP'i önce dışarı çıkarın. Workspace klasörü proje klasörüyle aynı olmamalı |
| "Some projects cannot be imported because they already exist in the workspace" | Aynı isimde proje zaten var: Project Explorer'da silin (*Delete contents on disk* KAPALI) ve yeniden import edin |
| Project Explorer'da proje var ama görünmüyor | Project Explorer → ⋮ menüsü → *Filters and Customization* → filtreleri kontrol edin; *Window → Show View → Project Explorer* ile yeniden açın |
| Ping yok, MCU_LED_1 hızlı yanıp sönüyor | Ethernet link yok: kablo/switch, PHY reset (PE1), PHY'nin 50 MHz REF_CLK'i ve RMII strap'i. Seri logda `[NET]` satırlarına bakın |
| Link var ama ping yok | IP/subnet uyumsuz; bilgisayarın IP'si 169.254.x.x / 255.255.0.0 olmalı |
| Açılışta HardFault | `lwipopts.h` USER CODE 1 bölümü kayıp (`LWIP_RAM_HEAP_POINTER`) veya linker'da `.lwip_sec` yok |
| Derleme: `stm32h7xx_hal.h` / `FreeRTOS.h` bulunamadı | `Drivers/` veya `Middlewares/` eksik: depoyu yeniden indirin (ZIP yerine `git clone` önerilir) |
| Derleme: `huart4` tanımsız | UART4 *Asynchronous* modda etkin değil |
| 1.5 sn yanık + 2 kısa sönme | Stack taşması: `g_fault.task` hangi task olduğunu gösterir |
