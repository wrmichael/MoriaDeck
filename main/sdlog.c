// Errors and warnings go to the card: moriadeck/log.txt.
//
// Every ESP_LOGE / ESP_LOGW line from any part of the firmware (and every line the game logs with
// plat_log) is appended to the file, with the time since start. Lines from before the card is mounted
// wait in memory and are written once it is. The log starts each run with the reason for the last
// restart, so a crash or watchdog shows up. At 512 kB the file becomes log.old.txt and a new one starts.
// The web page offers it at /log.txt. Card writes use open/write/close (never stdio FILE: see MultiDeck).
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_app_desc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "plat.h"
#include "sdlog.h"

#define PENDING 8192
static char s_pending[PENDING];
static int s_plen;
static bool s_card;
static char s_path[64], s_old[64];
static vprintf_like_t s_prev;
static SemaphoreHandle_t s_mx;
static volatile bool s_inside;           // no logging about logging

static void write_card(const char *s, int n)
{
    int fd = open(s_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    write(fd, s, n);
    off_t size = lseek(fd, 0, SEEK_END);
    close(fd);
    if (size > 512 * 1024) { unlink(s_old); rename(s_path, s_old); }
}

static void add(const char *line, int n)
{
    if (s_inside || !s_mx) return;
    if (xSemaphoreTake(s_mx, pdMS_TO_TICKS(50)) != pdTRUE) return;
    s_inside = true;
    if (s_card) write_card(line, n);
    else if (s_plen + n < PENDING) { memcpy(s_pending + s_plen, line, n); s_plen += n; }
    s_inside = false;
    xSemaphoreGive(s_mx);
}

static int tee(const char *fmt, va_list ap)
{
    va_list ap2;
    va_copy(ap2, ap);
    int r = s_prev ? s_prev(fmt, ap) : vprintf(fmt, ap);
    // ESP-IDF log lines start with the level letter: "E (1234) tag: ..." (colour codes first, if any)
    char line[300];
    int n = vsnprintf(line, sizeof line, fmt, ap2);
    va_end(ap2);
    if (n <= 0) return r;
    if (n > (int)sizeof line - 2) { n = sizeof line - 2; line[n++] = '\n'; line[n] = 0; }
    const char *p = line;
    if (*p == '\033') { while (*p && *p != 'm') p++; if (*p) p++; }
    if ((p[0] == 'E' || p[0] == 'W') && p[1] == ' ' && p[2] == '(') {
        // drop colour codes
        char clean[300];
        int k = 0;
        for (const char *c = p; *c && k < (int)sizeof clean - 1; c++) {
            if (*c == '\033') { while (*c && *c != 'm') c++; continue; }
            clean[k++] = *c;
        }
        clean[k] = 0;
        add(clean, k);
    }
    return r;
}

void plat_log(char level, const char *fmt, ...)
{
    char b[240], line[280];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (level == 'E') ESP_LOGE("game", "%s", b);            // goes to the card through tee()
    else if (level == 'W') ESP_LOGW("game", "%s", b);
    else {
        ESP_LOGI("game", "%s", b);
        int n = snprintf(line, sizeof line, "I (%lu) game: %s\n", (unsigned long)(esp_timer_get_time() / 1000), b);
        add(line, n);
    }
}

static const char *reset_reason(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "restart by software";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: return "CRASH (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "CRASH (task watchdog)";
    case ESP_RST_WDT: return "CRASH (watchdog)";
    case ESP_RST_BROWNOUT: return "power dip (brownout)";
    case ESP_RST_DEEPSLEEP: return "wake from sleep";
    case ESP_RST_EXT: return "reset pin";
    default: return "other";
    }
}

void sdlog_start(void)
{
    s_mx = xSemaphoreCreateMutex();
    s_prev = esp_log_set_vprintf(tee);
    char b[160];
    int n = snprintf(b, sizeof b, "\n=== MoriaDeck %s started; last restart: %s ===\n", esp_app_get_description()->version, reset_reason());
    add(b, n);
}

void sdlog_card_ready(const char *dir)
{
    snprintf(s_path, sizeof s_path, "%s/log.txt", dir);
    snprintf(s_old, sizeof s_old, "%s/log.old.txt", dir);
    if (xSemaphoreTake(s_mx, portMAX_DELAY) != pdTRUE) return;
    s_card = true;
    if (s_plen) write_card(s_pending, s_plen);
    s_plen = 0;
    xSemaphoreGive(s_mx);
}

void sdlog_card_gone(void) { s_card = false; }
