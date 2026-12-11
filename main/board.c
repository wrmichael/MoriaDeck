// Display, touch and backlight for the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (the RigDeck board).
//
// The same hardware set-up as Waveshare's board support package (bsp/esp32_p4_wifi6_touch_lcd_7b, which
// RigDeck and MultiDeck use), without LVGL: MoriaDeck draws every pixel itself, so it takes the panel's
// two frame buffers and draws straight into the one not being shown, then flips.
//
//   MIPI-DSI, 2 lanes at 1 Gbps, EK79007 panel 1024x600 RGB565, DPI clock 52 MHz
//   DSI PHY power from on-chip LDO 3 (2.5 V); LCD reset GPIO 33
//   backlight GPIO 32, active low (LEDC PWM with inverted output)
//   GT911 touch on I2C (SDA 7, SCL 8), mirrored in X and Y as in the BSP
#include <string.h>
#include "board.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_ldo_regulator.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_ek79007.h"
#include "esp_lcd_touch_gt911.h"
#include "driver/ledc.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "board";

static esp_lcd_panel_handle_t s_panel;
static void *s_fb[2];
static int s_shown = 0;                 // index of the buffer the panel is sending
static SemaphoreHandle_t s_vsync;
static esp_lcd_touch_handle_t s_touch;
static i2c_master_bus_handle_t s_i2c;

static bool IRAM_ATTR on_refresh_done(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *edata, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_vsync, &woken);
    return woken == pdTRUE;
}

static void backlight_init(void)
{
    const ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_1,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&t);
    const ledc_channel_config_t c = {
        .gpio_num = 32,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_1,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_1,
        .duty = 0,
        .hpoint = 0,
        .flags = {.output_invert = 1},
    };
    ledc_channel_config(&c);
}

void board_backlight(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 1023 * percent / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

i2c_master_bus_handle_t board_i2c(void)
{
    if (!s_i2c) {
        i2c_master_bus_config_t conf = {
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .sda_io_num = 7,
            .scl_io_num = 8,
            .i2c_port = I2C_NUM_1,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        if (i2c_new_master_bus(&conf, &s_i2c) != ESP_OK) s_i2c = NULL;
    }
    return s_i2c;
}

static esp_err_t touch_init(void)
{
    i2c_master_bus_handle_t bus = board_i2c();
    if (!bus) return ESP_FAIL;
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    if (i2c_master_probe(bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS, 100) != ESP_OK) {
        if (i2c_master_probe(bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP, 100) != ESP_OK) {
            ESP_LOGE(TAG, "touch panel not found");
            return ESP_ERR_NOT_FOUND;
        }
        io_cfg.dev_addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP;
    }
    io_cfg.scl_speed_hz = 400000;
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &io_cfg, &io), TAG, "touch io");
    const esp_lcd_touch_config_t cfg = {
        .x_max = BOARD_W,
        .y_max = BOARD_H,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC,
        .flags = {.swap_xy = 0, .mirror_x = 1, .mirror_y = 1},
    };
    return esp_lcd_touch_new_i2c_gt911(io, &cfg, &s_touch);
}

bool board_display_start(void)
{
    backlight_init();
    board_backlight(0);
    s_vsync = xSemaphoreCreateBinary();

    static esp_ldo_channel_handle_t phy;
    esp_ldo_channel_config_t ldo = {.chan_id = 3, .voltage_mv = 2500};
    if (esp_ldo_acquire_channel(&ldo, &phy) != ESP_OK) { ESP_LOGE(TAG, "DSI PHY power"); return false; }

    esp_lcd_dsi_bus_handle_t bus;
    esp_lcd_dsi_bus_config_t bus_cfg = {
        .bus_id = 0,
        .num_data_lanes = 2,
        .lane_bit_rate_mbps = 1000,
    };
    if (esp_lcd_new_dsi_bus(&bus_cfg, &bus) != ESP_OK) { ESP_LOGE(TAG, "DSI bus"); return false; }

    esp_lcd_panel_io_handle_t io;
    esp_lcd_dbi_io_config_t dbi = {.virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8};
    if (esp_lcd_new_panel_io_dbi(bus, &dbi, &io) != ESP_OK) { ESP_LOGE(TAG, "DBI io"); return false; }

    esp_lcd_dpi_panel_config_t dpi = EK79007_1024_600_PANEL_60HZ_CONFIG_CF(LCD_COLOR_FMT_RGB565);
    dpi.num_fbs = 2;
    ek79007_vendor_config_t vendor = {.mipi_config = {.dsi_bus = bus, .dpi_config = &dpi}};
    esp_lcd_panel_dev_config_t dev = {
        .bits_per_pixel = 16,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .reset_gpio_num = 33,
        .vendor_config = &vendor,
    };
    if (esp_lcd_new_panel_ek79007(io, &dev, &s_panel) != ESP_OK) { ESP_LOGE(TAG, "panel"); return false; }
    esp_lcd_panel_reset(s_panel);
    esp_lcd_panel_init(s_panel);
    esp_lcd_dpi_panel_get_frame_buffer(s_panel, 2, &s_fb[0], &s_fb[1]);
    memset(s_fb[0], 0, BOARD_W * BOARD_H * 2);
    memset(s_fb[1], 0, BOARD_W * BOARD_H * 2);
    esp_lcd_dpi_panel_event_callbacks_t cbs = {.on_refresh_done = on_refresh_done};
    esp_lcd_dpi_panel_register_event_callbacks(s_panel, &cbs, NULL);
    esp_lcd_panel_draw_bitmap(s_panel, 0, 0, BOARD_W, BOARD_H, s_fb[0]);
    s_shown = 0;

    if (touch_init() != ESP_OK) ESP_LOGW(TAG, "no touch: the game will not take input");
    ESP_LOGI(TAG, "display 1024x600 started");
    return true;
}

uint16_t *board_backbuffer(void)
{
    return (uint16_t *)s_fb[s_shown ^ 1];
}

void board_flip(void)
{
    int next = s_shown ^ 1;
    // The driver sees one of its own frame buffers: it writes the cache back and shows that buffer.
    xSemaphoreTake(s_vsync, 0);
    esp_lcd_panel_draw_bitmap(s_panel, 0, 0, BOARD_W, BOARD_H, s_fb[next]);
    s_shown = next;
    // Wait for the panel to finish the frame it is sending, so the buffer we draw into next is free.
    xSemaphoreTake(s_vsync, pdMS_TO_TICKS(40));
}

void board_copy_front_to_back(void)
{
    memcpy(s_fb[s_shown ^ 1], s_fb[s_shown], BOARD_W * BOARD_H * 2);
}

bool board_touch(int *x, int *y)
{
    if (!s_touch) return false;
    esp_lcd_touch_read_data(s_touch);
    esp_lcd_touch_point_data_t pt[1];
    uint8_t n = 0;
    if (esp_lcd_touch_get_data(s_touch, pt, &n, 1) != ESP_OK || n == 0) return false;
    *x = pt[0].x;
    *y = pt[0].y;
    return true;
}
