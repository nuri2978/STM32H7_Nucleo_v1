/**
 * @file    task_monitor.c
 * @brief   FreeRTOS run-time istatistikleri + task durum örnekleyici.
 *
 * Gerekli FreeRTOS ayarları (CubeMX > Middleware > FREERTOS > Config parameters):
 *   configUSE_TRACE_FACILITY        = 1
 *   configGENERATE_RUN_TIME_STATS   = 1
 *
 * Çalışma süresi sayacı olarak Cortex-M7 DWT->CYCCNT (CPU saat çevrimi)
 * kullanılır; ek bir timer gerekmez. 32-bit sayaç 400 MHz'de ~10.7 sn'de
 * taşar, ancak her 1 sn'de örnek alıp işaretsiz fark hesapladığımız için
 * taşma sonuçları bozmaz. Toplam süreler 64-bit olarak burada biriktirilir.
 */
#include "task_monitor.h"

#include <string.h>
#include <stdbool.h>
#include "main.h"
#include "semphr.h"
#include "cmsis_os.h"

/* FreeRTOS 10.3.x bu makroyu yalnızca tasks.c içinde tanımlar */
#ifndef configIDLE_TASK_NAME
#define configIDLE_TASK_NAME "IDLE"
#endif

#if (configUSE_TRACE_FACILITY != 1) || (configGENERATE_RUN_TIME_STATS != 1)
#error "CubeMX FREERTOS ayarlarinda USE_TRACE_FACILITY ve GENERATE_RUN_TIME_STATS etkin olmali"
#endif

/* -------------------------------------------------------------------------
 * Run-time stats saat kaynağı (FreeRTOSConfig.h'de CubeMX tarafından
 * portCONFIGURE_TIMER_FOR_RUN_TIMER_STATS / portGET_RUN_TIME_COUNTER_VALUE
 * makrolarına bağlanır). freertos.c'deki __weak versiyonları ezer.
 * ------------------------------------------------------------------------- */
