// Wi-Fi, as MultiDeck does it (net.cpp there). The ESP32-P4 has no radio: Wi-Fi runs on the board's
// ESP32-C6 over SDIO (esp_hosted, RigDeck's patched copy in components/).
//
//   always:  the hotspot "MoriaDeck-XXXXXX" (192.168.4.1), so phones can join and play without a router
//   also:    the home network, from (first found)
//              1. MoriaDeck's own setting (touch screen or web page; NVS namespace "moriadeck")
//              2. MultiDeck's setting (NVS "multideck")
//              3. RigDeck's settings.txt on the shared "storage" partition
//   The hotspot password is RigDeck's when RigDeck has one, else "moriadeck".
#include <stdio.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_spiffs.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "plat.h"
#include "net.h"

static const char *TAG = "net";
static int s_state = NET_OFF;
static char s_ip[20], s_why[80], s_ssid[33], s_pass[65], s_ap[24], s_ap_pass[65];
static bool s_want, s_up;
static int s_retry;
static esp_timer_handle_t s_timer;

static void read_rigdeck(char *ap_pass, char *ssid, char *pass)
{
    esp_vfs_spiffs_conf_t fs = {.base_path = "/rdfs", .partition_label = "storage", .max_files = 2, .format_if_mount_failed = false};
    if (esp_vfs_spiffs_register(&fs) != ESP_OK) return;
    FILE *f = fopen("/rdfs/settings.txt", "r");        // internal flash (SPIFFS), not the card
    if (f) {
        char line[200];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            if (!strcmp(line, "apPass")) snprintf(ap_pass, 65, "%s", eq + 1);
            else if (!strcmp(line, "staSsid")) snprintf(ssid, 33, "%s", eq + 1);
            else if (!strcmp(line, "staPass")) snprintf(pass, 65, "%s", eq + 1);
        }
        fclose(f);
    }
    esp_vfs_spiffs_unregister("storage");
}

static bool read_nvs(const char *ns, const char *flag, char *ssid, char *pass)
{
    nvs_handle_t h;
    if (nvs_open(ns, NVS_READONLY, &h) != ESP_OK) return false;
    uint8_t set = 1;
    if (flag) { set = 0; nvs_get_u8(h, flag, &set); }
    size_t n = 33;
    bool ok = set && nvs_get_str(h, "ssid", ssid, &n) == ESP_OK;
    n = 65;
    if (ok && nvs_get_str(h, "pass", pass, &n) != ESP_OK) pass[0] = 0;
    nvs_close(h);
    return ok;
}

static const char *reason_text(int r)
{
    switch (r) {
    case 201: return "Network not found (it must be 2.4 GHz).";
    case 210: case 211: return "Its security type is not supported.";
    case 212: return "The signal is too weak.";
    case 15: case 202: case 204: return "Wrong password?";
    case 2: case 203: case 205: return "The router refused the connection.";
    default: return "Could not connect.";
    }
}

static void connect_now(void) { if (s_want) { s_state = NET_CONNECTING; esp_wifi_connect(); } }

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) connect_now();
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (!s_want) return;
        wifi_event_sta_disconnected_t *e = data;
        snprintf(s_why, sizeof s_why, "%s", reason_text(e ? e->reason : 0));
        s_retry++;
        s_state = s_retry >= 3 ? NET_FAILED : NET_CONNECTING;
        int delay = s_retry < 5 ? (2 << s_retry) : 60;
        ESP_LOGW(TAG, "home network \"%s\": %s (again in %d s)", s_ssid, s_why, delay);
        esp_timer_stop(s_timer);
        esp_timer_start_once(s_timer, (uint64_t)delay * 1000000);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        snprintf(s_ip, sizeof s_ip, IPSTR, IP2STR(&e->ip_info.ip));
        s_retry = 0;
        s_why[0] = 0;
        s_state = NET_CONNECTED;
        ESP_LOGI(TAG, "home network connected: http://%s", s_ip);
    }
}

static void join(void)
{
    s_want = false;
    esp_timer_stop(s_timer);
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(150));
    s_ip[0] = 0;
    if (!s_ssid[0]) { s_state = NET_NONE_SET; return; }
    wifi_config_t sta = {0};
    snprintf((char *)sta.sta.ssid, sizeof sta.sta.ssid, "%s", s_ssid);
    snprintf((char *)sta.sta.password, sizeof sta.sta.password, "%s", s_pass);
    sta.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    sta.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    sta.sta.pmf_cfg.capable = true;
    esp_wifi_set_config(WIFI_IF_STA, &sta);
    s_want = true;
    s_retry = 0;
    s_state = NET_CONNECTING;
    snprintf(s_why, sizeof s_why, "Joining \"%s\"", s_ssid);
    ESP_LOGI(TAG, "joining \"%s\"", s_ssid);
    connect_now();
}

