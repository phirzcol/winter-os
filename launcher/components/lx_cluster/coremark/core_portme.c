/*
 * EEMBC CoreMark 1.0 FreeRTOS port for lx_cluster (ESP32-P4 & ESP32-S31).
 */
#include "coremark.h"
#include "lx_cluster.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *CM_TAG = "lx_coremark";

#if VALIDATION_RUN
volatile ee_s32 seed1_volatile = 0x3415;
volatile ee_s32 seed2_volatile = 0x3415;
volatile ee_s32 seed3_volatile = 0x66;
#endif
#if PERFORMANCE_RUN
volatile ee_s32 seed1_volatile = 0x0;
volatile ee_s32 seed2_volatile = 0x0;
volatile ee_s32 seed3_volatile = 0x66;
#endif
#if PROFILE_RUN
volatile ee_s32 seed1_volatile = 0x8;
volatile ee_s32 seed2_volatile = 0x8;
volatile ee_s32 seed3_volatile = 0x8;
#endif
volatile ee_s32 seed4_volatile = 0;
volatile ee_s32 seed5_volatile = 0;

ee_u32 default_num_contexts = 2;

/* Parsed results from the active CoreMark run */
static double   s_iter_per_sec;
static uint32_t s_total_iters;
static uint32_t s_elapsed_ms;
static uint16_t s_crclist, s_crcmat, s_crcstate, s_crcfinal;
static int      s_official_valid;
static int      s_crc_errors;
static int      s_next_core;

static uint64_t s_start_us, s_stop_us;
static SemaphoreHandle_t s_cm_lock;

void start_time(void) { s_start_us = (uint64_t)esp_timer_get_time(); }
void stop_time(void)
{
    s_stop_us = (uint64_t)esp_timer_get_time();
    s_elapsed_ms = (uint32_t)((s_stop_us - s_start_us) / 1000ULL);
}
CORE_TICKS get_time(void) { return (CORE_TICKS)((s_stop_us - s_start_us) / 1000ULL); }
secs_ret time_in_secs(CORE_TICKS ticks) { return (secs_ret)ticks / 1000.0; }

int ee_printf(const char *fmt, ...)
{
    static char line[224];
    static size_t n;
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    for (const char *p = buf; *p; p++) {
        if (*p != '\n' && n < sizeof(line) - 1) {
            line[n++] = *p;
            continue;
        }
        if (*p != '\n') continue;
        line[n] = 0;
        n = 0;

        if (!strncmp(line, "Iterations/Sec", 14)) {
            const char *v = strchr(line, ':');
            if (v) sscanf(v + 1, "%lf", &s_iter_per_sec);
        } else if (!strncmp(line, "Iterations ", 11)) {
            const char *v = strchr(line, ':');
            unsigned long it = 0;
            if (v && sscanf(v + 1, "%lu", &it) == 1) s_total_iters = (uint32_t)it;
        } else if (strstr(line, "Correct operation validated")) {
            s_official_valid = 1;
        } else if (strstr(line, "ERROR! list crc") || strstr(line, "ERROR! matrix crc") ||
                   strstr(line, "ERROR! state crc")) {
            s_crc_errors++;
        } else if (strstr(line, "crclist")) {
            const char *v = strchr(line, ':');
            unsigned x = 0;
            if (v && sscanf(v + 1, "%x", &x) == 1) s_crclist = (uint16_t)x;
        } else if (strstr(line, "crcmatrix")) {
            const char *v = strchr(line, ':');
            unsigned x = 0;
            if (v && sscanf(v + 1, "%x", &x) == 1) s_crcmat = (uint16_t)x;
        } else if (strstr(line, "crcstate")) {
            const char *v = strchr(line, ':');
            unsigned x = 0;
            if (v && sscanf(v + 1, "%x", &x) == 1) s_crcstate = (uint16_t)x;
        } else if (strstr(line, "crcfinal")) {
            const char *v = strchr(line, ':');
            unsigned x = 0;
            if (v && sscanf(v + 1, "%x", &x) == 1) s_crcfinal = (uint16_t)x;
        }
    }
    return len;
}

void portable_init(core_portable *p, int *argc, char *argv[])
{
    (void)argc;
    (void)argv;
    p->portable_id = 1;
    p->done_sem = NULL;
}

void portable_fini(core_portable *p)
{
    p->portable_id = 0;
}

static void cm_ctx_task(void *arg)
{
    core_results *res = (core_results *)arg;
    iterate(res);
    if (res->port.done_sem) xSemaphoreGive((SemaphoreHandle_t)res->port.done_sem);
    vTaskDelete(NULL);
}

ee_u8 core_start_parallel(core_results *res)
{
    /* Context 0 on Core 1, Context 1 on Core 0, internal SRAM stack */
    int core = (s_next_core++ & 1) ^ 1;
    SemaphoreHandle_t sem = xSemaphoreCreateBinary();
    res->port.done_sem = sem;
    if (!sem) return 0;
    if (xTaskCreatePinnedToCore(cm_ctx_task, "cm_ctx", 8192, res, tskIDLE_PRIORITY + 1, NULL, core) != pdPASS) {
        vSemaphoreDelete(sem);
        res->port.done_sem = NULL;
        return 0;
    }
    return 1;
}

