/**
 * @file    task_monitor.h
 * @brief   FreeRTOS task istatistiklerini periyodik olarak örnekleyen modül.
 *
 * "Monitor" task'ı her MON_PERIOD_MS'de uxTaskGetSystemState() çağırır,
 * iki örnek arasındaki çalışma süresi farkından her task'ın anlık CPU
 * yüzdesini hesaplar ve sonucu bir snapshot'a koyar. HTTP sunucusu bu
 * snapshot'ı Monitor_GetSnapshot() ile kopyalayıp JSON olarak gönderir.
 */
#ifndef TASK_MONITOR_H
#define TASK_MONITOR_H

#include "codegen_check.h"

#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MON_MAX_TASKS   24U
#define MON_PERIOD_MS   1000U

typedef struct
{
  char     name[configMAX_TASK_NAME_LEN];
  uint32_t number;            /* FreeRTOS task numarası (oluşturulma sırası) */
  char     state;             /* 'R'unning, 'Y' ready, 'B'locked, 'S'uspended, 'D'eleted */
  uint32_t priority;          /* anlık öncelik (priority inheritance dahil) */
  uint32_t base_priority;
  uint32_t stack_free_words;  /* stack high-water mark (word) */
  uint32_t cpu_permille;      /* son periyottaki CPU kullanımı (binde) */
  uint32_t runtime_ms;        /* toplam çalışma süresi (ms) */
} mon_task_info_t;

typedef struct
{
  uint32_t        sample_id;
  uint32_t        uptime_s;
  uint32_t        cpu_load_permille;  /* 1000 - IDLE */
  uint32_t        heap_free;
  uint32_t        heap_min_free;
  uint32_t        heap_total;
  uint32_t        task_count;
  mon_task_info_t tasks[MON_MAX_TASKS];
} mon_snapshot_t;

/** Monitor task'ını oluşturur. Scheduler çalışırken veya öncesinde çağrılabilir. */
void Monitor_Start(void);

/** Son snapshot'ın kopyasını verir (thread-safe). */
void Monitor_GetSnapshot(mon_snapshot_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TASK_MONITOR_H */
