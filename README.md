# NUCLEO-H723ZG · FreeRTOS + LwIP Web Paneli

STM32H723ZG Nucleo kartı için Ethernet üzerinden çalışan bir web arayüzü:

- **Gerçek zamanlı FreeRTOS task izleme**: her task'ın durumu (Running / Ready / Blocked / Suspended), önceliği, **anlık CPU yüzdesi**, boş stack miktarı ve toplam çalışma süresi. Ayrıca toplam CPU yükü, boş heap ve çalışma süresi. Sayfa her 1 sn'de güncellenir (250 ms – 2 s arası seçilebilir).
- **LED kontrolü**: LD1 (yeşil, PB0) ve LD2 (sarı, PE1) web sayfasındaki butonlarla açılıp kapatılır. LD3 (kırmızı, PB14) Heartbeat task'ı tarafından yakılıp söndürülür (link yoksa hızlı yanıp söner).
- **Yük üreteci**: sayfadaki kaydırıcıyla düşük öncelikli `LoadGen` task'ına yapay CPU yükü verilir. Böylece CPU dağılımının canlı değiştiğini görebilirsiniz.

Proje **STM32CubeMX** ile yapılandırılır (`STM32H7_Nucleo_v1.ioc`) ve **STM32CubeIDE** ile derlenir.

---

## 1. Gereksinimler

