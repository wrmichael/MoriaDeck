// Sound through the board's ES8311 codec and speaker amplifier (as Waveshare's board support sets it up):
// I2S0 master, MCLK 13, BCLK 12, WS 10, DOUT 9; amplifier enable GPIO 53; ES8311 on the shared I2C bus.
//
// A tiny synthesiser mixes a few voices at 22050 Hz: a soft piano-like tone for Fur Elise on the splash
// screen (Beethoven, 1810: public domain), and short blips for hits, gold, doors and so on.
#include <math.h>
#include <string.h>
#include "esp_log.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "board.h"
#include "plat.h"

static const char *TAG = "audio";
#define RATE 22050
#define NV 10

typedef struct { float ph, f, amp, decay, slide; int kind, left; } Voice;   // kind 0 piano, 1 square, 2 noise
static Voice v[NV];
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static esp_codec_dev_handle_t s_dev;
static volatile bool s_music;
static volatile int s_music_pos;   // in samples
static bool s_ok;

// Fur Elise, the opening (A section played twice): {start, length} in sixteenth notes, MIDI note
typedef struct { uint8_t t, d, n; } Note;
static const Note elise[] = {
    {0,1,76},{1,1,75},{2,1,76},{3,1,75},{4,1,76},{5,1,71},{6,1,74},{7,1,72},
    {8,3,69},{8,6,45},{9,5,52},{10,4,57},{11,1,60},{12,1,64},{13,1,69},
    {14,3,71},{14,6,40},{15,5,52},{16,4,56},{17,1,64},{18,1,68},{19,1,71},
    {20,3,72},{20,6,45},{21,5,52},{22,4,57},{23,1,64},{24,1,76},{25,1,75},
    {26,1,76},{27,1,75},{28,1,76},{29,1,71},{30,1,74},{31,1,72},
    {32,3,69},{32,6,45},{33,5,52},{34,4,57},{35,1,60},{36,1,64},{37,1,69},
    {38,3,71},{38,6,40},{39,5,52},{40,4,56},{41,1,64},{42,1,72},{43,1,71},
    {44,6,69},{44,6,45},{45,5,52},{46,4,57},
};
#define SIXTEENTH (RATE * 17 / 100)        // 0.17 s
#define ELISE_LEN 50
#define ELISE_REPEAT 2

static float mtof(int n) { return 440.0f * powf(2.0f, (n - 69) / 12.0f); }

static void start_voice(int kind, float f, float amp, float decay, float slide, int ms)
{
    portENTER_CRITICAL(&s_mux);
    int best = 0;
    for (int i = 0; i < NV; i++) if (v[i].left <= 0) { best = i; break; } else if (v[i].amp < v[best].amp) best = i;
    v[best] = (Voice){0, f, amp, decay, slide, kind, RATE * ms / 1000};
    portEXIT_CRITICAL(&s_mux);
}

void plat_sound(int snd)
{
    if (!s_ok || !plat_get_int("sound", 1)) return;
    switch (snd) {
    case SND_CLICK: start_voice(1, 1800, 0.08f, 0.9990f, 0, 15); break;
    case SND_HIT: start_voice(2, 900, 0.35f, 0.9993f, 0, 90); start_voice(1, 140, 0.15f, 0.9995f, -0.5f, 80); break;
    case SND_MISS: start_voice(2, 3000, 0.12f, 0.9996f, 0, 120); break;
    case SND_HURT: start_voice(1, 110, 0.3f, 0.9996f, -0.3f, 180); start_voice(2, 400, 0.2f, 0.9993f, 0, 100); break;
    case SND_GOLD: start_voice(0, 1568, 0.25f, 0.99985f, 0, 250); start_voice(0, 2093, 0.2f, 0.99985f, 0, 300); break;
    case SND_DOOR: start_voice(1, 90, 0.18f, 0.99985f, 0.2f, 300); break;
    case SND_STAIRS: for (int i = 0; i < 4; i++) start_voice(0, mtof(72 - i * 3), 0.2f, 0.9999f, 0, 200 + i * 120); break;
    case SND_LEVEL: start_voice(0, mtof(72), 0.2f, 0.99993f, 0, 500); start_voice(0, mtof(76), 0.2f, 0.99993f, 0, 600); start_voice(0, mtof(79), 0.2f, 0.99993f, 0, 700); break;
    case SND_SPELL: start_voice(1, 400, 0.12f, 0.99993f, 6.0f, 350); break;
    case SND_WIN: for (int i = 0; i < 4; i++) start_voice(0, mtof(60 + i * 4), 0.22f, 0.99997f, 0, 1500); break;
    case SND_DIE: start_voice(1, 300, 0.2f, 0.99995f, -0.25f, 1500); break;
    }
}