ee_u8 core_stop_parallel(core_results *res)
{
    SemaphoreHandle_t sem = (SemaphoreHandle_t)res->port.done_sem;
    if (sem) {
        xSemaphoreTake(sem, portMAX_DELAY);
        vSemaphoreDelete(sem);
        res->port.done_sem = NULL;
    }
    return 1;
}

/* Forward declaration of CoreMark's renamed main() */
extern int lx_coremark_main(int argc, char *argv[]);

typedef struct {
    uint32_t          threads;
    uint32_t          iterations;
    SemaphoreHandle_t done;
} cm_driver_t;

static void cm_driver_task(void *arg)
{
    cm_driver_t *d = (cm_driver_t *)arg;

    /* Temporarily detach IDLE tasks from TWDT if subscribed so a 10s 100% CPU run
     * does not trigger spurious idle-starvation watchdog warnings. */
    TaskHandle_t idle0 = xTaskGetIdleTaskHandleForCore(0);
    TaskHandle_t idle1 = xTaskGetIdleTaskHandleForCore(1);
    bool resub0 = (idle0 && esp_task_wdt_status(idle0) == ESP_OK);
    bool resub1 = (idle1 && esp_task_wdt_status(idle1) == ESP_OK);
    if (resub0) esp_task_wdt_delete(idle0);
    if (resub1) esp_task_wdt_delete(idle1);

    s_iter_per_sec   = 0.0;
    s_total_iters    = 0;
    s_elapsed_ms     = 0;
    s_crclist        = 0;
    s_crcmat         = 0;
    s_crcstate       = 0;
    s_crcfinal       = 0;
    s_official_valid = 0;
    s_crc_errors     = 0;
    s_next_core      = 0;

    seed1_volatile       = 0x0;
    seed2_volatile       = 0x0;
    seed3_volatile       = 0x66;
    seed4_volatile       = (ee_s32)d->iterations;
    seed5_volatile       = 0;
    default_num_contexts = (d->threads == 1) ? 1 : 2;

    char *argv[] = { "coremark", NULL };
    lx_coremark_main(1, argv);

    if (resub0) esp_task_wdt_add(idle0);
    if (resub1) esp_task_wdt_add(idle1);

    xSemaphoreGive(d->done);
    vTaskDelete(NULL);
}

int lx_cluster_run_coremark(const lx_coremark_req_t *req, lx_coremark_resp_t *resp)
{
    if (!resp) return -1;
    if (!s_cm_lock) s_cm_lock = xSemaphoreCreateMutex();
    if (!s_cm_lock) return -6;

    xSemaphoreTake(s_cm_lock, portMAX_DELAY);

    uint32_t threads = (req && req->threads >= 1 && req->threads <= 2) ? req->threads : 2;
    uint32_t iters   = req ? req->iterations : 0;

    cm_driver_t drv = {
        .threads    = threads,
        .iterations = iters,
        .done       = xSemaphoreCreateBinary(),
    };
    if (!drv.done) {
        xSemaphoreGive(s_cm_lock);
        return -6;
    }

    /* CoreMark allocates TOTAL_DATA_SIZE * MULTITHREAD (4000 B) on stack_memblock */
    if (xTaskCreatePinnedToCore(cm_driver_task, "cm_drv", 12288, &drv, tskIDLE_PRIORITY + 2, NULL, 1) != pdPASS) {
        vSemaphoreDelete(drv.done);
        xSemaphoreGive(s_cm_lock);
        return -6;
    }
    xSemaphoreTake(drv.done, portMAX_DELAY);
    vSemaphoreDelete(drv.done);

    memset(resp, 0, sizeof(*resp));
    /* valid = 1: official >=10s EEMBC pass; 2: quick run with all 3 CRCs verified; 0: fail */
    if (s_official_valid) resp->valid = 1;
    else if (s_crc_errors == 0 && s_crclist == 0xe714 && s_crcmat == 0x1fd7 && s_crcstate == 0x8e3a)
        resp->valid = 2;
    else
        resp->valid = 0;

    resp->iterations   = s_total_iters;
    resp->threads      = default_num_contexts;
    resp->elapsed_ms   = s_elapsed_ms;
    resp->iter_per_sec = (float)s_iter_per_sec;
    resp->crc_list     = s_crclist;
    resp->crc_matrix   = s_crcmat;
    resp->crc_state    = s_crcstate;
    resp->crc_final    = s_crcfinal;

    ESP_LOGI(CM_TAG, "CoreMark (%uT, %lu it, %.2fs): %.1f iter/s crc=%04x valid=%u",
             (unsigned)resp->threads, (unsigned long)resp->iterations,
             resp->elapsed_ms / 1000.0f, resp->iter_per_sec,
             (unsigned)resp->crc_final, (unsigned)resp->valid);

    xSemaphoreGive(s_cm_lock);
    return 0;
}
