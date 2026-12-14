/**
 * @file    http_server.c
 * @brief   LwIP netconn API ile HTTP/1.1 sunucusu.
 *
 * Tek bir task bağlantıları sırayla işler. Her yanıt "Connection: close"
 * ile gönderilir; tarayıcı her 1 sn'de /api/status'u yoklar (polling).
 * Veri gönderimi NETCONN_COPY ile yapılır (Flash'taki HTML'i doğrudan DMA'ya
 * vermek yerine LwIP heap'ine kopyalanır).
 */
#include "http_server.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdbool.h>

#include "main.h"
#include "cmsis_os.h"
#include "FreeRTOS.h"
#include "task.h"

#include "lwip/opt.h"
#include "lwip/api.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"

#include "app_main.h"
#include "led_control.h"
#include "task_monitor.h"
#include "web_page.h"

#if defined(LWIP_RAM_HEAP_POINTER)
#warning "LWIP_RAM_HEAP_POINTER tanimli! STM32H723'te D2 SRAM sadece 32KB; lwipopts.h USER CODE 1 bolumunu kontrol edin (README)."
#endif

extern struct netif gnetif;

#define HTTP_REQ_MAX       512U
#define HTTP_JSON_MAX      4096U
#define HTTP_RECV_TMO_MS   3000

static char           s_req[HTTP_REQ_MAX];
static char           s_json[HTTP_JSON_MAX];
static mon_snapshot_t s_snap;

/* ------------------------------------------------------------------------- */
/* Yardımcılar                                                               */
/* ------------------------------------------------------------------------- */

typedef struct
{
  char  *buf;
  size_t cap;
  size_t len;
} jbuf_t;