#define TRY(x) do { esp_err_t e_ = (x); if (e_ != ESP_OK) { ESP_LOGE(TAG, "%s: %s", #x, esp_err_to_name(e_)); s_state = NET_OFF; return false; } } while (0)

bool net_start(void)
{
    TRY(esp_netif_init());
    esp_err_t e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return false;
    esp_netif_create_default_wifi_ap();
    esp_netif_t *sta = esp_netif_create_default_wifi_sta();
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_BASE);
    snprintf(s_ap, sizeof s_ap, "MoriaDeck-%02X%02X%02X", mac[3], mac[4], mac[5]);
    if (sta) esp_netif_set_hostname(sta, "moriadeck");
    char rd_ap[65] = "", rd_ssid[33] = "", rd_pass[65] = "";
    read_rigdeck(rd_ap, rd_ssid, rd_pass);
    snprintf(s_ap_pass, sizeof s_ap_pass, "%s", strlen(rd_ap) >= 8 ? rd_ap : "moriadeck");
    if (read_nvs("moriadeck", NULL, s_ssid, s_pass)) ESP_LOGI(TAG, "home network from MoriaDeck's setting");
    else if (read_nvs("multideck", "wifiset", s_ssid, s_pass) && s_ssid[0]) ESP_LOGI(TAG, "home network from MultiDeck's setting");
    else if (rd_ssid[0]) { snprintf(s_ssid, sizeof s_ssid, "%s", rd_ssid); snprintf(s_pass, sizeof s_pass, "%s", rd_pass); ESP_LOGI(TAG, "home network from RigDeck's settings"); }
    esp_timer_create_args_t ta = {.callback = (void (*)(void *))connect_now, .name = "sta-retry"};
    esp_timer_create(&ta, &s_timer);
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    TRY(esp_wifi_init(&init));
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL, NULL);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL, NULL);
    wifi_config_t ap = {0};
    snprintf((char *)ap.ap.ssid, sizeof ap.ap.ssid, "%s", s_ap);
    ap.ap.ssid_len = (uint8_t)strlen(s_ap);
    snprintf((char *)ap.ap.password, sizeof ap.ap.password, "%s", s_ap_pass);
    ap.ap.channel = 6;
    ap.ap.max_connection = 4;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    TRY(esp_wifi_set_mode(WIFI_MODE_APSTA));
    TRY(esp_wifi_set_config(WIFI_IF_AP, &ap));
    TRY(esp_wifi_start());
    s_up = true;
    ESP_LOGI(TAG, "hotspot %s (http://192.168.4.1); home network: %s", s_ap, s_ssid[0] ? s_ssid : "none");
    if (s_ssid[0]) join(); else s_state = NET_NONE_SET;
    return true;
}

int plat_wifi_state(char *ip, int n, char *why, int wn)
{
    if (ip) snprintf(ip, n, "%s", s_ip);
    if (why) snprintf(why, wn, "%s", s_why);
    return s_up ? s_state : NET_OFF;
}

void plat_wifi_join(const char *ssid, const char *pass)
{
    snprintf(s_ssid, sizeof s_ssid, "%s", ssid ? ssid : "");
    snprintf(s_pass, sizeof s_pass, "%s", pass ? pass : "");
    nvs_handle_t h;
    if (nvs_open("moriadeck", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "ssid", s_ssid);
        nvs_set_str(h, "pass", s_pass);
        nvs_commit(h);
        nvs_close(h);
    }
    if (s_up) join();
}

int plat_wifi_scan(WifiAp *out, int max)
{
    if (!s_up) return 0;
    wifi_scan_config_t sc = {0};
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) return 0;
    uint16_t n = 30;
    static wifi_ap_record_t rec[30];
    if (esp_wifi_scan_get_ap_records(&n, rec) != ESP_OK) return 0;
    int k = 0;
    for (int i = 0; i < n && k < max; i++) {
        if (!rec[i].ssid[0]) continue;
        bool dup = false;
        for (int j = 0; j < k; j++) if (!strcmp(out[j].ssid, (char *)rec[i].ssid)) dup = true;
        if (dup) continue;
        snprintf(out[k].ssid, sizeof out[k].ssid, "%s", (char *)rec[i].ssid);
        out[k].rssi = rec[i].rssi;
        out[k].secure = rec[i].authmode != WIFI_AUTH_OPEN;
        k++;
    }
    return k;
}

void plat_wifi_hotspot(char *name, int n, char *pass, int pn)
{
    snprintf(name, n, "%s", s_ap[0] ? s_ap : "MoriaDeck");
    snprintf(pass, pn, "%s", s_ap_pass[0] ? s_ap_pass : "moriadeck");
}