void plat_music_start(void) { if (s_ok && plat_get_int("sound", 1)) { s_music_pos = 0; s_music = true; } }
void plat_music_stop(void) { s_music = false; }
bool plat_music_playing(void) { return s_music; }

static void music_tick(int pos)
{
    // start the notes that begin at this sample
    int total = ELISE_LEN * SIXTEENTH;
    int rep = pos / total, p = pos % total;
    if (rep >= ELISE_REPEAT) { s_music = false; return; }
    if (p % SIXTEENTH) return;
    int t = p / SIXTEENTH;
    for (size_t i = 0; i < sizeof elise / sizeof elise[0]; i++)
        if (elise[i].t == t) {
            bool bass = elise[i].n < 60;
            start_voice(0, mtof(elise[i].n), bass ? 0.16f : 0.22f, bass ? 0.99992f : 0.99987f, 0, elise[i].d * SIXTEENTH * 1000 / RATE + 300);
        }
}

static void audio_task(void *arg)
{
    static int16_t buf[256];
    uint32_t noise = 22222;
    for (;;) {
        for (int i = 0; i < 256; i++) {
            if (s_music) { music_tick(s_music_pos); s_music_pos++; }
            float s = 0;
            portENTER_CRITICAL(&s_mux);
            for (int k = 0; k < NV; k++) {
                Voice *o = &v[k];
                if (o->left <= 0) continue;
                o->left--;
                o->ph += o->f / RATE;
                if (o->ph >= 1) o->ph -= 1;
                float x;
                if (o->kind == 0) x = sinf(o->ph * 6.2831853f) * 0.75f + sinf(o->ph * 12.566371f) * 0.2f + sinf(o->ph * 18.849556f) * 0.05f;
                else if (o->kind == 1) x = o->ph < 0.5f ? 0.6f : -0.6f;
                else { noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5; x = (int32_t)noise / 2147483648.0f; }
                s += x * o->amp;
                o->amp *= o->decay;
                o->f += o->slide;
                if (o->left < 220) o->amp *= 0.97f;     // no click at the end
            }
            portEXIT_CRITICAL(&s_mux);
            if (s > 1) s = 1;
            if (s < -1) s = -1;
            buf[i] = (int16_t)(s * 26000);
        }
        esp_codec_dev_write(s_dev, buf, sizeof buf);
    }
}

bool audio_start(void)
{
    i2s_chan_handle_t tx = NULL;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear = true;
    if (i2s_new_channel(&cc, &tx, NULL) != ESP_OK) { ESP_LOGE(TAG, "I2S channel"); return false; }
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {.mclk = 13, .bclk = 12, .ws = 10, .dout = 9, .din = I2S_GPIO_UNUSED},
    };
    if (i2s_channel_init_std_mode(tx, &sc) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) { ESP_LOGE(TAG, "I2S set-up"); return false; }
    audio_codec_i2s_cfg_t ic = {.port = I2S_NUM_0, .tx_handle = tx};
    const audio_codec_data_if_t *data = audio_codec_new_i2s_data(&ic);
    audio_codec_i2c_cfg_t ctl = {.port = I2C_NUM_1, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = board_i2c()};
    const audio_codec_ctrl_if_t *ctrl = audio_codec_new_i2c_ctrl(&ctl);
    const audio_codec_gpio_if_t *gpio = audio_codec_new_gpio();
    if (!data || !ctrl || !gpio) { ESP_LOGE(TAG, "codec interfaces"); return false; }
    es8311_codec_cfg_t ec = {
        .ctrl_if = ctrl, .gpio_if = gpio, .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC, .pa_pin = 53, .pa_reverted = false,
        .master_mode = false, .use_mclk = true, .hw_gain = {.pa_voltage = 5.0, .codec_dac_voltage = 3.3},
    };
    const audio_codec_if_t *es = es8311_codec_new(&ec);
    if (!es) { ESP_LOGE(TAG, "ES8311 not found"); return false; }
    esp_codec_dev_cfg_t dc = {.dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = es, .data_if = data};
    s_dev = esp_codec_dev_new(&dc);
    esp_codec_dev_sample_info_t fs = {.sample_rate = RATE, .channel = 1, .bits_per_sample = 16};
    if (!s_dev || esp_codec_dev_open(s_dev, &fs) != ESP_CODEC_DEV_OK) { ESP_LOGE(TAG, "codec open"); return false; }
    esp_codec_dev_set_out_vol(s_dev, 70);
    s_ok = true;
    xTaskCreatePinnedToCore(audio_task, "audio", 4096, NULL, 6, NULL, 0);
    ESP_LOGI(TAG, "sound started");
    return true;
}