static void jb_printf(jbuf_t *jb, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void jb_printf(jbuf_t *jb, const char *fmt, ...)
{
  if (jb->len >= jb->cap - 1U) return;
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(jb->buf + jb->len, jb->cap - jb->len, fmt, ap);
  va_end(ap);
  if (n < 0) return;
  jb->len += (size_t)n;
  if (jb->len > jb->cap - 1U) jb->len = jb->cap - 1U;   /* kesildi */
}

/* Task isimleri JSON'a güvenli yazılsın ("  \  ve kontrol karakterleri) */
static void jb_string(jbuf_t *jb, const char *s)
{
  jb_printf(jb, "\"");
  for (; *s != '\0'; s++)
  {
    char c = *s;
    if (c == '"' || c == '\\')      jb_printf(jb, "\\%c", c);
    else if ((unsigned char)c < 0x20) jb_printf(jb, "?");
    else                              jb_printf(jb, "%c", c);
  }
  jb_printf(jb, "\"");
}

/* "a=1&b=2" içinden anahtar değerini çıkarır */
static bool query_get(const char *query, const char *key, char *out, size_t out_len)
{
  if (query == NULL || out_len == 0U) return false;
  size_t klen = strlen(key);
  const char *p = query;

  while (*p != '\0')
  {
    if (strncmp(p, key, klen) == 0 && p[klen] == '=')
    {
      p += klen + 1U;
      size_t i = 0;
      while (*p != '\0' && *p != '&' && i < out_len - 1U)
      {
        out[i++] = *p++;
      }
      out[i] = '\0';
      return true;
    }
    p = strchr(p, '&');
    if (p == NULL) break;
    p++;
  }
  return false;
}

static void send_response(struct netconn *conn, const char *status,
                          const char *ctype, const char *body, size_t body_len)
{
  char hdr[256];
  int n = snprintf(hdr, sizeof(hdr),
                   "HTTP/1.1 %s\r\n"
                   "Content-Type: %s\r\n"
                   "Content-Length: %u\r\n"
                   "Cache-Control: no-store\r\n"
                   "Connection: close\r\n"
                   "\r\n",
                   status, ctype, (unsigned)body_len);
  if (n <= 0) return;

  netconn_write(conn, hdr, (size_t)n, NETCONN_COPY | (body_len ? NETCONN_MORE : 0));
  if (body_len > 0U)
  {
    netconn_write(conn, body, body_len, NETCONN_COPY);
  }
}

static void send_json(struct netconn *conn, const char *status, const jbuf_t *jb)
{
  send_response(conn, status, "application/json", jb->buf, jb->len);
}

static void send_error(struct netconn *conn, const char *status, const char *msg)
{
  jbuf_t jb = { s_json, sizeof(s_json), 0 };
  jb_printf(&jb, "{\"ok\":false,\"error\":");
  jb_string(&jb, msg);
  jb_printf(&jb, "}");
  send_json(conn, status, &jb);
}

/* ------------------------------------------------------------------------- */
/* JSON üreticiler                                                           */
/* ------------------------------------------------------------------------- */

static void json_leds(jbuf_t *jb)
{
  jb_printf(jb, "\"leds\":[%d,%d]", Led_Get(LED_USER) ? 1 : 0, Led_Get(LED_PE4) ? 1 : 0);
}

static void build_status_json(jbuf_t *jb)
{
  char ip[16];

  Monitor_GetSnapshot(&s_snap);
  ip4addr_ntoa_r(netif_ip4_addr(&gnetif), ip, sizeof(ip));

  jb_printf(jb,
            "{\"sample\":%lu,\"uptime\":%lu,\"cpu\":%lu,"
            "\"heapFree\":%lu,\"heapMin\":%lu,\"heapTotal\":%lu,"
            "\"ntask\":%lu,\"ip\":\"%s\",\"link\":%s,\"load\":%lu,\"clk\":%lu,",
            (unsigned long)s_snap.sample_id,
            (unsigned long)s_snap.uptime_s,
            (unsigned long)s_snap.cpu_load_permille,
            (unsigned long)s_snap.heap_free,
            (unsigned long)s_snap.heap_min_free,
            (unsigned long)s_snap.heap_total,
            (unsigned long)s_snap.task_count,
            ip,
            netif_is_link_up(&gnetif) ? "true" : "false",
            (unsigned long)App_GetLoad(),
            (unsigned long)(SystemCoreClock / 1000000U));

  json_leds(jb);
  jb_printf(jb, ",\"tasks\":[");

  for (uint32_t i = 0; i < s_snap.task_count && i < MON_MAX_TASKS; i++)
  {
    const mon_task_info_t *t = &s_snap.tasks[i];
    jb_printf(jb, "%s{\"id\":%lu,\"n\":", (i == 0U) ? "" : ",", (unsigned long)t->number);
    jb_string(jb, t->name);
    jb_printf(jb, ",\"s\":\"%c\",\"p\":%lu,\"bp\":%lu,\"c\":%lu,\"st\":%lu,\"rt\":%lu}",
              t->state,
              (unsigned long)t->priority,
              (unsigned long)t->base_priority,
              (unsigned long)t->cpu_permille,
              (unsigned long)t->stack_free_words,
              (unsigned long)t->runtime_ms);
  }
  jb_printf(jb, "]}");
}

/* ------------------------------------------------------------------------- */
/* İstek yönlendirme                                                         */
/* ------------------------------------------------------------------------- */

static void handle_led(struct netconn *conn, const char *query)
{
  char id_s[4], st_s[8];

  if (!query_get(query, "id", id_s, sizeof(id_s)) ||
      !query_get(query, "state", st_s, sizeof(st_s)))
  {
    send_error(conn, "400 Bad Request", "id ve state parametreleri gerekli");
    return;
  }

  int id = atoi(id_s);
  led_id_t led;
  if (id == 1)      led = LED_USER;
  else if (id == 2) led = LED_PE4;
  else
  {
    send_error(conn, "400 Bad Request", "id: 1 = MCU_LED_1 (PB14), 2 = PE4");
    return;
  }

  if (led == LED_USER)
  {
    App_LedWebTakeover();   /* durum göstergesini web'e bırak */
  }
  if (strcmp(st_s, "on") == 0 || strcmp(st_s, "1") == 0)        Led_Set(led, true);
  else if (strcmp(st_s, "off") == 0 || strcmp(st_s, "0") == 0)  Led_Set(led, false);
  else if (strcmp(st_s, "toggle") == 0)                         Led_Toggle(led);
  else
  {
    send_error(conn, "400 Bad Request", "state: on | off | toggle");
    return;
  }

  App_Log("[WEB] LED id=%d -> %s\r\n", id, Led_Get(led) ? "ON" : "OFF");

  jbuf_t jb = { s_json, sizeof(s_json), 0 };
  jb_printf(&jb, "{\"ok\":true,");
  json_leds(&jb);
  jb_printf(&jb, "}");
  send_json(conn, "200 OK", &jb);
}

static void handle_load(struct netconn *conn, const char *query)
{
  char v[6];
  if (!query_get(query, "value", v, sizeof(v)))
  {
    send_error(conn, "400 Bad Request", "value parametresi gerekli");
    return;
  }
  int pct = atoi(v);
  if (pct < 0) pct = 0;
  App_SetLoad((uint32_t)pct);

  jbuf_t jb = { s_json, sizeof(s_json), 0 };
  jb_printf(&jb, "{\"ok\":true,\"load\":%lu}", (unsigned long)App_GetLoad());
  send_json(conn, "200 OK", &jb);
}

static void http_route(struct netconn *conn, char *req)
{
  /* İstek satırı: "<METHOD> <PATH>[?QUERY] HTTP/1.x" */
  char *method = req;
  char *path   = strchr(req, ' ');
  if (path == NULL)
  {
    send_error(conn, "400 Bad Request", "gecersiz istek");
    return;
  }
  *path++ = '\0';

  char *end = strpbrk(path, " \r\n");
  if (end != NULL) *end = '\0';

  char *query = strchr(path, '?');
  if (query != NULL) *query++ = '\0';

  bool is_get  = (strcmp(method, "GET") == 0);
  bool is_post = (strcmp(method, "POST") == 0);

  if (is_get && (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0))
  {
    send_response(conn, "200 OK", "text/html; charset=utf-8", web_index_html, web_index_html_len);
  }
  else if (is_get && strcmp(path, "/api/status") == 0)
  {
    jbuf_t jb = { s_json, sizeof(s_json), 0 };
    build_status_json(&jb);
    send_json(conn, "200 OK", &jb);
  }
  else if ((is_post || is_get) && strcmp(path, "/api/led") == 0)
  {
    handle_led(conn, query);
  }
  else if ((is_post || is_get) && strcmp(path, "/api/load") == 0)
  {
    handle_load(conn, query);
  }
  else if (is_get && strcmp(path, "/favicon.ico") == 0)
  {
    send_response(conn, "204 No Content", "image/x-icon", NULL, 0);
  }
  else if (!is_get && !is_post)
  {
    send_error(conn, "405 Method Not Allowed", "desteklenmeyen metod");
  }
  else
  {
    send_error(conn, "404 Not Found", "bulunamadi");
  }
}

static void http_serve(struct netconn *conn)
{
  struct netbuf *inbuf = NULL;

#if LWIP_SO_RCVTIMEO
  netconn_set_recvtimeout(conn, HTTP_RECV_TMO_MS);
#endif

  if (netconn_recv(conn, &inbuf) != ERR_OK || inbuf == NULL)
  {
    if (inbuf != NULL) netbuf_delete(inbuf);
    return;
  }

  /* İlk segmentteki istek satırı + başlıklar yeterli (gövde kullanılmıyor) */
  u16_t copied = netbuf_copy(inbuf, s_req, (u16_t)(sizeof(s_req) - 1U));
  s_req[copied] = '\0';
  netbuf_delete(inbuf);

  http_route(conn, s_req);
}

static void HttpServerTask(void *argument)
{
  (void)argument;

  struct netconn *listener = netconn_new(NETCONN_TCP);
  configASSERT(listener != NULL);

  if (netconn_bind(listener, IP_ADDR_ANY, HTTP_SERVER_PORT) != ERR_OK ||
      netconn_listen(listener) != ERR_OK)
  {
    App_Log("[HTTP] Port %d dinlenemedi!\r\n", HTTP_SERVER_PORT);
    netconn_delete(listener);
    vTaskDelete(NULL);
    return;
  }

  App_Log("[HTTP] Sunucu port %d'de dinliyor\r\n", HTTP_SERVER_PORT);

  for (;;)
  {
    struct netconn *conn = NULL;
    if (netconn_accept(listener, &conn) == ERR_OK && conn != NULL)
    {
      http_serve(conn);
      netconn_close(conn);
      netconn_delete(conn);
    }
  }
}

void HttpServer_Start(void)
{
  BaseType_t ok = xTaskCreate(HttpServerTask, "HttpServer", 1024, NULL,
                              (UBaseType_t)osPriorityNormal, NULL);
  configASSERT(ok == pdPASS);
  (void)ok;
}
