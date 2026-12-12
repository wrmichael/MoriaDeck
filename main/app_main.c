// MoriaDeck: a Moria-style 3D dungeon crawler for the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (the RigDeck
// board). Runs from MultiDeck (an app slot) or on its own.
//
//   core 1: the touch screen and the game (game/), drawn straight into the panel's frame buffers
//   core 0: Wi-Fi, the web server for browser players, sound, the asset download
//   card:   /sdcard/moriadeck/  moria.pak (pictures, fonts), save.dat, log.txt
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_task_wdt.h"
#include <unistd.h>
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdmmc_host.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "board.h"
#include "plat.h"
#include "gfx.h"
#include "ui.h"
#include "world.h"
#include "sdlog.h"
#include "net.h"
#include "app.h"
#include "multideck_return.h"

static const char *TAG = "moriadeck";
#define DIR "/sdcard/moriadeck"
static SemaphoreHandle_t s_lock;
static bool s_card;

void app_lock(void) { xSemaphoreTakeRecursive(s_lock, portMAX_DELAY); }
void app_unlock(void) { xSemaphoreGiveRecursive(s_lock); }

uint32_t plat_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
const char *plat_path(const char *name) { static char b[4][96]; static int k; k = (k + 1) & 3; snprintf(b[k], sizeof b[k], DIR "/%s", name); return b[k]; }

// ---- microSD card (as RigDeck / MultiDeck: SDMMC slot 0, 4-bit, powered from on-chip LDO 4) -----------------
static bool card_mount(void)
{
    static sdmmc_card_t *card;
    static sd_pwr_ctrl_handle_t pwr;
    esp_vfs_fat_sdmmc_mount_config_t mc = {.format_if_mount_failed = false, .max_files = 6, .allocation_unit_size = 16 * 1024};
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    if (!pwr) {
        sd_pwr_ctrl_ldo_config_t ldo = {.ldo_chan_id = 4};
        if (sd_pwr_ctrl_new_on_chip_ldo(&ldo, &pwr) != ESP_OK) return false;
    }
    host.pwr_ctrl_handle = pwr;
    const sdmmc_slot_config_t slot = {.cd = SDMMC_SLOT_NO_CD, .wp = SDMMC_SLOT_NO_WP, .width = 4, .flags = 0};
    esp_err_t e = esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &mc, &card);
    if (e != ESP_OK) { ESP_LOGW(TAG, "no microSD card (%s)", esp_err_to_name(e)); return false; }
    mkdir(DIR, 0755);
    return true;
}

bool plat_card_ok(void)
{
    if (!s_card) {
        s_card = card_mount();
        if (s_card) sdlog_card_ready(DIR);
    }
    return s_card;
}

// Card writes go through 4 kB of internal, DMA-capable RAM. On the first hardware run, almost every 32 kB piece
// written straight from PSRAM read back different (from +0x600, the pattern MultiDeck saw), while the same
// data written a second time was right: the card's DMA took the PSRAM data before it was all there.
int plat_write(int fd, const void *buf, int n)
{
    static uint8_t *bounce;
    static SemaphoreHandle_t mx;
    if (!mx) mx = xSemaphoreCreateMutex();
    if (!bounce) bounce = heap_caps_malloc(4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (!bounce || !mx) return write(fd, buf, n) == n ? n : -1;
    xSemaphoreTake(mx, portMAX_DELAY);
    const uint8_t *p = buf;
    int done = 0;
    while (done < n) {
        int k = n - done > 4096 ? 4096 : n - done;
        memcpy(bounce, p + done, k);
        if (write(fd, bounce, k) != k) { done = -1; break; }
        done += k;
    }
    xSemaphoreGive(mx);
    return done;
}

void plat_autosave(void)
{
    if (!s_card || !W.started || !W.pl[0].active) return;
    if (!game_save(plat_path("save.dat"))) ESP_LOGE(TAG, "could not save the game to the card");
}

// ---- settings (NVS namespace "moriadeck"; NVS is shared with RigDeck and MultiDeck and never erased) ---------
int plat_get_int(const char *key, int def)
{
    nvs_handle_t h;
    int32_t v = def;
    if (nvs_open("moriadeck", NVS_READONLY, &h) == ESP_OK) { nvs_get_i32(h, key, &v); nvs_close(h); }
    return (int)v;
}
void plat_set_int(const char *key, int v)
{
    nvs_handle_t h;
    if (nvs_open("moriadeck", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_i32(h, key, v);
    nvs_commit(h);
    nvs_close(h);
}
void plat_brightness(int pct) { board_backlight(pct); }

bool plat_multideck(void) { return multideck_present(); }
void plat_multideck_return(void) { multideck_return(); }

// ---- the screen ------------------------------------------------------------------------------------------------
// The screen: touch -> game -> draw -> flip. It is watched: the task watchdog reports (to the card's log) if a loop
// takes more than 10 s, and anything slow is logged with where the screen was.
static void screen_task(void *arg)
{
    ui_start(plat_ms());
    board_backlight(plat_get_int("bright", 80));
    esp_task_wdt_config_t wc = {.timeout_ms = 10000, .idle_core_mask = 0, .trigger_panic = false};
    if (esp_task_wdt_reconfigure(&wc) != ESP_OK) esp_task_wdt_init(&wc);
    esp_task_wdt_add(NULL);
    for (;;) {
        esp_task_wdt_reset();
        int x = 0, y = 0;
        uint32_t t0 = plat_ms();
        bool down = board_touch(&x, &y);
        uint32_t t1 = plat_ms();
        app_lock();
        uint32_t t2 = plat_ms();
        bool draw = ui_step(plat_ms(), down, x, y);
        uint32_t t3 = plat_ms();
        if (draw) {
            g_target(board_backbuffer());
            ui_draw();
        }
        uint32_t t4 = plat_ms();
        app_unlock();
        if (draw) board_flip();
        uint32_t t5 = plat_ms();
        if (t5 - t0 > 400)
            ESP_LOGW(TAG, "slow frame on %s: %lu ms (touch %lu, waiting for the game %lu, game %lu, drawing %lu, flip %lu)", ui_where(),
                     (unsigned long)(t5 - t0), (unsigned long)(t1 - t0), (unsigned long)(t2 - t1), (unsigned long)(t3 - t2),
                     (unsigned long)(t4 - t3), (unsigned long)(t5 - t4));
        if (!draw) vTaskDelay(pdMS_TO_TICKS(15));
    }
}

void app_main(void)
{
    sdlog_start();
    s_lock = xSemaphoreCreateRecursiveMutex();
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) ESP_LOGW(TAG, "settings not available (%s)", esp_err_to_name(err));   // never erased: shared
    if (!board_display_start()) ESP_LOGE(TAG, "the display did not start");
    if (!audio_start()) ESP_LOGW(TAG, "no sound");
    plat_card_ok();
    // the game draws on core 1; Wi-Fi and the web page run on core 0
    xTaskCreatePinnedToCore(screen_task, "screen", 16384, NULL, 4, NULL, 1);
    if (net_start()) web_start();
    else ESP_LOGE(TAG, "Wi-Fi did not start: no web page and no downloads");
}