void configureTimerForRunTimeStats(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;  /* DWT'yi aç */
  DWT->LAR = 0xC5ACCE55U;                          /* Cortex-M7: DWT kilidini aç */
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

unsigned long getRunTimeCounterValue(void)
{
  return DWT->CYCCNT;
}

/* ------------------------------------------------------------------------- */

typedef struct
{
  UBaseType_t number;
  uint32_t    last_counter;
  uint64_t    total_cycles;
} mon_hist_t;

static TaskStatus_t      s_raw[MON_MAX_TASKS];
static mon_hist_t        s_hist[MON_MAX_TASKS];
static mon_hist_t        s_hist_new[MON_MAX_TASKS];
static uint32_t          s_hist_count;
static uint32_t          s_prev_total;
static bool              s_have_prev;

static mon_snapshot_t    s_work;     /* Monitor task'ının çalışma kopyası */
static mon_snapshot_t    s_snap;     /* paylaşılan, mutex ile korunan kopya */
static SemaphoreHandle_t s_mutex;

static char state_to_char(eTaskState st)
{
  switch (st)
  {
    case eRunning:   return 'R';
    case eReady:     return 'Y';
    case eBlocked:   return 'B';
    case eSuspended: return 'S';
    case eDeleted:   return 'D';
    default:         return '?';
  }
}

static const mon_hist_t *hist_find(UBaseType_t number)
{
  for (uint32_t i = 0; i < s_hist_count; i++)
  {
    if (s_hist[i].number == number) return &s_hist[i];
  }
  return NULL;
}

static void sort_by_number(TaskStatus_t *arr, UBaseType_t n)
{
  for (UBaseType_t i = 1; i < n; i++)
  {
    TaskStatus_t key = arr[i];
    UBaseType_t j = i;
    while (j > 0 && arr[j - 1].xTaskNumber > key.xTaskNumber)
    {
      arr[j] = arr[j - 1];
      j--;
    }
    arr[j] = key;
  }
}

static void monitor_sample(void)
{
  uint32_t total = 0;
  UBaseType_t n = uxTaskGetSystemState(s_raw, MON_MAX_TASKS, &total);
  uint32_t cycles_per_ms = SystemCoreClock / 1000U;
  if (cycles_per_ms == 0U) cycles_per_ms = 1U;

  uint32_t dtotal = s_have_prev ? (uint32_t)(total - s_prev_total) : 0U;
  uint32_t idle_pm = 0;

  sort_by_number(s_raw, n);

  for (UBaseType_t i = 0; i < n; i++)
  {
    const TaskStatus_t *t = &s_raw[i];
    mon_task_info_t    *m = &s_work.tasks[i];
    const mon_hist_t   *h = hist_find(t->xTaskNumber);
    uint32_t counter = (uint32_t)t->ulRunTimeCounter;
    uint32_t delta;
    uint64_t acc;

    if (h != NULL)
    {
      delta = counter - h->last_counter;     /* taşmaya dayanıklı */
      acc   = h->total_cycles + delta;
    }
    else
    {
      delta = 0;                             /* yeni görülen task */
      acc   = counter;
    }

    s_hist_new[i].number       = t->xTaskNumber;
    s_hist_new[i].last_counter = counter;
    s_hist_new[i].total_cycles = acc;

    strncpy(m->name, t->pcTaskName, sizeof(m->name) - 1U);
    m->name[sizeof(m->name) - 1U] = '\0';
    m->number           = (uint32_t)t->xTaskNumber;
    m->state            = state_to_char(t->eCurrentState);
    m->priority         = (uint32_t)t->uxCurrentPriority;
    m->base_priority    = (uint32_t)t->uxBasePriority;
    m->stack_free_words = (uint32_t)t->usStackHighWaterMark;
    m->runtime_ms       = (uint32_t)(acc / cycles_per_ms);

    if (dtotal > 0U)
    {
      if (delta > dtotal) delta = dtotal;
      m->cpu_permille = (uint32_t)(((uint64_t)delta * 1000U) / dtotal);
    }
    else
    {
      m->cpu_permille = 0;
    }

    if (strcmp(m->name, configIDLE_TASK_NAME) == 0)
    {
      idle_pm = m->cpu_permille;
    }
  }

  memcpy(s_hist, s_hist_new, n * sizeof(mon_hist_t));
  s_hist_count = n;
  s_prev_total = total;
  s_have_prev  = true;

  s_work.sample_id++;
  s_work.task_count        = n;
  s_work.uptime_s          = (uint32_t)(xTaskGetTickCount() / configTICK_RATE_HZ);
  s_work.cpu_load_permille = (dtotal > 0U) ? (1000U - (idle_pm > 1000U ? 1000U : idle_pm)) : 0U;
  s_work.heap_free         = (uint32_t)xPortGetFreeHeapSize();
  s_work.heap_min_free     = (uint32_t)xPortGetMinimumEverFreeHeapSize();
  s_work.heap_total        = (uint32_t)configTOTAL_HEAP_SIZE;

  xSemaphoreTake(s_mutex, portMAX_DELAY);
  memcpy(&s_snap, &s_work, sizeof(s_snap));
  xSemaphoreGive(s_mutex);
}

static void MonitorTask(void *argument)
{
  (void)argument;
  TickType_t last = xTaskGetTickCount();

  for (;;)
  {
    monitor_sample();
    vTaskDelayUntil(&last, pdMS_TO_TICKS(MON_PERIOD_MS));
  }
}

void Monitor_Start(void)
{
  if (s_mutex != NULL) return;
  s_mutex = xSemaphoreCreateMutex();
  configASSERT(s_mutex != NULL);

  /* Yüksek öncelik: örnekleme periyodu düzenli olsun */
  BaseType_t ok = xTaskCreate(MonitorTask, "Monitor", 1024, NULL,
                              (UBaseType_t)osPriorityAboveNormal, NULL);
  configASSERT(ok == pdPASS);
  (void)ok;
}

void Monitor_GetSnapshot(mon_snapshot_t *out)
{
  if (out == NULL) return;
  if (s_mutex == NULL)
  {
    memset(out, 0, sizeof(*out));
    return;
  }
  xSemaphoreTake(s_mutex, portMAX_DELAY);
  memcpy(out, &s_snap, sizeof(*out));
  xSemaphoreGive(s_mutex);
}