| Araç | Sürüm |
|---|---|
| STM32CubeMX | 6.10 veya üstü (ya da CubeIDE'nin içindeki CubeMX) |
| STM32Cube FW_H7 paketi | 1.11.x veya üstü (CubeMX ilk açılışta indirmeyi önerir) |
| STM32CubeIDE | 1.14 veya üstü |
| Donanım | NUCLEO-H723ZG, Ethernet kablosu, USB (ST-LINK) kablosu |

## 2. Kurulum ve derleme

Depoda **STM32CubeIDE proje dosyaları** (`.project`, `.cproject`), **CubeMX yapılandırması** (`.ioc`) ve **uygulama kodu** bulunur. HAL sürücüleri (`Drivers/`), FreeRTOS ve LwIP kaynakları (`Middlewares/`, `LWIP/App`) ve startup dosyası (`Core/Startup`) ilk açılışta CubeIDE içinden **bir kez üretilir**.

1. **Projeyi CubeIDE'ye alın**
   - STM32CubeIDE → **File → Import → General → Existing Projects into Workspace** → *Next*.
   - *Select root directory* olarak bu klasörü seçin; `STM32H7_Nucleo_v1` projesi listelenir.
   - **"Copy projects into workspace" seçeneğini KAPALI bırakın** → *Finish*.
2. **Kodu üretin** (yalnızca ilk seferde ve `.ioc` değiştiğinde)
   - Project Explorer'da `STM32H7_Nucleo_v1.ioc` dosyasına çift tıklayın; CubeIDE içindeki CubeMX açılır.
   - Firmware paketi sorulursa indirin / **Migrate** deyin.
   - Aşağıdaki "Üretim sonrası kontrol listesi"ni gözden geçirin.
   - **Project → Generate Code** (Alt+K) veya kaydedip (Ctrl+S) "Generate code?" sorusuna **Yes** deyin.
3. **Derleyin**: proje üzerinde sağ tık → **Build Project** (Ctrl+B). Debug ve Release yapılandırmaları hazırdır.
4. **Yükleyin**: **Run → Debug As → STM32 C/C++ Application** (ST-LINK). İlk seferde açılan debug ayar penceresinde varsayılanlarla *OK* deyin.

> 2. adımdan önce derleme yapmayın: `Drivers/` ve `Middlewares/` henüz olmadığından derleme başarısız olur.
>
> Kod üretimi `USER CODE BEGIN/END` arasındaki kodları, `Core/Src` altındaki uygulama dosyalarını ve mevcut linker script'i korur. CubeMX bu sırada `.cproject` içindeki include yollarını da kendi sürümüne göre günceller.
>
> Alternatif: Bağımsız STM32CubeMX ile `.ioc`'yi açıp **GENERATE CODE** dedikten sonra 1. ve 3. adımları uygulayabilirsiniz.

## 3. Kullanım

1. Kartı Ethernet ile bilgisayarınızın veya router'ınızın bulunduğu ağa bağlayın.
2. Varsayılan **statik IP: `192.168.1.100`** (maske `255.255.255.0`, ağ geçidi `192.168.1.1`).
   - Bilgisayarınız farklı bir ağdaysa (ör. doğrudan kabloyla bağlıysanız) bilgisayarın IP'sini `192.168.1.x` olarak ayarlayın.
   - IP'yi değiştirmek için: CubeMX → *Middleware → LWIP → General Settings* → `IP_ADDRESS`, `NETMASK_ADDRESS`, `GATEWAY_ADDRESS` (veya `LWIP_DHCP = Enabled`).
3. Tarayıcıdan **http://192.168.1.100/** adresini açın.
4. İsteğe bağlı: ST-LINK sanal COM portunu (**USART3, 115200 8N1**) bir seri terminalle açarsanız açılış mesajlarını, IP adresini, link durumunu ve LED komutlarını görürsünüz.

### HTTP API

| Metod | Yol | Açıklama |
|---|---|---|
| GET | `/` | Web arayüzü |
| GET | `/api/status` | Sistem, LED ve task durumu (JSON) |
| POST | `/api/led?id=1&state=toggle` | `id`: 1 = LD1, 2 = LD2 · `state`: `on`, `off`, `toggle` |
| POST | `/api/load?value=30` | LoadGen yükü, %0–90 |

Örnek: `curl -X POST "http://192.168.1.100/api/led?id=2&state=on"`

## 4. Mimari

```
                      ┌──────────────────────────── FreeRTOS ───────────────────────────┐
 Tarayıcı ──HTTP──▶   │ HttpServer (netconn, port 80) ──▶ Monitor_GetSnapshot() ──▶ JSON │
 (1 sn polling)       │        │                                   ▲                    │
                      │        ├──▶ Led_Set/Toggle (LD1, LD2)      │ her 1 sn            │
                      │        └──▶ App_SetLoad ──▶ LoadGen        Monitor task          │
                      │                                (uxTaskGetSystemState + DWT)      │
                      │ tcpip_thread / EthIf / EthLink (LwIP + LAN8742 PHY, RMII)        │
                      │ Heartbeat (LD3)   defaultTask (MX_LWIP_Init → App_Start)          │
                      └──────────────────────────────────────────────────────────────────┘
```

| Task | Öncelik | Görev |
|---|---|---|
| `tcpip_thread` | High (40) | LwIP çekirdeği (CubeMX) |
| `EthIf` / `EthLink` | CubeMX | Ethernet RX ve PHY link takibi (CubeMX) |
| `Monitor` | AboveNormal (32) | Her 1 sn'de task istatistiklerini örnekler |
| `HttpServer` | Normal (24) | Web sunucusu |
| `defaultTask` | Normal (24) | LwIP'i başlatır, uygulama task'larını oluşturur |
| `Heartbeat` | BelowNormal (16) | LD3'ü yakıp söndürür, link değişimini loglar |
| `LoadGen` | Low (8) | Ayarlanabilir yapay CPU yükü |

**CPU yüzdesi nasıl hesaplanıyor?** FreeRTOS run-time stats sayacı olarak Cortex-M7 **DWT çevrim sayacı** (`DWT->CYCCNT`) kullanılır, ek bir timer gerekmez. Monitor task'ı her saniye `uxTaskGetSystemState()` çağırır ve iki örnek arasındaki farktan task başına **anlık** CPU kullanımını hesaplar (açılıştan beri ortalama değil). Toplam CPU yükü `100 − IDLE%` olarak gösterilir.

### Dosyalar

| Dosya | İçerik |
|---|---|
| `.project`, `.cproject` | STM32CubeIDE proje dosyaları (Debug/Release, STM32H723ZGTx, FPU fpv5-d16 hard) |
| `STM32H7_Nucleo_v1.ioc` | CubeMX yapılandırması (pinler, saat, ETH, FreeRTOS, LwIP, USART3) |
| `STM32H723ZGTX_FLASH.ld` | Linker script; Ethernet DMA bölümleri (`.lwip_sec`) eklenmiş |
| `Core/Src/app_main.c` | Uygulama başlangıcı, UART log, Heartbeat ve LoadGen task'ları |
| `Core/Src/task_monitor.c` | Run-time stats sayacı (DWT) ve task örnekleyici |
| `Core/Src/http_server.c` | HTTP sunucusu ve JSON API |
| `Core/Src/led_control.c` | LD1/LD2/LD3 sürücüsü |
| `Core/Src/web_page.c` | Gömülü HTML (**otomatik üretilir**) |
| `web/index.html` | Web arayüzünün kaynağı |
| `tools/html2c.py` | `web/index.html` → `Core/Src/web_page.c` dönüştürücü |
| `Core/Src/freertos.c` | CubeMX dosyası; `USER CODE` bölümlerinde uygulama çağrıları var |
| `LWIP/Target/lwipopts.h` | CubeMX dosyası; `USER CODE 1` bölümünde H723'e özel LwIP ayarları var |

**Web sayfasını değiştirmek için:** `web/index.html`'i düzenleyin, `python3 tools/html2c.py` komutunu çalıştırın ve projeyi yeniden derleyin.

## 5. CubeMX yapılandırma özeti

| Ayar | Değer |
|---|---|
| Saat | HSE 8 MHz bypass (ST-LINK MCO) → PLL1 → **SYSCLK 400 MHz**, HCLK 200 MHz, APB'ler 100 MHz |
| Cortex-M7 | I-Cache **açık**, D-Cache **kapalı**, MPU: arka plan bölgesi + D2 SRAM (0x30000000, 32 KB) non-cacheable |
| ETH | RMII: PA1, PA2, PA7, PC1, PC4, PC5, PB13, PG11, PG13 · ETH IRQ önceliği 5 |
| LwIP | statik IP 192.168.1.100, PHY sürücüsü LAN8742 |
| FreeRTOS | CMSIS_V2, heap 64 KB, `USE_TRACE_FACILITY=1`, `GENERATE_RUN_TIME_STATS=1` |
| HAL timebase | TIM6 (SysTick FreeRTOS'a bırakıldı) |
| GPIO | PB0 = LD1_GREEN, PE1 = LD2_YELLOW, PB14 = LD3_RED (çıkış), PC13 = B1_USER (giriş) |
| USART3 | PD8/PD9, 115200 8N1 (ST-LINK VCP) |

### Neden D-Cache kapalı?

H7'de Ethernet DMA ile CPU önbelleğinin tutarlı kalması için LwIP heap'inin non-cacheable bir bölgede olması gerekir. H723'te D2 SRAM yalnızca 32 KB'tır ve DMA descriptor'ları ile RX havuzu bunun ~19 KB'ını zaten kullanır. Basit ve güvenilir olması için D-Cache kapalı tutuldu; bu uygulama için performans fazlasıyla yeterli. D-Cache'i açmak isterseniz LwIP heap'ini MPU ile non-cacheable yapılmış bir bölgeye (ör. RAM_D1'in bir kısmı) taşımanız gerekir.

## 6. Üretim sonrası kontrol listesi

`.ioc` elle hazırlandı. Farklı CubeMX sürümlerinde bazı ayarlar varsayılana dönebilir. **İlk Generate'ten önce/sonra** şunları kontrol edin:

1. **Clock Configuration** sekmesinde kırmızı hata olmamalı. Varsa: *RCC → Parameter Settings → Power Regulator Voltage Scale* = **Scale 1** (400 MHz için) veya **Scale 0** (550 MHz için). İsterseniz *Resolve Clock Issues*'a basın.
2. **Middleware → LWIP → Platform Settings**: *Driver_PHY* = **LAN8742**.
3. **Middleware → LWIP → General Settings**: `LWIP_DHCP` Disabled ve IP adresi doğru.
4. **Middleware → FREERTOS → Config parameters**: `TOTAL_HEAP_SIZE = 65536`, `USE_TRACE_FACILITY = Enabled`, `GENERATE_RUN_TIME_STATS = Enabled`.
5. **System Core → NVIC**: *Ethernet global interrupt* etkin, öncelik **5** (≥ `LIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`).
6. **System Core → SYS**: *Timebase Source* = **TIM6**.
7. Generate sonrası:
   - `STM32H723ZGTX_FLASH.ld` içinde `.lwip_sec` bölümü duruyor olmalı. CubeMX mevcut linker script'in üzerine yazmaz; yazarsa bu depodaki hâlini geri alın (`git checkout STM32H723ZGTX_FLASH.ld`).
   - `Core/Src/freertos.c` içinde `App_PreKernelInit();` ve `App_Start();` çağrıları duruyor olmalı.
   - `LWIP/Target/lwipopts.h` en altındaki `USER CODE BEGIN 1` bölümü duruyor olmalı. Kaybolursa derleyici `LWIP_RAM_HEAP_POINTER` uyarısı verir.

## 7. Sorun giderme

| Belirti | Olası sebep / çözüm |
|---|---|
| Ping yok, LD3 hızlı yanıp sönüyor | Ethernet link yok: kablo/switch, Platform Settings'te PHY = LAN8742 |
| Link var ama ping yok | IP/subnet uyumsuz; bilgisayarın IP'sini 192.168.1.x yapın |
| Açılışta HardFault | `lwipopts.h` USER CODE 1 bölümü kayıp (`LWIP_RAM_HEAP_POINTER`) veya linker'da `.lwip_sec` yok |
| Derleme: `stm32h7xx_hal.h` / `FreeRTOS.h` bulunamadı | Kod henüz üretilmedi: `.ioc`'yi açıp **Generate Code** yapın |
| Derleme: `huart3` tanımsız | USART3 *Asynchronous* modda etkin değil |
| Tüm task'ların CPU'su %0 | FreeRTOS'ta `GENERATE_RUN_TIME_STATS` / `USE_TRACE_FACILITY` kapalı |
| `defaultTask`/`HttpServer` stack'i kırmızı | Task stack'ini artırın (`freertos.c` / `http_server.c`) |
